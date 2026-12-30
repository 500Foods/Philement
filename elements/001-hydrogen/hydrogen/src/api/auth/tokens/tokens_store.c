/*
 * Database calls for personal access tokens.
 * QueryRefs 175-180 run through execute_auth_query. Conduit clients cannot call them.
 * The secret and its hash are not written to the log.
 */

#include <src/hydrogen.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <src/utils/utils_crypto.h>

#include "tokens.h"

int access_token_field_int(json_t *row, const char *name, int fallback) {
    json_t *value = access_token_field(row, name);
    if (!value) return fallback;
    if (json_is_integer(value)) return (int)json_integer_value(value);
    if (json_is_string(value) && json_string_value(value)) {
        return (int)strtol(json_string_value(value), NULL, 10);
    }
    return fallback;
}

char *access_token_field_text(json_t *row, const char *name) {
    json_t *value = access_token_field(row, name);
    char rendered[32];

    if (!value || json_is_null(value)) return NULL;
    if (json_is_string(value)) {
        const char *text = json_string_value(value);
        return text ? strdup(text) : NULL;
    }
    if (json_is_integer(value)) {
        snprintf(rendered, sizeof(rendered), "%lld", (long long)json_integer_value(value));
        return strdup(rendered);
    }
    return NULL;
}

void access_token_grant_clear(AccessTokenGrant *grant) {
    if (!grant) return;
    free(grant->username);
    free(grant->roles);
    memset(grant, 0, sizeof(*grant));
}

char *access_token_issue_secret(const char *database, char *hint, size_t hint_cap) {
    unsigned char raw[32];
    char *body;
    char *secret;

    if (!access_token_database_ok(database) || !hint) return NULL;
    if (!utils_random_bytes(raw, sizeof(raw))) return NULL;
    body = utils_base64url_encode(raw, sizeof(raw));
    memset(raw, 0, sizeof(raw));
    if (!body) return NULL;

    secret = access_token_format(database, body);
    if (secret && !access_token_hint(body, hint, hint_cap)) {
        memset(secret, 0, strlen(secret));
        free(secret);
        secret = NULL;
    }
    memset(body, 0, strlen(body));
    free(body);
    return secret;
}

json_t *access_token_copy_value(json_t *value) {
    json_t *copy;

    if (!value || json_is_null(value)) return json_null();
    copy = json_deep_copy(value);
    return copy ? copy : json_null();
}

json_t *access_token_rows(QueryResult *result) {
    json_t *rows;

    if (!result || !result->success) return NULL;
    if (!result->data_json || result->data_json[0] == '\0') return json_array();
    rows = json_loads(result->data_json, 0, NULL);
    if (!rows || !json_is_array(rows)) {
        json_decref(rows);
        return json_array();
    }
    return rows;
}

json_t *access_token_params(json_t *strings, json_t *integers) {
    json_t *params = json_object();
    if (!params) {
        json_decref(strings);
        json_decref(integers);
        return NULL;
    }
    if (strings) json_object_set_new(params, "STRING", strings);
    if (integers) json_object_set_new(params, "INTEGER", integers);
    return params;
}

void access_token_touch(const char *database, int token_id, int account_id, const char *client_ip) {
    json_t *strings = json_object();
    json_t *integers = json_object();
    json_t *params;
    QueryResult *result;

    if (!database || token_id <= 0 || account_id <= 0 || !strings || !integers) {
        json_decref(strings);
        json_decref(integers);
        return;
    }
    json_object_set_new(strings, "IPADDRESS", json_string(client_ip ? client_ip : ""));
    json_object_set_new(integers, "TOKENID", json_integer(token_id));
    json_object_set_new(integers, "ACCOUNTID", json_integer(account_id));
    params = access_token_params(strings, integers);
    if (!params) return;

    result = execute_auth_query(ACCESS_TOKEN_Q_TOUCH, database, params);
    json_decref(params);
    if (!result || !result->success) {
        log_this(SR_AUTH, "Access token touch failed for account %d token %d",
                 LOG_LEVEL_ERROR, 2, account_id, token_id);
    }
    free_query_result(result);
}

