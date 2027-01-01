/*
 * OpenID Connect Back-Channel Logout 1.0. The endpoint is off
 * unless a provider sets BackchannelLogout.Enabled. A logout token
 * is verified, its jti is recorded once, then sid or sub ends the
 * Hydrogen sessions. Query failure is 503. Replay is 400.
 */

#include <src/hydrogen.h>

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/sha.h>

#include <src/api/api_utils.h>
#include <src/api/auth/auth_service_database.h>
#include <src/utils/utils_crypto.h>

#include "oidc_rp_backchannel.h"
#include "oidc_rp_discovery.h"
#include "oidc_rp_idp.h"
#include "oidc_rp_idtoken.h"
#include "oidc_rp_link_internal.h"
#include "oidc_rp_service.h"

static time_t g_oidc_rp_logout_sweep_at = 0;

bool oidc_rp_backchannel_claims(const char *method, const char *router_path) {
    const char *prefix;
    size_t plen;
    char full[512];
    size_t i;

    if (!method || strcmp(method, "POST") != 0 || !app_config) return false;
    if (!oidc_rp_idp_any_logout()) return false;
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
        if (p->backchannel_logout_enabled && p->backchannel_logout_path &&
            strcmp(p->backchannel_logout_path, full) == 0) {
            return true;
        }
    }
    return false;
}

bool oidc_rp_ingress_claims(const char *method, const char *router_path) {
    if (oidc_rp_backchannel_claims(method, router_path)) return true;
    return oidc_rp_account_claims_post(method, router_path);
}

const char *oidc_rp_backchannel_router_path(const char *url) {
    const char *prefix;
    size_t plen;
    const char *path;

    if (!url) return "";
    if (!app_config) return url;
    prefix = (app_config->api.prefix && app_config->api.prefix[0]) ? app_config->api.prefix : "/api";
    plen = strlen(prefix);
    while (plen > 1 && prefix[plen - 1] == '/') plen--;
    if (strncmp(url, prefix, plen) != 0) return url;
    path = url + plen;
    while (*path == '/') path++;
    return path;
}

bool oidc_rp_backchannel_form_type(const char *ctype) {
    const char *want = "application/x-www-form-urlencoded";
    size_t n;

    if (!ctype) return false;
    n = strlen(want);
    if (strncasecmp(ctype, want, n) != 0) return false;
    return ctype[n] == '\0' || ctype[n] == ';' || ctype[n] == ' ' || ctype[n] == '\t';
}

char *oidc_rp_backchannel_percent_decode(const char *in, size_t in_len, size_t cap) {
    char *out;
    size_t i = 0;
    size_t j = 0;

    if (!in) return NULL;
    out = malloc(in_len + 1u);
    if (!out) return NULL;
    while (i < in_len) {
        if (j >= cap) {
            free(out);
            return NULL;
        }
        if (in[i] == '%' && i + 2u < in_len && isxdigit((unsigned char)in[i + 1u]) &&
            isxdigit((unsigned char)in[i + 2u])) {
            int hi = isdigit((unsigned char)in[i + 1u]) ? in[i + 1u] - '0'
                                                        : (tolower((unsigned char)in[i + 1u]) - 'a' + 10);
            int lo = isdigit((unsigned char)in[i + 2u]) ? in[i + 2u] - '0'
                                                        : (tolower((unsigned char)in[i + 2u]) - 'a' + 10);
            out[j++] = (char)((hi << 4) | lo);
            i += 3u;
            continue;
        }
        out[j++] = (in[i] == '+') ? ' ' : in[i];
        i++;
    }
    out[j] = '\0';
    return out;
}

char *oidc_rp_backchannel_form_token(const char *body, size_t len) {
    const char *key = "logout_token=";
    size_t key_len = strlen(key);
    size_t i = 0;

    if (!body) return NULL;
    while (i + key_len <= len) {
        if ((i == 0 || body[i - 1u] == '&') && strncmp(body + i, key, key_len) == 0) {
            size_t start = i + key_len;
            size_t end = start;
            while (end < len && body[end] != '&') end++;
            return oidc_rp_backchannel_percent_decode(body + start, end - start,
                                                     OIDC_RP_LOGOUT_TOKEN_MAX);
        }
        i++;
    }
    return NULL;
}

