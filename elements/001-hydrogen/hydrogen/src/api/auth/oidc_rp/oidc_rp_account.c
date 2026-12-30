/*
 * Account proxy HTTP handler and upstream call. Inert unless a
 * provider sets AccountProxy.Enabled. GET /api/auth/oidc/account
 * stays the password-page handler.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>

#include <src/api/api_utils.h>
#include <src/api/auth/auth_service.h>

#include "oidc_rp_account.h"
#include "oidc_rp_idp.h"
#include "oidc_rp_end_session.h"

bool oidc_rp_account_any_enabled(void) {
    size_t i;
    if (!app_config) return false;
    for (i = 0; i < app_config->oidc_rp.provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        if (app_config->oidc_rp.providers[i].account_proxy_enabled) return true;
    }
    return false;
}

bool oidc_rp_account_text_rejected(const char *text, bool reject_query_mark) {
    size_t i;
    if (!text) return true;
    for (i = 0; text[i] != '\0'; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20 || c == 0x7f || c == '\\') return true;
    }
    if (strstr(text, "..") || strstr(text, "://")) return true;
    if (reject_query_mark && strchr(text, '?')) return true;
    for (i = 0; text[i] != '\0'; i++) {
        char a;
        char b;
        if (text[i] != '%' || text[i + 1] == '\0' || text[i + 2] == '\0') continue;
        a = text[i + 1];
        b = text[i + 2];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a == '2' && (b == 'e' || b == 'f')) return true;
    }
    return false;
}

bool oidc_rp_account_claims_post(const char *method, const char *router_path) {
    const char *prefix;
    size_t plen;
    char full[512];
    size_t i;
    if (!method || strcmp(method, "POST") != 0 || !app_config) return false;
    if (!oidc_rp_account_any_enabled()) return false;
    prefix = (app_config->api.prefix && app_config->api.prefix[0]) ? app_config->api.prefix : "/api";
    plen = strlen(prefix);
    while (plen > 1 && prefix[plen - 1] == '/') plen--;
    if (router_path && router_path[0] == '/') router_path++;
    if (!router_path) router_path = "";
    if (snprintf(full, sizeof(full), "%.*s/%s", (int)plen, prefix, router_path) >= (int)sizeof(full)) {
        return false;
    }
    for (i = 0; i < app_config->oidc_rp.provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        const OIDCRPProviderConfig *p = &app_config->oidc_rp.providers[i];
        if (p->account_proxy_enabled && p->account_proxy_path &&
            strcmp(p->account_proxy_path, full) == 0) {
            return true;
        }
    }
    return false;
}

OidcRpProxyStatus oidc_rp_account_status_from_http(const OidcRpHttpResponse *http,
                                                  size_t max_bytes) {
    if (!http) return OIDC_RP_PROXY_UPSTREAM;
    if (http->http_status == 0) {
        if (http->error_message &&
            (strcasestr(http->error_message, "timeout") ||
             strcasestr(http->error_message, "timed out"))) {
            return OIDC_RP_PROXY_TIMEOUT;
        }
        if (max_bytes > 1 && (http->body_size + 64 >= max_bytes ||
                              http->body_size >= max_bytes - 1)) {
            return OIDC_RP_PROXY_TOO_LARGE;
        }
        return OIDC_RP_PROXY_UPSTREAM;
    }
    return OIDC_RP_PROXY_OK;
}

void oidc_rp_account_result_clear(OidcRpProxyResult *result) {
    if (!result) return;
    json_decref(result->json);
    memset(result, 0, sizeof(*result));
}

OidcRpProxyStatus oidc_rp_account_request(const char *jwt_hash, const char *method,
                                         const char *path, const char *query,
                                         int timeout_seconds, OidcRpProxyResult *out) {
    OidcRpIdpRow row;
    int rd;
    const OIDCRPProviderConfig *provider = NULL;
    const OIDCRPProxyAllow *allow = NULL;
    size_t i;
    char *access = NULL;
    OidcRpIdpAccessStatus access_st;
    char *origin = NULL;
    char *url = NULL;
    char *auth_line = NULL;
    struct curl_slist *headers = NULL;
    OidcRpHttpResponse *http = NULL;
    int timeout;
    size_t max_bytes;
    OidcRpProxyStatus mapped;
    json_t *body = NULL;

    if (out) memset(out, 0, sizeof(*out));
    if (!out) return OIDC_RP_PROXY_BAD_REQUEST;
    out->status = OIDC_RP_PROXY_BAD_REQUEST;
    if (!jwt_hash || !jwt_hash[0]) {
        out->status = OIDC_RP_PROXY_UNBOUND;
        return out->status;
    }
    if (!method || !method[0] || !path || path[0] != '/') {
        return out->status;
    }
    memset(&row, 0, sizeof(row));
    rd = oidc_rp_idp_read(jwt_hash, &row);
    if (rd < 0) {
        out->status = OIDC_RP_PROXY_UPSTREAM;
        return out->status;
    }
    if (rd == 0) {
        out->status = OIDC_RP_PROXY_NOT_FOUND;
        return out->status;
    }
    provider = oidc_rp_idp_provider(row.provider);
    if (!provider || !provider->account_proxy_enabled) {
        oidc_rp_idp_row_free(&row);
        out->status = OIDC_RP_PROXY_NOT_CONFIGURED;
        return out->status;
    }
    if (oidc_rp_account_text_rejected(path, true) ||
        (query && oidc_rp_account_text_rejected(query, false))) {
        oidc_rp_idp_row_free(&row);
        out->status = OIDC_RP_PROXY_FORBIDDEN;
        return out->status;
    }
    for (i = 0; i < provider->account_proxy_path_count && i < OIDC_RP_MAX_PROXY_PATHS; i++) {
        const OIDCRPProxyAllow *item = &provider->account_proxy_paths[i];
        if (item->method && item->path && strcmp(item->method, method) == 0 &&
            strcmp(item->path, path) == 0) {
            allow = item;
            break;
        }
    }
    if (!allow || (query && query[0] && !allow->allow_query)) {
        oidc_rp_idp_row_free(&row);
        out->status = OIDC_RP_PROXY_FORBIDDEN;
        return out->status;
    }
    access_st = oidc_rp_idp_ensure_access(jwt_hash, &access, NULL);
    oidc_rp_idp_row_free(&row);
    if (access_st == OIDC_RP_IDP_ACCESS_NONE) {
        out->status = OIDC_RP_PROXY_NOT_FOUND;
        return out->status;
    }
    if (access_st == OIDC_RP_IDP_ACCESS_EXPIRED) {
        out->status = OIDC_RP_PROXY_EXPIRED;
        return out->status;
    }
    if (access_st == OIDC_RP_IDP_ACCESS_TIMEOUT) {
        out->status = OIDC_RP_PROXY_TIMEOUT;
        return out->status;
    }
    if (access_st != OIDC_RP_IDP_ACCESS_OK || !access) {
        token_scrub_free(&access);
        out->status = OIDC_RP_PROXY_UPSTREAM;
        return out->status;
    }

    origin = oidc_rp_end_session_extract_origin(provider->issuer);
    if (!origin) {
        token_scrub_free(&access);
        out->status = OIDC_RP_PROXY_UPSTREAM;
        return out->status;
    }
    url = malloc(strlen(origin) + strlen(path) + (query && query[0] ? strlen(query) + 1 : 0) + 1);
    auth_line = malloc(strlen(access) + strlen("Authorization: Bearer ") + 1);
    if (!url || !auth_line) {
        free(origin);
        free(url);
        free(auth_line);
        token_scrub_free(&access);
        out->status = OIDC_RP_PROXY_UPSTREAM;
        return out->status;
    }
    if (query && query[0]) snprintf(url, strlen(origin) + strlen(path) + strlen(query) + 2,
                                   "%s%s?%s", origin, path, query);
    else snprintf(url, strlen(origin) + strlen(path) + 1, "%s%s", origin, path);
    snprintf(auth_line, strlen(access) + strlen("Authorization: Bearer ") + 1,
             "Authorization: Bearer %s", access);
    token_scrub_free(&access);
    headers = curl_slist_append(NULL, auth_line);
    explicit_bzero(auth_line, strlen(auth_line));
    free(auth_line);
    auth_line = NULL;
    headers = curl_slist_append(headers, "Accept: application/json");
    timeout = provider->account_proxy_timeout_seconds;
    if (timeout < 1) timeout = 5;
    if (timeout_seconds > 0 && timeout_seconds < timeout) timeout = timeout_seconds;
    max_bytes = provider->account_proxy_max_response_bytes > 0
                    ? (size_t)provider->account_proxy_max_response_bytes : 65536u;
    http = oidc_rp_http_request_with_headers_slist(method, url, provider->verify_ssl,
                                                   NULL, NULL, headers, max_bytes, timeout);
    free(origin);
    free(url);
    mapped = oidc_rp_account_status_from_http(http, max_bytes);
    if (mapped != OIDC_RP_PROXY_OK) {
        oidc_rp_http_response_free(http);
        out->status = mapped;
        return mapped;
    }
    body = json_loads(http->body ? http->body : "", 0, NULL);
    out->http_status = http->http_status;
    oidc_rp_http_response_free(http);
    if (!body) {
        out->status = OIDC_RP_PROXY_UPSTREAM;
        return out->status;
    }
    out->json = body;
    out->status = OIDC_RP_PROXY_OK;
    log_this(SR_AUTH, "OIDC account proxy provider=%s upstream=%ld",
             LOG_LEVEL_DEBUG, 2, provider->name ? provider->name : "", out->http_status);
    return out->status;
}

enum MHD_Result oidc_rp_account_handle_post(struct MHD_Connection *connection,
                                           const char *url, const char *method,
                                           const char *version,
                                           const char *upload_data,
                                           size_t *upload_data_size,
                                           void **con_cls) {
    ApiPostBuffer *buffer = NULL;
    ApiBufferResult buf_result;
    json_t *request = NULL;
    json_t *response;
    json_t *method_node;
    json_t *path_node;
    json_t *query_node;
    const char *req_method;
    const char *req_path;
    const char *req_query = NULL;
    const char *auth;
    char *hash = NULL;
    OidcRpProxyResult result;
    unsigned int http_status;
    const char *error_code;

    (void)url;
    (void)version;
    buf_result = api_buffer_post_data(method, upload_data, upload_data_size, con_cls, &buffer);
    if (buf_result == API_BUFFER_CONTINUE) return MHD_YES;
    if (buf_result == API_BUFFER_ERROR) {
        return api_send_error_and_cleanup(connection, con_cls, "Request processing error",
                                          MHD_HTTP_INTERNAL_SERVER_ERROR);
    }
    if (buf_result == API_BUFFER_METHOD_ERROR) {
        return api_send_error_and_cleanup(connection, con_cls, "Method not allowed - use POST",
                                          MHD_HTTP_METHOD_NOT_ALLOWED);
    }
    if (!buffer || !buffer->data) {
        response = json_object();
        json_object_set_new(response, "error", json_string("bad_request"));
        api_set_json_cache_control("no-store");
        return api_send_json_response(connection, response, MHD_HTTP_BAD_REQUEST);
    }
    request = json_loadb(buffer->data, buffer->size, 0, NULL);
    if (!request || !json_is_object(request)) {
        json_decref(request);
        response = json_object();
        json_object_set_new(response, "error", json_string("bad_request"));
        api_set_json_cache_control("no-store");
        return api_send_json_response(connection, response, MHD_HTTP_BAD_REQUEST);
    }
    method_node = json_object_get(request, "method");
    path_node = json_object_get(request, "path");
    query_node = json_object_get(request, "query");
    req_method = json_is_string(method_node) ? json_string_value(method_node) : NULL;
    req_path = json_is_string(path_node) ? json_string_value(path_node) : NULL;
    if (query_node && !json_is_null(query_node)) {
        if (!json_is_string(query_node)) {
            json_decref(request);
            response = json_object();
            json_object_set_new(response, "error", json_string("bad_request"));
            api_set_json_cache_control("no-store");
            return api_send_json_response(connection, response, MHD_HTTP_BAD_REQUEST);
        }
        req_query = json_string_value(query_node);
    }
    auth = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Authorization");
    if (!auth || strncmp(auth, "Bearer ", 7) != 0) {
        json_decref(request);
        response = json_object();
        json_object_set_new(response, "error", json_string("unauthorized"));
        api_set_json_cache_control("no-store");
        return api_send_json_response(connection, response, MHD_HTTP_UNAUTHORIZED);
    }
    {
        jwt_validation_result_t jwt = validate_jwt(auth + 7, NULL);
        if (!jwt.valid) {
            if (jwt.claims) free_jwt_claims(jwt.claims);
            json_decref(request);
            response = json_object();
            json_object_set_new(response, "error", json_string("unauthorized"));
            api_set_json_cache_control("no-store");
            return api_send_json_response(connection, response, MHD_HTTP_UNAUTHORIZED);
        }
        if (jwt.claims) free_jwt_claims(jwt.claims);
    }
    hash = compute_token_hash(auth + 7);
    if (!hash) {
        json_decref(request);
        response = json_object();
        json_object_set_new(response, "error", json_string("unauthorized"));
        api_set_json_cache_control("no-store");
        return api_send_json_response(connection, response, MHD_HTTP_UNAUTHORIZED);
    }
    if (!req_method || !req_path) {
        free(hash);
        json_decref(request);
        response = json_object();
        json_object_set_new(response, "error", json_string("bad_request"));
        api_set_json_cache_control("no-store");
        return api_send_json_response(connection, response, MHD_HTTP_BAD_REQUEST);
    }
    memset(&result, 0, sizeof(result));
    oidc_rp_account_request(hash, req_method, req_path, req_query, 0, &result);
    free(hash);
    json_decref(request);
    if (result.status == OIDC_RP_PROXY_OK && result.json) {
        http_status = result.http_status > 0 ? (unsigned int)result.http_status : MHD_HTTP_OK;
        response = result.json;
        result.json = NULL;
        oidc_rp_account_result_clear(&result);
        api_set_json_cache_control("no-store");
        return api_send_json_response(connection, response, http_status);
    }
    error_code = "upstream_error";
    http_status = MHD_HTTP_BAD_GATEWAY;
    if (result.status == OIDC_RP_PROXY_BAD_REQUEST) {
        error_code = "bad_request";
        http_status = MHD_HTTP_BAD_REQUEST;
    } else if (result.status == OIDC_RP_PROXY_UNAUTHORIZED ||
               result.status == OIDC_RP_PROXY_UNBOUND) {
        error_code = "unauthorized";
        http_status = MHD_HTTP_UNAUTHORIZED;
    } else if (result.status == OIDC_RP_PROXY_FORBIDDEN) {
        error_code = "path_not_allowed";
        http_status = MHD_HTTP_FORBIDDEN;
    } else if (result.status == OIDC_RP_PROXY_NOT_FOUND ||
               result.status == OIDC_RP_PROXY_NOT_CONFIGURED) {
        error_code = "not_found";
        http_status = MHD_HTTP_NOT_FOUND;
    } else if (result.status == OIDC_RP_PROXY_EXPIRED) {
        error_code = "idp_session_expired";
        http_status = MHD_HTTP_CONFLICT;
    } else if (result.status == OIDC_RP_PROXY_TOO_LARGE) {
        error_code = "upstream_response_too_large";
        http_status = MHD_HTTP_BAD_GATEWAY;
    } else if (result.status == OIDC_RP_PROXY_TIMEOUT) {
        error_code = "timeout";
        http_status = MHD_HTTP_GATEWAY_TIMEOUT;
    }
    oidc_rp_account_result_clear(&result);
    response = json_object();
    json_object_set_new(response, "error", json_string(error_code));
    api_set_json_cache_control("no-store");
    return api_send_json_response(connection, response, http_status);
}