int access_token_load(const char *secret, const char *client_ip, AccessTokenGrant *grant) {
    char database[65];
    char *hash;
    json_t *strings;
    json_t *params;
    json_t *rows;
    json_t *row;
    QueryResult *result;
    char *ceiling;
    char *held;
    char *live;
    int token_id;
    int account_id;

    if (!grant) return 0;
    access_token_grant_clear(grant);
    if (!secret || !access_token_split(secret, database, sizeof(database))) return 0;

    hash = compute_token_hash(secret);
    if (!hash) return -1;
    strings = json_object();
    if (!strings) {
        memset(hash, 0, strlen(hash));
        free(hash);
        return -1;
    }
    json_object_set_new(strings, "HASH", json_string(hash));
    memset(hash, 0, strlen(hash));
    free(hash);

    params = access_token_params(strings, NULL);
    if (!params) return -1;
    result = execute_auth_query(ACCESS_TOKEN_Q_LOOKUP, database, params);
    json_decref(params);
    if (!result) return -1;

    rows = access_token_rows(result);
    free_query_result(result);
    if (!rows) return -1;
    if (json_array_size(rows) == 0) {
        json_decref(rows);
        return 0;
    }

    row = json_array_get(rows, 0);
    token_id = access_token_field_int(row, "token_id", 0);
    account_id = access_token_field_int(row, "account_id", 0);
    grant->system_id = access_token_field_int(row, "system_id", 0);
    grant->app_id = access_token_field_int(row, "app_id", 0);
    grant->username = access_token_field_text(row, "username");
    ceiling = access_token_field_text(row, "roles");
    json_decref(rows);

    if (token_id <= 0 || account_id <= 0 || !ceiling) {
        free(ceiling);
        access_token_grant_clear(grant);
        return 0;
    }

    held = auth_roles_from_database(account_id, database);
    if (!held) {
        free(ceiling);
        access_token_grant_clear(grant);
        return -1;
    }
    live = access_token_intersect_roles(ceiling, held);
    free(ceiling);
    free(held);
    if (!live) {
        access_token_grant_clear(grant);
        return -1;
    }
    if (live[0] == '\0') {
        free(live);
        access_token_grant_clear(grant);
        return 0;
    }

    grant->token_id = token_id;
    grant->account_id = account_id;
    grant->roles = live;
    memcpy(grant->database, database, sizeof(grant->database));
    access_token_touch(database, token_id, account_id, client_ip);
    return 1;
}

int access_token_accept_ex(const char *secret, const char *client_ip,
                            char **sub, char **roles, char **database,
                            int *token_id_out) {
    AccessTokenGrant grant;
    char rendered[32];
    int loaded;
    int token_id = 0;

    if (token_id_out) *token_id_out = 0;
    if (sub) *sub = NULL;
    if (roles) *roles = NULL;
    if (database) *database = NULL;
    if (!sub || !roles || !database) return 0;

    memset(&grant, 0, sizeof(grant));
    loaded = access_token_load(secret, client_ip, &grant);
    if (loaded != 1) return loaded;

    token_id = grant.token_id;
    snprintf(rendered, sizeof(rendered), "%d", grant.account_id);
    *sub = strdup(rendered);
    *roles = grant.roles;
    grant.roles = NULL;
    *database = strdup(grant.database);
    access_token_grant_clear(&grant);
    if (!*sub || !*roles || !*database) {
        free(*sub);
        free(*roles);
        free(*database);
        *sub = NULL;
        *roles = NULL;
        *database = NULL;
        if (token_id_out) *token_id_out = 0;
        return -1;
    }
    if (token_id_out) *token_id_out = token_id;
    return 1;
}

