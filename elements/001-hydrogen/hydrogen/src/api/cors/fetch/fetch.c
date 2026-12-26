/*
 * GET /api/cors/fetch?url=
 *
 * The handler validates the JWT, classifies the target, then fetches.
 * Policy failures use fixed messages and never echo the caller URL.
 */

#include <src/hydrogen.h>

#include <string.h>

#include <src/api/api_utils.h>
#include <src/api/conduit/helpers/auth_jwt_helper.h>

#if defined(USE_MOCK_AUTH_SERVICE_JWT)
#include <unity/mocks/mock_auth_service_jwt.h>
#endif

#include "fetch.h"

enum MHD_Result cors_proxy_send_error(struct MHD_Connection *connection, unsigned int status,
                                      const char *error, const char *message) {
    json_t *body;

    if (!connection) {
        return MHD_NO;
    }
    body = json_object();
    if (!body) {
        return MHD_NO;
    }
    json_object_set_new(body, "success", json_false());
    json_object_set_new(body, "error", json_string(error ? error : "Error"));
    json_object_set_new(body, "message", json_string(message ? message : ""));
    return api_send_json_response(connection, body, status);
}

enum MHD_Result cors_proxy_send_body(struct MHD_Connection *connection,
                                     const CorsFetchResult *result) {
    struct MHD_Response *raw;
    enum MHD_Result queued;
    void *data;
    const char *type;

    if (!connection || !result) {
        return MHD_NO;
    }
    if (result->body_len > 0 && !result->body) {
        return cors_proxy_send_error(connection, MHD_HTTP_INTERNAL_SERVER_ERROR, "Fetch failed",
                                     "Fetch could not start");
    }
    if (result->content_type[0] == '\0') {
        return cors_proxy_send_error(connection, MHD_HTTP_INTERNAL_SERVER_ERROR, "Fetch failed",
                                     "Fetch could not start");
    }
    data = result->body ? (void *)result->body : (void *)"";
    raw = MHD_create_response_from_buffer(result->body_len, data, MHD_RESPMEM_MUST_COPY);
    if (!raw) {
        return MHD_NO;
    }
    type = result->content_type;
    MHD_add_response_header(raw, "Content-Type", type);
    MHD_add_response_header(raw, "X-Content-Type-Options", "nosniff");
    MHD_add_response_header(raw, "Content-Security-Policy", "default-src 'none'; sandbox");
    MHD_add_response_header(raw, "Cache-Control", "private, no-store");
    MHD_add_response_header(raw, "Vary", "Authorization");
    api_add_cors_headers(raw, connection);
    api_add_configured_headers(raw);
    queued = MHD_queue_response(connection, MHD_HTTP_OK, raw);
    MHD_destroy_response(raw);
    return queued;
}

enum MHD_Result handle_cors_fetch_request(struct MHD_Connection *connection, const char *url,
                                          const char *method, const char *upload_data,
                                          size_t *upload_data_size, void **con_cls) {
    const char *target_url;
    CorsTarget target;
    CorsPolicyStatus policy;
    CorsFetchResult result;
    enum MHD_Result queued;

    (void)url;
    (void)upload_data;
    (void)upload_data_size;
    (void)con_cls;

    if (!method || strcmp(method, "GET") != 0) {
        return cors_proxy_send_error(connection, MHD_HTTP_METHOD_NOT_ALLOWED, "Method not allowed",
                                     "Only GET requests are supported");
    }

    {
        jwt_validation_result_t jwt_result;
        const char *auth_header;

        auth_header = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Authorization");
        if (!extract_and_validate_jwt(auth_header, &jwt_result)) {
            const char *error_msg = get_jwt_error_message(jwt_result.error);

            if (jwt_result.claims) {
                free_jwt_claims(jwt_result.claims);
            }
            (void)send_jwt_error_response(connection, error_msg, MHD_HTTP_UNAUTHORIZED);
            return MHD_YES;
        }
        if (!validate_jwt_claims(&jwt_result, connection)) {
            if (jwt_result.claims) {
                free_jwt_claims(jwt_result.claims);
            }
            return MHD_YES;
        }
        if (jwt_result.claims) {
            free_jwt_claims(jwt_result.claims);
        }
    }

    target_url = MHD_lookup_connection_value(connection, MHD_GET_ARGUMENT_KIND, "url");
    policy = cors_policy_check_url(target_url, &target);
    switch (policy) {
        case CORS_POLICY_MISSING:
        case CORS_POLICY_BAD_URL:
            return cors_proxy_send_error(connection, MHD_HTTP_BAD_REQUEST, "Bad URL",
                                         "The url parameter must be an https URL");
        case CORS_POLICY_BLOCKED:
            return cors_proxy_send_error(connection, MHD_HTTP_FORBIDDEN, "Blocked target",
                                         "The target address is not allowed");
        case CORS_POLICY_UNRESOLVED:
            return cors_proxy_send_error(connection, MHD_HTTP_BAD_GATEWAY, "Unresolvable target",
                                         "The target host could not be resolved");
        case CORS_POLICY_OK:
            break;
    }

    memset(&result, 0, sizeof(result));
    (void)cors_fetch_url(target_url, &target, &result);
    if (result.http_status == 0) {
        result.http_status = MHD_HTTP_BAD_GATEWAY;
    }
    if (result.http_status != MHD_HTTP_OK) {
        const char *error = result.error[0] ? result.error : "Bad gateway";
        const char *message = result.message[0] ? result.message : "The target request failed";

        queued = cors_proxy_send_error(connection, result.http_status, error, message);
        cors_fetch_result_clear(&result);
        return queued;
    }
    queued = cors_proxy_send_body(connection, &result);
    cors_fetch_result_clear(&result);
    return queued;
}