enum MHD_Result oidc_rp_backchannel_send_empty(struct MHD_Connection *connection) {
    struct MHD_Response *response;
    enum MHD_Result ret;

    response = MHD_create_response_from_buffer(0, NULL, MHD_RESPMEM_PERSISTENT);
    if (!response) return MHD_NO;
    MHD_add_response_header(response, "Cache-Control", "no-store");
    api_add_cors_headers(response, connection);
    api_add_configured_headers(response);
    ret = MHD_queue_response(connection, MHD_HTTP_OK, response);
    MHD_destroy_response(response);
    return ret;
}

enum MHD_Result oidc_rp_backchannel_send_error(struct MHD_Connection *connection,
                                              unsigned int status,
                                              const char *error,
                                              const char *description) {
    json_t *body = json_object();

    if (!body) return MHD_NO;
    json_object_set_new(body, "error", json_string(error ? error : "invalid_request"));
    if (description && description[0] != '\0') {
        json_object_set_new(body, "error_description", json_string(description));
    }
    api_set_json_cache_control("no-store");
    return api_send_json_response(connection, body, status);
}

json_t *oidc_rp_backchannel_payload(const char *token) {
    char *buf = NULL;
    char *header_b64 = NULL;
    char *payload_b64 = NULL;
    char *sig_b64 = NULL;
    size_t signing_len = 0;
    unsigned char *raw;
    size_t raw_len = 0;
    char *text;
    json_t *root;

    if (!token || !split_jws(token, &buf, &header_b64, &payload_b64, &sig_b64, &signing_len)) {
        return NULL;
    }
    raw = utils_base64url_decode(payload_b64, &raw_len);
    free(buf);
    if (!raw || raw_len == 0) {
        free(raw);
        return NULL;
    }
    text = malloc(raw_len + 1u);
    if (!text) {
        free(raw);
        return NULL;
    }
    memcpy(text, raw, raw_len);
    text[raw_len] = '\0';
    free(raw);
    root = json_loads(text, 0, NULL);
    free(text);
    if (!json_is_object(root)) {
        json_decref(root);
        return NULL;
    }
    return root;
}

bool oidc_rp_backchannel_peek_iss(const char *token, char **iss_out) {
    json_t *root;

    if (iss_out) *iss_out = NULL;
    root = oidc_rp_backchannel_payload(token);
    if (!root) return false;
    if (!iss_out || !copy_string_field(root, "iss", iss_out) || !*iss_out) {
        json_decref(root);
        return false;
    }
    json_decref(root);
    return true;
}

const OIDCRPProviderConfig *oidc_rp_backchannel_provider(const char *iss) {
    size_t i;

    if (!app_config || !iss || !iss[0]) return NULL;
    for (i = 0; i < app_config->oidc_rp.provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        const OIDCRPProviderConfig *p = &app_config->oidc_rp.providers[i];
        if (!p->backchannel_logout_enabled || !p->issuer) continue;
        if (strcmp(p->issuer, iss) == 0) return p;
    }
    return NULL;
}

void oidc_rp_backchannel_scratch_clear(OidcRpLogoutScratch *scratch) {
    if (!scratch) return;
    free(scratch->buf);
    free(scratch->alg);
    free(scratch->kid);
    free(scratch->sig);
    free(scratch->signing);
    json_decref(scratch->root);
    free(scratch->aud);
    memset(scratch, 0, sizeof(*scratch));
}

void oidc_rp_backchannel_claims_free(OidcRpLogoutClaims *claims) {
    if (!claims) return;
    free(claims->iss);
    free(claims->sub);
    free(claims->sid);
    free(claims->jti);
    memset(claims, 0, sizeof(*claims));
}

