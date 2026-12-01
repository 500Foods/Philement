/*
 * Personal access token HTTP endpoints.
 *
 * The account id and database come from the JWT on list, issue, and revoke.
 * Exchange takes only the secret. A wrong secret is 401 on that route because
 * the caller has no Lithium session. The profile page does not call exchange.
 */

#include <src/hydrogen.h>

#include <src/api/api_utils.h>
#include <src/api/conduit/auth_query/auth_query.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tokens.h"

#define ACCESS_TOKEN_SESSION_SECONDS 3600

json_t *access_token_error(const char *code, const char *message) {
    json_t *body = json_object();
    json_object_set_new(body, "error", json_string(code ? code : "error"));
    json_object_set_new(body, "message", json_string(message ? message : ""));
    return body;
}

void access_token_release(jwt_validation_result_t *jwt_result, json_t *request) {
    if (request) json_decref(request);
    if (jwt_result) {
        free_jwt_validation_result(jwt_result);
        free(jwt_result);
    }
}

enum MHD_Result access_token_send(struct MHD_Connection *connection,
                                  jwt_validation_result_t *jwt_result,
                                  json_t *request, json_t *body, unsigned int status) {
    access_token_release(jwt_result, request);
    return api_send_json_response(connection, body, status);
}

int access_token_session(jwt_validation_result_t *jwt_result, int *account_id,
                          const char **database, int *system_id, int *app_id) {
    jwt_claims_t *claims;

    if (!jwt_result || !jwt_result->claims) return 0;
    claims = jwt_result->claims;
    if (claims->user_id <= 0 || !claims->database || claims->database[0] == '\0') return 0;
    if (!access_token_database_ok(claims->database)) return 0;
    *account_id = claims->user_id;
    *database = claims->database;
    *system_id = claims->system_id;
    *app_id = claims->app_id;
    return 1;
}

int access_token_requested_roles(json_t *request, int *ids, size_t cap, size_t *count) {
    json_t *roles = json_object_get(request, "roles");
    size_t i;
    size_t n;

    if (!ids || !count) return 0;
    *count = 0;
    if (!json_is_array(roles)) return 0;
    n = json_array_size(roles);
    if (n == 0 || n > cap) return 0;
    for (i = 0; i < n; i++) {
        json_t *item = json_array_get(roles, i);
        if (!item || !json_is_integer(item) || json_integer_value(item) <= 0) return 0;
        ids[i] = (int)json_integer_value(item);
    }
    *count = n;
    return 1;
}

bool access_token_name_taken(json_t *rows, const char *name) {
    size_t i;
    size_t n;

    if (!rows || !name) return false;
    n = json_array_size(rows);
    for (i = 0; i < n; i++) {
        json_t *row = json_array_get(rows, i);
        const char *existing = json_string_value(json_object_get(row, "name"));
        if (existing && strcmp(existing, name) == 0) return true;
    }
    return false;
}

