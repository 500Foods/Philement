/*
 * POST /api/auth/password and GET /api/auth/oidc/account.
 *
 * The password write uses QueryRef 52 from the server. Conduit clients
 * cannot call that query. The account id always comes from the JWT.
 */

#include <src/hydrogen.h>
#include <src/api/api_utils.h>
#include <src/api/auth/auth_service.h>
#include <src/api/auth/oidc_rp/oidc_rp_service.h>
#include <src/api/conduit/auth_query/auth_query.h>

#include "password.h"

const char *password_change_reject(const char *current_password, const char *new_password) {
    if (!current_password || !new_password) return "invalid_password";

    size_t current_len = strlen(current_password);
    size_t new_len = strlen(new_password);
    if (current_len < 1 || current_len > 128) return "invalid_password";
    if (new_len < 8 || new_len > 128) return "invalid_password";
    if (strcmp(current_password, new_password) == 0) return "unchanged";
    return NULL;
}

const char *password_change_message(const char *code) {
    if (code && strcmp(code, "unchanged") == 0) {
        return "Choose a different password.";
    }
    if (code && strcmp(code, "current_password") == 0) {
        return "Current password is not correct.";
    }
    return "Password must be 8 to 128 characters.";
}

char *oidc_account_password_url(const char *issuer) {
    if (!issuer || !*issuer) return NULL;
    if (strncmp(issuer, "https://", 8) != 0 && strncmp(issuer, "http://", 7) != 0) {
        return NULL;
    }

    size_t len = strlen(issuer);
    while (len > 0 && issuer[len - 1] == '/') len--;
    if (len == 0) return NULL;

    char *url = NULL;
    if (asprintf(&url, "%.*s/account/account-security/signing-in", (int)len, issuer) < 0) {
        return NULL;
    }
    return url;
}

json_t *password_error_body(const char *code, const char *message) {
    json_t *body = json_object();
    json_object_set_new(body, "error", json_string(code ? code : "error"));
    json_object_set_new(body, "message", json_string(message ? message : ""));
    return body;
}

void password_release(jwt_validation_result_t *jwt_result, json_t *request) {
    if (request) json_decref(request);
    if (jwt_result) {
        free_jwt_validation_result(jwt_result);
        free(jwt_result);
    }
}

enum MHD_Result password_send(struct MHD_Connection *connection, jwt_validation_result_t *jwt_result,
                              json_t *request, json_t *body, unsigned int status) {
    password_release(jwt_result, request);
    return api_send_json_response(connection, body, status);
}