int oidc_rp_backchannel_accept(const OIDCRPProviderConfig *provider,
                              const char *jwks_uri, const char *logout_token,
                              time_t now, OidcRpLogoutClaims *out,
                              const char **error_out) {
    OidcRpLogoutScratch scratch;
    char *header_b64 = NULL;
    char *payload_b64 = NULL;
    char *sig_b64 = NULL;
    size_t signing_len = 0;
    size_t sig_len = 0;
    OidcRpIdTokenError verr;
    long long skew;
    long long nnow;
    json_t *iat_node;
    json_t *exp_node;
    json_t *events;
    json_t *event_body;

    memset(&scratch, 0, sizeof(scratch));
    if (out) memset(out, 0, sizeof(*out));
    if (error_out) *error_out = "malformed_logout_token";
    if (!provider || !provider->issuer || !provider->client_id || !provider->name ||
        !jwks_uri || !jwks_uri[0] || !logout_token || !out || !error_out) {
        return 1;
    }
    if (!split_jws(logout_token, &scratch.buf, &header_b64, &payload_b64, &sig_b64, &signing_len)) {
        return 1;
    }
    verr = parse_header(header_b64, &scratch.alg, &scratch.kid);
    if (verr != OIDC_RP_IDTOKEN_OK || !alg_is_allowed(provider, scratch.alg) ||
        strcmp(scratch.alg, "RS256") != 0) {
        if (verr == OIDC_RP_IDTOKEN_OK) *error_out = "invalid_logout_token";
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    scratch.sig = utils_base64url_decode(sig_b64, &sig_len);
    if (!scratch.sig || sig_len == 0) {
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    scratch.signing = malloc(signing_len);
    if (!scratch.signing) {
        *error_out = "temporarily_unavailable";
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    {
        size_t hlen = strlen(header_b64);
        size_t plen = strlen(payload_b64);
        memcpy(scratch.signing, header_b64, hlen);
        scratch.signing[hlen] = '.';
        memcpy(scratch.signing + hlen + 1u, payload_b64, plen);
    }
    verr = verify_signature(provider, jwks_uri, scratch.kid, scratch.signing, signing_len,
                            scratch.sig, sig_len);
    if (verr != OIDC_RP_IDTOKEN_OK) {
        *error_out = "invalid_logout_token";
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    scratch.root = oidc_rp_backchannel_payload(logout_token);
    if (!scratch.root) {
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    if (!copy_string_field(scratch.root, "iss", &out->iss) || !out->iss ||
        strcmp(out->iss, provider->issuer) != 0) {
        *error_out = "issuer_mismatch";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    if (!aud_contains(scratch.root, provider->client_id, &scratch.aud)) {
        *error_out = "audience_mismatch";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    skew = provider->backchannel_max_clock_skew_seconds;
    nnow = (long long)now;
    iat_node = json_object_get(scratch.root, "iat");
    if (!json_is_integer(iat_node)) {
        *error_out = "iat_out_of_range";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    {
        long long iv = json_integer_value(iat_node);
        if (iv > nnow + skew || nnow > iv + skew) {
            *error_out = "iat_out_of_range";
            oidc_rp_backchannel_claims_free(out);
            oidc_rp_backchannel_scratch_clear(&scratch);
            return 1;
        }
    }
    exp_node = json_object_get(scratch.root, "exp");
    if (exp_node) {
        long long ev;
        if (!json_is_integer(exp_node)) {
            *error_out = "token_expired";
            oidc_rp_backchannel_claims_free(out);
            oidc_rp_backchannel_scratch_clear(&scratch);
            return 1;
        }
        ev = json_integer_value(exp_node);
        if (nnow > ev + skew) {
            *error_out = "token_expired";
            oidc_rp_backchannel_claims_free(out);
            oidc_rp_backchannel_scratch_clear(&scratch);
            return 1;
        }
    }
    if (!copy_string_field(scratch.root, "jti", &out->jti) || !out->jti) {
        *error_out = "missing_jti";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    events = json_object_get(scratch.root, "events");
    event_body = json_is_object(events) ? json_object_get(events, OIDC_RP_BACKCHANNEL_EVENT) : NULL;
    if (!json_is_object(event_body)) {
        *error_out = "missing_events";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    if (json_object_get(scratch.root, "nonce") != NULL) {
        *error_out = "nonce_present";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    if (!copy_string_field(scratch.root, "sub", &out->sub) ||
        !copy_string_field(scratch.root, "sid", &out->sid)) {
        *error_out = "temporarily_unavailable";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    if ((!out->sub || !out->sub[0]) && (!out->sid || !out->sid[0])) {
        *error_out = "missing_sid_or_sub";
        oidc_rp_backchannel_claims_free(out);
        oidc_rp_backchannel_scratch_clear(&scratch);
        return 1;
    }
    oidc_rp_backchannel_scratch_clear(&scratch);
    *error_out = NULL;
    return 0;
}

bool oidc_rp_backchannel_jti_hash(const char *jti, char out[65]) {
    unsigned char dig[SHA256_DIGEST_LENGTH];
    static const char hex[] = "0123456789abcdef";
    size_t i;

    if (!jti || !out) return false;
    if (!SHA256((const unsigned char *)jti, strlen(jti), dig)) return false;
    for (i = 0; i < SHA256_DIGEST_LENGTH; i++) {
        out[i * 2u] = hex[dig[i] >> 4];
        out[(i * 2u) + 1u] = hex[dig[i] & 0x0fu];
    }
    out[64] = '\0';
    return true;
}

int oidc_rp_backchannel_record(const OIDCRPProviderConfig *provider, const char *jti_hash) {
    json_t *params;
    QueryResult *result;
    int n;

    if (!provider || !provider->name || !jti_hash) return -1;
    params = oidc_rp_idp_params_new();
    if (!params) return -1;
    oidc_rp_idp_param_string(params, "PROVIDER", provider->name);
    oidc_rp_idp_param_string(params, "JTI_HASH", jti_hash);
    oidc_rp_idp_param_int(params, "TTL_SECONDS", provider->backchannel_jti_ttl_seconds);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_LOGOUT_RECORD, params);
    json_decref(params);
    n = oidc_rp_idp_affected(result);
    free_query_result(result);
    if (n < 0) return -1;
    return n == 0 ? 0 : 1;
}

void oidc_rp_backchannel_sweep(void) {
    time_t now;
    json_t *params;
    QueryResult *result;
    const char *database;

    if (!app_config) return;
    database = app_config->oidc_rp.database;
    if (!database || database[0] == '\0' || !oidc_rp_idp_any_logout()) return;
    now = oidc_rp_idp_now();
    if (g_oidc_rp_logout_sweep_at != 0 && (now - g_oidc_rp_logout_sweep_at) < 60) return;
    g_oidc_rp_logout_sweep_at = now;
    params = json_object();
    if (!params) return;
    result = oidc_rp_idp_exec(OIDC_RP_QREF_LOGOUT_SWEEP, params);
    json_decref(params);
    free_query_result(result);
}

bool oidc_rp_backchannel_revoke_jwt(const char *jwt_hash) {
    json_t *params;
    QueryResult *result;
    bool ok;

    if (!jwt_hash || !jwt_hash[0]) return false;
    params = oidc_rp_idp_params_new();
    if (!params) return false;
    oidc_rp_idp_param_string(params, "TOKENHASH", jwt_hash);
    if (oidc_rp_idp_query_hook) {
        result = oidc_rp_idp_query_hook(19, params);
        json_decref(params);
        ok = result && result->success;
        free_query_result(result);
        if (!ok) return false;
        return oidc_rp_idp_delete_jwt(jwt_hash);
    }
    if (app_config && app_config->oidc_rp.database) {
        const char *database = app_config->oidc_rp.database;
        result = execute_auth_query(19, database, params);
        json_decref(params);
        ok = result && result->success;
        free_query_result(result);
        if (!ok) return false;
        delete_jwt_from_storage(jwt_hash, database);
        return oidc_rp_idp_delete_jwt(jwt_hash);
    }
    json_decref(params);
    return false;
}

bool oidc_rp_backchannel_revoke_account(int account_id) {
    json_t *params;
    QueryResult *result;
    bool ok;

    params = oidc_rp_idp_params_new();
    if (!params) return false;
    oidc_rp_idp_param_int(params, "ACCOUNTID", account_id);
    if (oidc_rp_idp_query_hook) {
        result = oidc_rp_idp_query_hook(20, params);
    } else if (app_config && app_config->oidc_rp.database) {
        result = execute_auth_query(20, app_config->oidc_rp.database, params);
    } else {
        json_decref(params);
        return false;
    }
    json_decref(params);
    ok = result && result->success;
    free_query_result(result);
    if (!ok) return false;
    return oidc_rp_idp_purge_account(account_id);
}

int oidc_rp_backchannel_end_sid(const char *provider_name, const char *sid) {
    json_t *params;
    QueryResult *result;
    json_t *rows;
    size_t i;
    size_t n;
    int http = 200;

    if (!provider_name || !sid || !sid[0]) return 503;
    params = oidc_rp_idp_params_new();
    if (!params) return 503;
    oidc_rp_idp_param_string(params, "PROVIDER", provider_name);
    oidc_rp_idp_param_string(params, "IDP_SID", sid);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_FIND_SID, params);
    json_decref(params);
    if (!result || !result->success) {
        free_query_result(result);
        return 503;
    }
    if (!result->data_json || !result->data_json[0]) {
        free_query_result(result);
        return 200;
    }
    rows = json_loads(result->data_json, 0, NULL);
    free_query_result(result);
    if (!rows || !json_is_array(rows)) {
        json_decref(rows);
        return 503;
    }
    n = json_array_size(rows);
    for (i = 0; i < n; i++) {
        char *hash = oidc_rp_idp_dup_field(json_array_get(rows, i), "jwt_hash");
        if (hash && hash[0] && !oidc_rp_backchannel_revoke_jwt(hash)) http = 503;
        free(hash);
    }
    json_decref(rows);
    return http;
}

int oidc_rp_backchannel_end_sub(const char *iss, const char *sub) {
    int identity_id = -1;
    int account_id = -1;
    bool db_error = false;
    const char *database;

    if (!iss || !sub || !app_config || !app_config->oidc_rp.database) return 503;
    database = app_config->oidc_rp.database;
    oidc_rp_link_query_080_lookup(iss, sub, database, &identity_id, &account_id, &db_error);
    if (db_error) return 503;
    if (identity_id < 0 || account_id < 0) return 200;
    if (!oidc_rp_backchannel_revoke_account(account_id)) return 503;
    return 200;
}

int oidc_rp_backchannel_process(const char *logout_token, time_t now, const char **error_out) {
    char *iss = NULL;
    const OIDCRPProviderConfig *provider;
    const OidcRpDiscoveryDoc *doc;
    OidcRpLogoutClaims claims;
    const char *why = NULL;
    char hash[65];
    int rec;
    int http;

    if (error_out) *error_out = NULL;
    if (!logout_token || !logout_token[0] || strlen(logout_token) > OIDC_RP_LOGOUT_TOKEN_MAX) {
        if (error_out) *error_out = "malformed_logout_token";
        return 400;
    }
    oidc_rp_backchannel_sweep();
    if (!oidc_rp_backchannel_peek_iss(logout_token, &iss)) {
        if (error_out) *error_out = "malformed_logout_token";
        return 400;
    }
    provider = oidc_rp_backchannel_provider(iss);
    if (!provider) {
        free(iss);
        if (error_out) *error_out = "unknown_issuer";
        return 400;
    }
    doc = oidc_rp_discovery_get(provider->name, provider->issuer, provider->verify_ssl,
                                provider->discovery_cache_seconds);
    if (!doc || !doc->jwks_uri || !doc->jwks_uri[0]) {
        free(iss);
        if (error_out) *error_out = "discovery_unavailable";
        return 400;
    }
    memset(&claims, 0, sizeof(claims));
    if (oidc_rp_backchannel_accept(provider, doc->jwks_uri, logout_token, now, &claims, &why) != 0) {
        free(iss);
        oidc_rp_backchannel_claims_free(&claims);
        if (why && strcmp(why, "temporarily_unavailable") == 0) {
            if (error_out) *error_out = why;
            return 503;
        }
        if (error_out) *error_out = why ? why : "invalid_logout_token";
        return 400;
    }
    free(iss);
    if (!oidc_rp_backchannel_jti_hash(claims.jti, hash)) {
        oidc_rp_backchannel_claims_free(&claims);
        if (error_out) *error_out = "temporarily_unavailable";
        return 503;
    }
    rec = oidc_rp_backchannel_record(provider, hash);
    if (rec == 0) {
        oidc_rp_backchannel_claims_free(&claims);
        if (error_out) *error_out = "replayed_jti";
        return 400;
    }
    if (rec < 0) {
        oidc_rp_backchannel_claims_free(&claims);
        if (error_out) *error_out = "temporarily_unavailable";
        return 503;
    }
    if (claims.sid && claims.sid[0]) http = oidc_rp_backchannel_end_sid(provider->name, claims.sid);
    else http = oidc_rp_backchannel_end_sub(claims.iss, claims.sub);
    oidc_rp_backchannel_claims_free(&claims);
    if (http != 200 && error_out) *error_out = "temporarily_unavailable";
    return http;
}

enum MHD_Result oidc_rp_backchannel_handle(struct MHD_Connection *connection,
                                          const char *url, const char *method,
                                          const char *version,
                                          const char *upload_data,
                                          size_t *upload_data_size,
                                          void **con_cls) {
    ApiPostBuffer *buffer = NULL;
    ApiBufferResult buf_result;
    const char *ctype;
    char *token;
    const char *why = NULL;
    int http;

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
    ctype = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Content-Type");
    if (!oidc_rp_backchannel_form_type(ctype)) {
        return oidc_rp_backchannel_send_error(connection, MHD_HTTP_BAD_REQUEST,
                                              "invalid_request", "malformed_logout_token");
    }
    token = oidc_rp_backchannel_form_token(buffer && buffer->data ? buffer->data : "",
                                          buffer ? buffer->size : 0);
    if (!token || !token[0]) {
        free(token);
        return oidc_rp_backchannel_send_error(connection, MHD_HTTP_BAD_REQUEST,
                                              "invalid_request", "malformed_logout_token");
    }
    /* A logout can be the first OIDC RP request. Discovery and JWKS
     * caches exist only after this init. process() maps a missing
     * cache to discovery_unavailable. */
    if (!oidc_rp_runtime_lazy_init()) {
        explicit_bzero(token, strlen(token));
        free(token);
        log_this(SR_AUTH, "OIDC RP back-channel: runtime init failed", LOG_LEVEL_ERROR, 0);
        return oidc_rp_backchannel_send_error(connection, MHD_HTTP_INTERNAL_SERVER_ERROR,
                                              "oidc_internal_error", NULL);
    }
    http = oidc_rp_backchannel_process(token, oidc_rp_idp_now(), &why);
    explicit_bzero(token, strlen(token));
    free(token);
    if (http == 200) return oidc_rp_backchannel_send_empty(connection);
    if (http == 503) {
        return oidc_rp_backchannel_send_error(connection, MHD_HTTP_SERVICE_UNAVAILABLE,
                                              "temporarily_unavailable", NULL);
    }
    return oidc_rp_backchannel_send_error(connection, MHD_HTTP_BAD_REQUEST,
                                          "invalid_request",
                                          why ? why : "invalid_logout_token");
}

enum MHD_Result oidc_rp_ingress_handle(struct MHD_Connection *connection,
                                      const char *url, const char *method,
                                      const char *version,
                                      const char *upload_data,
                                      size_t *upload_data_size,
                                      void **con_cls) {
    if (oidc_rp_backchannel_claims(method, oidc_rp_backchannel_router_path(url))) {
        return oidc_rp_backchannel_handle(connection, url, method, version,
                                          upload_data, upload_data_size, con_cls);
    }
    return oidc_rp_account_handle_post(connection, url, method, version,
                                      upload_data, upload_data_size, con_cls);
}