enum MHD_Result access_token_list_response(struct MHD_Connection *connection,
                                           jwt_validation_result_t *jwt_result) {
    int account_id = 0;
    int system_id = 0;
    int app_id = 0;
    const char *database = NULL;
    json_t *tokens = NULL;
    char *held = NULL;
    json_t *roles = NULL;
    json_t *body;
    int listed;
    int named;

    (void)system_id;
    (void)app_id;
    if (!access_token_session(jwt_result, &account_id, &database, &system_id, &app_id)) {
        return access_token_send(connection, jwt_result, NULL,
            access_token_error("invalid_account", "This session has no account."),
            MHD_HTTP_BAD_REQUEST);
    }

    listed = access_token_list(database, account_id, &tokens);
    named = access_token_held_roles(database, account_id, &held, &roles);
    free(held);
    if (listed != 1 || named != 1) {
        json_decref(tokens);
        json_decref(roles);
        log_this(SR_AUTH, "Access token list unavailable for account %d", LOG_LEVEL_ERROR, 1, account_id);
        return access_token_send(connection, jwt_result, NULL,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }

    body = json_object();
    json_object_set_new(body, "tokens", tokens);
    json_object_set_new(body, "roles", roles);
    return access_token_send(connection, jwt_result, NULL, body, MHD_HTTP_OK);
}

enum MHD_Result access_token_create(struct MHD_Connection *connection,
                                    jwt_validation_result_t *jwt_result, json_t *request) {
    int account_id = 0;
    int system_id = 0;
    int app_id = 0;
    const char *database = NULL;
    const char *name;
    const char *lifetime_name;
    int lifetime;
    int requested[ACCESS_TOKEN_ROLE_MAX];
    size_t requested_count = 0;
    char *held = NULL;
    json_t *named = NULL;
    char *ceiling = NULL;
    json_t *existing = NULL;
    char hint[ACCESS_TOKEN_HINT_LEN + 1];
    char *secret = NULL;
    json_t *body;
    int ceiling_code;
    int inserted;

    if (!access_token_session(jwt_result, &account_id, &database, &system_id, &app_id)) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("invalid_account", "This session has no account."),
            MHD_HTTP_BAD_REQUEST);
    }

    name = json_string_value(json_object_get(request, "name"));
    lifetime_name = json_string_value(json_object_get(request, "lifetime"));
    lifetime = access_token_lifetime_seconds(lifetime_name);
    if (!access_token_name_ok(name)) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("name", "Name must be 1 to 64 characters."),
            MHD_HTTP_BAD_REQUEST);
    }
    if (lifetime <= 0) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("lifetime", "Choose 1 day, 30 days, or 1 year."),
            MHD_HTTP_BAD_REQUEST);
    }
    if (!access_token_requested_roles(request, requested, ACCESS_TOKEN_ROLE_MAX, &requested_count)) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("roles", "Choose at least one role."),
            MHD_HTTP_BAD_REQUEST);
    }
    if (access_token_held_roles(database, account_id, &held, &named) != 1) {
        free(held);
        json_decref(named);
        return access_token_send(connection, jwt_result, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    json_decref(named);
    ceiling_code = access_token_ceiling(requested, requested_count, held, &ceiling);
    free(held);
    if (ceiling_code < 0) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    if (ceiling_code == 0) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("roles", "Choose roles this account holds."),
            MHD_HTTP_BAD_REQUEST);
    }

    if (access_token_list(database, account_id, &existing) != 1) {
        free(ceiling);
        json_decref(existing);
        return access_token_send(connection, jwt_result, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    if (json_array_size(existing) >= ACCESS_TOKEN_CAP) {
        json_decref(existing);
        free(ceiling);
        return access_token_send(connection, jwt_result, request,
            access_token_error("limit", "An account can hold 20 active tokens."),
            MHD_HTTP_CONFLICT);
    }
    if (access_token_name_taken(existing, name)) {
        json_decref(existing);
        free(ceiling);
        return access_token_send(connection, jwt_result, request,
            access_token_error("name", "That name is already in use."),
            MHD_HTTP_CONFLICT);
    }
    json_decref(existing);

    hint[0] = '\0';
    secret = access_token_issue_secret(database, hint, sizeof(hint));
    if (!secret) {
        free(ceiling);
        return access_token_send(connection, jwt_result, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }

    inserted = access_token_insert(database, account_id, system_id, app_id,
                                   name, hint, secret, ceiling, lifetime);
    if (inserted < 0) {
        free(ceiling);
        memset(secret, 0, strlen(secret));
        free(secret);
        return access_token_send(connection, jwt_result, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    if (inserted == 0) {
        free(ceiling);
        memset(secret, 0, strlen(secret));
        free(secret);
        return access_token_send(connection, jwt_result, request,
            access_token_error("name", "That name is already in use."),
            MHD_HTTP_CONFLICT);
    }

    body = json_object();
    json_object_set_new(body, "success", json_true());
    json_object_set_new(body, "token", json_string(secret));
    json_object_set_new(body, "hint", json_string(hint));
    json_object_set_new(body, "expires_in", json_integer(lifetime));
    json_object_set_new(body, "roles", json_string(ceiling));
    free(ceiling);
    memset(secret, 0, strlen(secret));
    free(secret);

    log_this(SR_AUTH, "Access token issued for account %d", LOG_LEVEL_DEBUG, 1, account_id);
    return access_token_send(connection, jwt_result, request, body, MHD_HTTP_OK);
}

enum MHD_Result handle_auth_tokens(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
) {
    jwt_validation_result_t *jwt_result = NULL;
    json_t *request;

    (void)url;
    (void)version;

    if (method && strcmp(method, "GET") == 0) {
        if (validate_jwt_from_header(connection, &jwt_result) != MHD_YES) return MHD_YES;
        return access_token_list_response(connection, jwt_result);
    }
    if (!method || strcmp(method, "POST") != 0) {
        return api_send_json_response(connection,
            access_token_error("method", "Method not allowed."),
            MHD_HTTP_METHOD_NOT_ALLOWED);
    }

    {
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
        if (validate_jwt_from_header(connection, &jwt_result) != MHD_YES) {
            api_free_post_buffer(con_cls);
            return MHD_YES;
        }
        request = api_parse_json_body(buffer);
        api_free_post_buffer(con_cls);
    }

    if (!request) {
        return access_token_send(connection, jwt_result, NULL,
            access_token_error("invalid_json", "Request body must be JSON."),
            MHD_HTTP_BAD_REQUEST);
    }
    return access_token_create(connection, jwt_result, request);
}

enum MHD_Result handle_auth_tokens_revoke(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
) {
    ApiPostBuffer *buffer = NULL;
    ApiBufferResult buf_result;
    jwt_validation_result_t *jwt_result = NULL;
    json_t *request;
    json_t *id_json;
    int account_id = 0;
    int system_id = 0;
    int app_id = 0;
    int token_id;
    const char *database = NULL;
    int revoked;

    (void)url;
    (void)version;
    (void)system_id;
    (void)app_id;

    buf_result = api_buffer_post_data(method, upload_data, upload_data_size, con_cls, &buffer);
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

    if (validate_jwt_from_header(connection, &jwt_result) != MHD_YES) {
        api_free_post_buffer(con_cls);
        return MHD_YES;
    }
    request = api_parse_json_body(buffer);
    api_free_post_buffer(con_cls);
    if (!request) {
        return access_token_send(connection, jwt_result, NULL,
            access_token_error("invalid_json", "Request body must be JSON."),
            MHD_HTTP_BAD_REQUEST);
    }
    if (!access_token_session(jwt_result, &account_id, &database, &system_id, &app_id)) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("invalid_account", "This session has no account."),
            MHD_HTTP_BAD_REQUEST);
    }

    id_json = json_object_get(request, "id");
    if (!id_json || !json_is_integer(id_json) || json_integer_value(id_json) <= 0) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("id", "Choose a token to revoke."),
            MHD_HTTP_BAD_REQUEST);
    }
    token_id = (int)json_integer_value(id_json);
    revoked = access_token_revoke(database, account_id, token_id);
    if (revoked < 0) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    if (revoked == 0) {
        return access_token_send(connection, jwt_result, request,
            access_token_error("not_found", "That token is not active."),
            MHD_HTTP_NOT_FOUND);
    }

    log_this(SR_AUTH, "Access token %d revoked for account %d", LOG_LEVEL_DEBUG, 2, token_id, account_id);
    {
        json_t *body = json_object();
        json_object_set_new(body, "success", json_true());
        return access_token_send(connection, jwt_result, request, body, MHD_HTTP_OK);
    }
}