int access_token_list(const char *database, int account_id, json_t **out) {
    json_t *integers;
    json_t *params;
    json_t *rows;
    json_t *clean;
    QueryResult *result;
    size_t i;
    size_t n;

    if (!out) return -1;
    *out = NULL;
    if (!database || account_id <= 0) return -1;

    integers = json_object();
    if (!integers) return -1;
    json_object_set_new(integers, "ACCOUNTID", json_integer(account_id));
    params = access_token_params(NULL, integers);
    if (!params) return -1;

    result = execute_auth_query(ACCESS_TOKEN_Q_LIST, database, params);
    json_decref(params);
    if (!result) return -1;
    rows = access_token_rows(result);
    free_query_result(result);
    if (!rows) return -1;

    clean = json_array();
    if (!clean) {
        json_decref(rows);
        return -1;
    }
    n = json_array_size(rows);
    for (i = 0; i < n; i++) {
        json_t *row = json_array_get(rows, i);
        json_t *item = json_object();
        json_t *expires_at;
        json_t *last_used_at;
        json_t *created_at;
        char *name;
        char *hint;
        char *roles;
        char *ip;

        if (!item) {
            json_decref(clean);
            json_decref(rows);
            return -1;
        }
        name = access_token_field_text(row, "name");
        hint = access_token_field_text(row, "hint");
        roles = access_token_field_text(row, "roles");
        ip = access_token_field_text(row, "last_used_ip");
        expires_at = access_token_field(row, "expires_at");
        last_used_at = access_token_field(row, "last_used_at");
        created_at = access_token_field(row, "created_at");

        json_object_set_new(item, "id", json_integer(access_token_field_int(row, "token_id", 0)));
        json_object_set_new(item, "name", json_string(name ? name : ""));
        json_object_set_new(item, "hint", json_string(hint ? hint : ""));
        json_object_set_new(item, "roles", json_string(roles ? roles : ""));
        json_object_set_new(item, "expires_at", access_token_copy_value(expires_at));
        json_object_set_new(item, "last_used_at", access_token_copy_value(last_used_at));
        json_object_set_new(item, "last_used_ip", ip ? json_string(ip) : json_null());
        json_object_set_new(item, "created_at", access_token_copy_value(created_at));
        free(name);
        free(hint);
        free(roles);
        free(ip);
        json_array_append_new(clean, item);
    }
    json_decref(rows);
    *out = clean;
    return 1;
}

int access_token_held_roles(const char *database, int account_id, char **held, json_t **named) {
    int ids[ACCESS_TOKEN_ROLE_MAX];
    size_t count = 0;
    size_t i;
    json_t *list;

    if (!held || !named) return -1;
    *held = NULL;
    *named = NULL;
    if (!database || account_id <= 0) return -1;

    *held = auth_roles_from_database(account_id, database);
    if (!*held) return -1;
    if (!access_token_parse_roles(*held, ids, ACCESS_TOKEN_ROLE_MAX, &count)) {
        free(*held);
        *held = NULL;
        return -1;
    }

    list = json_array();
    if (!list) {
        free(*held);
        *held = NULL;
        return -1;
    }
    for (i = 0; i < count; i++) {
        json_t *integers = json_object();
        json_t *params;
        json_t *rows;
        json_t *item;
        QueryResult *result;
        char *name = NULL;

        if (!integers) {
            json_decref(list);
            free(*held);
            *held = NULL;
            return -1;
        }
        json_object_set_new(integers, "ROLEID", json_integer(ids[i]));
        params = access_token_params(NULL, integers);
        if (!params) {
            json_decref(list);
            free(*held);
            *held = NULL;
            return -1;
        }
        result = execute_auth_query(155, database, params);
        json_decref(params);
        rows = access_token_rows(result);
        free_query_result(result);
        if (rows && json_array_size(rows) > 0) {
            name = access_token_field_text(json_array_get(rows, 0), "name");
        }
        json_decref(rows);

        item = json_object();
        if (!item) {
            free(name);
            json_decref(list);
            free(*held);
            *held = NULL;
            return -1;
        }
        json_object_set_new(item, "id", json_integer(ids[i]));
        if (name) {
            json_object_set_new(item, "name", json_string(name));
            free(name);
        } else {
            char fallback[16];
            snprintf(fallback, sizeof(fallback), "%d", ids[i]);
            json_object_set_new(item, "name", json_string(fallback));
        }
        json_array_append_new(list, item);
    }
    *named = list;
    return 1;
}

