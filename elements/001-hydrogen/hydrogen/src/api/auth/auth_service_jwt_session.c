/*
 * Session claims for JWT minting.
 *
 * Called from generate_jwt_with_oidc() and generate_new_jwt() when the
 * database connection has ClaimParams and a positive SessionClaimsQueryRef.
 * The query result column is session_claims. One JSON object is stored on
 * the token as "session". Anything else refuses the token.
 */

#include <src/hydrogen.h>

#include <jansson.h>
#include <stdlib.h>
#include <string.h>

#include "auth_service.h"
#include "auth_service_database.h"
#include "auth_service_jwt.h"
#include <src/config/config_databases.h>

jwt_session_status_t jwt_session_fail(int account_id, const char* database,
                                      int query_ref, const char* reason) {
    log_this("AUTH",
             "Session claims refused for account_id=%d on %s (QueryRef %d): %s",
             LOG_LEVEL_ERROR, 4,
             account_id,
             database ? database : "",
             query_ref,
             reason ? reason : "query failed");
    return JWT_SESSION_FAILED;
}

json_t* jwt_session_parse_cell(json_t* cell) {
    json_t* parsed;

    if (!cell) {
        return NULL;
    }
    if (json_is_object(cell)) {
        return json_deep_copy(cell);
    }
    if (!json_is_string(cell)) {
        return NULL;
    }
    parsed = json_loads(json_string_value(cell), 0, NULL);
    if (!parsed || !json_is_object(parsed)) {
        json_decref(parsed);
        return NULL;
    }
    return parsed;
}

json_t* jwt_session_object_from_result(QueryResult* result, const char** reason) {
    json_t* rows;
    json_t* row;
    json_t* cell;
    json_t* session;

    *reason = "result was not one row";
    if (!result || !result->success) {
        *reason = "query missing or failed";
        return NULL;
    }
    if (!result->data_json || result->data_json[0] == '\0') {
        return NULL;
    }
    rows = json_loads(result->data_json, 0, NULL);
    if (!rows || !json_is_array(rows) || json_array_size(rows) != 1) {
        json_decref(rows);
        return NULL;
    }
    row = json_array_get(rows, 0);
    if (!json_is_object(row)) {
        json_decref(rows);
        return NULL;
    }
    cell = json_object_get(row, "session_claims");
    if (!cell) {
        cell = json_object_get(row, "SESSION_CLAIMS");
    }
    if (!cell) {
        *reason = "session_claims column missing";
        json_decref(rows);
        return NULL;
    }
    session = jwt_session_parse_cell(cell);
    json_decref(rows);
    if (!session) {
        *reason = "session_claims was not a JSON object";
        return NULL;
    }
    *reason = NULL;
    return session;
}

jwt_session_status_t jwt_session_load(int account_id, const char* database, json_t** out) {
    const DatabaseConnection* conn;
    json_t* params;
    json_t* integer_params;
    QueryResult* result;
    json_t* session;
    const char* reason = NULL;

    if (out) {
        *out = NULL;
    }
    if (!out) {
        return JWT_SESSION_FAILED;
    }
    if (!app_config || !database || database[0] == '\0') {
        return JWT_SESSION_OFF;
    }
    conn = find_database_connection(&app_config->databases, database);
    if (!conn || conn->claim_param_count <= 0 || conn->session_claims_query_ref <= 0) {
        return JWT_SESSION_OFF;
    }
    if (account_id <= 0) {
        return jwt_session_fail(account_id, database, conn->session_claims_query_ref,
                                 "account id is not positive");
    }

    params = json_object();
    integer_params = json_object();
    if (!params || !integer_params) {
        json_decref(params);
        json_decref(integer_params);
        return jwt_session_fail(account_id, database, conn->session_claims_query_ref,
                                 "query missing or failed");
    }
    json_object_set_new(integer_params, "ACCOUNTID", json_integer(account_id));
    json_object_set_new(params, "INTEGER", integer_params);

    result = execute_auth_query(conn->session_claims_query_ref, database, params);
    json_decref(params);
    if (!result) {
        return jwt_session_fail(account_id, database, conn->session_claims_query_ref,
                                 "query missing or failed");
    }

    session = jwt_session_object_from_result(result, &reason);
    free_query_result(result);
    if (!session) {
        return jwt_session_fail(account_id, database, conn->session_claims_query_ref,
                                 reason ? reason : "query missing or failed");
    }
    *out = session;
    return JWT_SESSION_READY;
}

char* jwt_payload_attach_session(char* payload_json, json_t* session) {
    json_t* payload;
    char* dumped;

    if (!payload_json || !session || !json_is_object(session)) {
        free(payload_json);
        json_decref(session);
        return NULL;
    }
    payload = json_loads(payload_json, 0, NULL);
    free(payload_json);
    if (!payload || !json_is_object(payload)) {
        json_decref(payload);
        json_decref(session);
        return NULL;
    }
    if (json_object_set(payload, "session", session) != 0) {
        json_decref(session);
        json_decref(payload);
        log_this("AUTH", "Failed to encode JWT payload with session claims", LOG_LEVEL_ERROR, 0);
        return NULL;
    }
    json_decref(session);
    dumped = json_dumps(payload, JSON_COMPACT);
    json_decref(payload);
    if (!dumped) {
        log_this("AUTH", "Failed to encode JWT payload with session claims", LOG_LEVEL_ERROR, 0);
    }
    return dumped;
}

bool jwt_payload_apply_session(char** payload_json, int account_id, const char* database) {
    json_t* session = NULL;
    jwt_session_status_t status;
    char* attached;

    if (!payload_json || !*payload_json) {
        return false;
    }
    status = jwt_session_load(account_id, database, &session);
    if (status == JWT_SESSION_OFF) {
        return true;
    }
    if (status != JWT_SESSION_READY) {
        free(*payload_json);
        *payload_json = NULL;
        json_decref(session);
        return false;
    }
    attached = jwt_payload_attach_session(*payload_json, session);
    *payload_json = attached;
    return attached != NULL;
}