enum MHD_Result handle_post_auth_password(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
) {
    (void)url;
    (void)version;

    ApiPostBuffer *buffer = NULL;
    ApiBufferResult buf_result = api_buffer_post_data(method, upload_data, upload_data_size, con_cls, &buffer);
    switch (buf_result) {
        case API_BUFFER_CONTINUE:
            return MHD_YES;
        case API_BUFFER_ERROR:
            return api_send_error_and_cleanup(connection, con_cls,
                "Request processing error", MHD_HTTP_INTERNAL_SERVER_ERROR);
        case API_BUFFER_METHOD_ERROR:
            return api_send_error_and_cleanup(connection, con_cls,
                "Method not allowed - use POST", MHD_HTTP_METHOD_NOT_ALLOWED);
        case API_BUFFER_COMPLETE:
            break;
    }

    jwt_validation_result_t *jwt_result = NULL;
    if (validate_jwt_from_header(connection, &jwt_result) != MHD_YES) {
        api_free_post_buffer(con_cls);
        return MHD_YES;
    }

    json_t *request = api_parse_json_body(buffer);
    api_free_post_buffer(con_cls);
    if (!request) {
        return password_send(connection, jwt_result, NULL,
            password_error_body("invalid_json", "Request body must be JSON."),
            MHD_HTTP_BAD_REQUEST);
    }

    const char *current_password = json_string_value(json_object_get(request, "current_password"));
    const char *new_password = json_string_value(json_object_get(request, "new_password"));
    const char *reject = password_change_reject(current_password, new_password);
    if (reject) {
        return password_send(connection, jwt_result, request,
            password_error_body(reject, password_change_message(reject)),
            MHD_HTTP_BAD_REQUEST);
    }

    int account_id = jwt_result->claims ? jwt_result->claims->user_id : 0;
    const char *database = jwt_result->claims ? jwt_result->claims->database : NULL;
    if (account_id <= 0 || !database || !*database) {
        return password_send(connection, jwt_result, request,
            password_error_body("invalid_account", "This session has no account."),
            MHD_HTTP_BAD_REQUEST);
    }

    account_info_t account;
    memset(&account, 0, sizeof(account));
    int verify_code = verify_password_and_status_code(current_password, account_id, database, &account);
    free(account.username);
    account.username = NULL;

    if (verify_code < 0) {
        log_this(SR_AUTH, "Password change unavailable for account_id=%d", LOG_LEVEL_ERROR, 1, account_id);
        return password_send(connection, jwt_result, request,
            password_error_body("unavailable", "Password change is unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    if (verify_code == 0) {
        log_this(SR_AUTH, "Password change refused for account_id=%d", LOG_LEVEL_ALERT, 1, account_id);
        return password_send(connection, jwt_result, request,
            password_error_body("current_password", password_change_message("current_password")),
            MHD_HTTP_BAD_REQUEST);
    }

    char *hashed_password = compute_password_hash(new_password, account_id);
    if (!hashed_password) {
        log_this(SR_AUTH, "Password change hash failed for account_id=%d", LOG_LEVEL_ERROR, 1, account_id);
        return password_send(connection, jwt_result, request,
            password_error_body("unavailable", "Password change is unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }

    json_t *pw_params = json_object();
    json_t *pw_integer = json_object();
    json_t *pw_string = json_object();
    json_object_set_new(pw_integer, "ACCOUNTID", json_integer(account_id));
    json_object_set_new(pw_string, "PASSWORDHASH", json_string(hashed_password));
    json_object_set_new(pw_params, "INTEGER", pw_integer);
    json_object_set_new(pw_params, "STRING", pw_string);
    memset(hashed_password, 0, strlen(hashed_password));
    free(hashed_password);

    QueryResult *pw_result = execute_auth_query(52, database, pw_params);
    json_decref(pw_params);

    if (!pw_result || !pw_result->success) {
        log_this(SR_AUTH, "Password change store failed for account_id=%d", LOG_LEVEL_ERROR, 1, account_id);
        free_query_result(pw_result);
        return password_send(connection, jwt_result, request,
            password_error_body("store_failed", "The password was not changed."),
            MHD_HTTP_INTERNAL_SERVER_ERROR);
    }
    free_query_result(pw_result);

    log_this(SR_AUTH, "Password changed for account_id=%d", LOG_LEVEL_STATE, 1, account_id);
    json_t *ok = json_object();
    json_object_set_new(ok, "success", json_true());
    return password_send(connection, jwt_result, request, ok, MHD_HTTP_OK);
}

enum MHD_Result handle_get_auth_oidc_account(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
) {
    (void)url;
    (void)version;
    (void)upload_data;
    (void)upload_data_size;
    (void)con_cls;

    if (!method || strcmp(method, "GET") != 0) {
        return api_send_json_response(connection,
            password_error_body("method", "Method not allowed - use GET"),
            MHD_HTTP_METHOD_NOT_ALLOWED);
    }

    jwt_validation_result_t *jwt_result = NULL;
    if (validate_jwt_from_header(connection, &jwt_result) != MHD_YES) {
        return MHD_YES;
    }

    const char *provider_name = (jwt_result->claims && jwt_result->claims->idp_provider)
        ? jwt_result->claims->idp_provider : NULL;
    if (!provider_name || !*provider_name) {
        json_t *none = json_object();
        json_object_set_new(none, "url", json_null());
        json_object_set_new(none, "provider", json_null());
        json_object_set_new(none, "label", json_null());
        return password_send(connection, jwt_result, NULL, none, MHD_HTTP_OK);
    }

    if (!app_config || !app_config->oidc_rp.enabled) {
        return password_send(connection, jwt_result, NULL,
            password_error_body("oidc_disabled", "Sign-in provider is not available."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }

    const OIDCRPProviderConfig *provider = oidc_rp_find_provider(provider_name);
    if (!provider) {
        return password_send(connection, jwt_result, NULL,
            password_error_body("unknown_provider", "Sign-in provider is not configured."),
            MHD_HTTP_NOT_FOUND);
    }

    char *account_url = oidc_account_password_url(provider->issuer);
    if (!account_url) {
        return password_send(connection, jwt_result, NULL,
            password_error_body("unknown_provider", "Sign-in provider has no account page."),
            MHD_HTTP_NOT_FOUND);
    }

    const char *label = (provider->label && *provider->label) ? provider->label : provider->name;
    json_t *body = json_object();
    json_object_set_new(body, "url", json_string(account_url));
    json_object_set_new(body, "provider", json_string(provider_name));
    json_object_set_new(body, "label", json_string(label ? label : provider_name));
    free(account_url);
    return password_send(connection, jwt_result, NULL, body, MHD_HTTP_OK);
}