enum MHD_Result handle_auth_token_exchange(
    struct MHD_Connection *connection,
    const char *url,
    const char *method,
    const char *version,
    const char *upload_data,
    size_t *upload_data_size,
    void **con_cls
) {
    ApiPostBuffer *buffer = NULL;
    ApiBufferResult buf_result;
    json_t *request;
    const char *secret;
    const char *tz;
    char database_name[65];
    char *client_ip;
    AccessTokenGrant grant;
    account_info_t *account;
    system_info_t system;
    char *jwt_token;
    char *jwt_hash;
    time_t issued_at;
    time_t expires_at;
    json_t *body;

    (void)url;
    (void)version;

    buf_result = api_buffer_post_data(method, upload_data, upload_data_size, con_cls, &buffer);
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

    request = api_parse_json_body(buffer);
    api_free_post_buffer(con_cls);
    if (!request) {
        return access_token_send(connection, NULL, NULL,
            access_token_error("invalid_json", "Request body must be JSON."),
            MHD_HTTP_BAD_REQUEST);
    }

    secret = json_string_value(json_object_get(request, "token"));
    if (!secret || !access_token_split(secret, database_name, sizeof(database_name))) {
        return access_token_send(connection, NULL, request,
            access_token_error("invalid_token", "Token is not recognized."),
            MHD_HTTP_BAD_REQUEST);
    }

    tz = access_token_timezone(json_string_value(json_object_get(request, "tz")));
    client_ip = api_get_client_ip(connection);
    memset(&grant, 0, sizeof(grant));
    {
        int loaded = access_token_load(secret, client_ip, &grant);
        if (loaded < 0) {
            free(client_ip);
            access_token_grant_clear(&grant);
            return access_token_send(connection, NULL, request,
                access_token_error("unavailable", "Tokens are unavailable. Try again."),
                MHD_HTTP_SERVICE_UNAVAILABLE);
        }
        if (loaded == 0) {
            free(client_ip);
            access_token_grant_clear(&grant);
            return access_token_send(connection, NULL, request,
                access_token_error("invalid_token", "Token is not valid."),
                MHD_HTTP_UNAUTHORIZED);
        }
    }

    account = calloc(1, sizeof(*account));
    if (!account) {
        free(client_ip);
        access_token_grant_clear(&grant);
        return access_token_send(connection, NULL, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    account->id = grant.account_id;
    account->username = grant.username;
    account->roles = grant.roles;
    account->pat_id = grant.token_id;
    grant.username = NULL;
    grant.roles = strdup(account->roles ? account->roles : "");
    if (!grant.roles) {
        free_account_info(account);
        free(client_ip);
        access_token_grant_clear(&grant);
        return access_token_send(connection, NULL, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    memset(&system, 0, sizeof(system));
    system.system_id = grant.system_id;
    system.app_id = grant.app_id;

    issued_at = time(NULL);
    jwt_token = generate_jwt(account, &system, client_ip ? client_ip : "", tz, grant.database, issued_at);
    free_account_info(account);
    if (!jwt_token) {
        free(client_ip);
        access_token_grant_clear(&grant);
        return access_token_send(connection, NULL, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }

    jwt_hash = compute_token_hash(jwt_token);
    expires_at = issued_at + ACCESS_TOKEN_SESSION_SECONDS;
    if (!jwt_hash || !store_jwt(grant.account_id, jwt_hash, expires_at, grant.system_id, grant.app_id,
                                grant.database, client_ip ? client_ip : "")) {
        free(jwt_hash);
        free(jwt_token);
        free(client_ip);
        access_token_grant_clear(&grant);
        return access_token_send(connection, NULL, request,
            access_token_error("unavailable", "Tokens are unavailable. Try again."),
            MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    free(jwt_hash);
    free(client_ip);

    body = json_object();
    json_object_set_new(body, "success", json_true());
    json_object_set_new(body, "token", json_string(jwt_token));
    json_object_set_new(body, "expires_at", json_integer((long long)expires_at));
    json_object_set_new(body, "roles", json_string(grant.roles ? grant.roles : ""));
    free(jwt_token);
    log_this(SR_AUTH, "Access token %d exchanged for account %d",
             LOG_LEVEL_DEBUG, 2, grant.token_id, grant.account_id);
    access_token_grant_clear(&grant);
    return access_token_send(connection, NULL, request, body, MHD_HTTP_OK);
}