int access_token_insert(const char *database, int account_id, int system_id, int app_id,
                         const char *name, const char *hint, const char *secret,
                         const char *roles, int lifetime_seconds) {
    char *hash;
    json_t *strings;
    json_t *integers;
    json_t *params;
    QueryResult *result;
    int stored;

    if (!database || account_id <= 0 || !name || !hint || !secret || !roles || lifetime_seconds <= 0) {
        return 0;
    }
    hash = compute_token_hash(secret);
    if (!hash) return -1;

    strings = json_object();
    integers = json_object();
    if (!strings || !integers) {
        json_decref(strings);
        json_decref(integers);
        memset(hash, 0, strlen(hash));
        free(hash);
        return -1;
    }
    json_object_set_new(strings, "NAME", json_string(name));
    json_object_set_new(strings, "HINT", json_string(hint));
    json_object_set_new(strings, "HASH", json_string(hash));
    json_object_set_new(strings, "ROLES", json_string(roles));
    json_object_set_new(integers, "ACCOUNTID", json_integer(account_id));
    json_object_set_new(integers, "SYSTEMID", json_integer(system_id));
    json_object_set_new(integers, "APPID", json_integer(app_id));
    json_object_set_new(integers, "LIFETIME", json_integer(lifetime_seconds));
    memset(hash, 0, strlen(hash));
    free(hash);

    params = access_token_params(strings, integers);
    if (!params) return -1;
    result = execute_auth_query(ACCESS_TOKEN_Q_INSERT, database, params);
    json_decref(params);
    if (!result) return -1;
    stored = result->success ? 1 : 0;
    free_query_result(result);
    if (!stored) {
        log_this(SR_AUTH, "Access token insert rejected for account %d", LOG_LEVEL_ERROR, 1, account_id);
    }
    return stored;
}

int access_token_revoke(const char *database, int account_id, int token_id) {
    json_t *integers;
    json_t *params;
    QueryResult *result;
    int revoked;

    if (!database || account_id <= 0 || token_id <= 0) return 0;
    integers = json_object();
    if (!integers) return -1;
    json_object_set_new(integers, "TOKENID", json_integer(token_id));
    json_object_set_new(integers, "ACCOUNTID", json_integer(account_id));
    params = access_token_params(NULL, integers);
    if (!params) return -1;

    result = execute_auth_query(ACCESS_TOKEN_Q_REVOKE, database, params);
    json_decref(params);
    if (!result) return -1;
    if (!result->success) {
        free_query_result(result);
        return -1;
    }
    revoked = result->affected_rows > 0 ? 1 : 0;
    free_query_result(result);
    return revoked;
}

int access_token_refresh_roles(jwt_claims_t *claims) {
    json_t *integers;
    json_t *params;
    json_t *rows;
    json_t *row;
    QueryResult *result;
    char *ceiling;
    char *held;
    char *live;

    if (!claims) return 0;
    if (claims->pat_id <= 0) return 1;
    if (!claims->database || claims->database[0] == '\0' || claims->user_id <= 0) return 0;

    integers = json_object();
    if (!integers) return -1;
    json_object_set_new(integers, "TOKENID", json_integer(claims->pat_id));
    json_object_set_new(integers, "ACCOUNTID", json_integer(claims->user_id));
    params = access_token_params(NULL, integers);
    if (!params) return -1;

    result = execute_auth_query(ACCESS_TOKEN_Q_SESSION, claims->database, params);
    json_decref(params);
    if (!result) return -1;
    rows = access_token_rows(result);
    free_query_result(result);
    if (!rows) return -1;
    if (json_array_size(rows) == 0) {
        json_decref(rows);
        return 0;
    }

    row = json_array_get(rows, 0);
    ceiling = access_token_field_text(row, "roles");
    json_decref(rows);
    if (!ceiling) return 0;

    held = auth_roles_from_database(claims->user_id, claims->database);
    if (!held) {
        free(ceiling);
        return -1;
    }
    live = access_token_intersect_roles(ceiling, held);
    free(ceiling);
    free(held);
    if (!live) return -1;
    if (live[0] == '\0') {
        free(live);
        return 0;
    }

    free(claims->roles);
    claims->roles = live;
    return 1;
}
