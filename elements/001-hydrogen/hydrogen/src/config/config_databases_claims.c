/*
 * Per-connection session-claim configuration.
 *
 * ClaimParams, RequiredAuthParams, SessionClaimsQueryRef, BlobCell, and
 * BlobCellQuotaQueryRef. Absent keys leave the feature off. A bad value
 * fails config load.
 */

// Global includes
#include <src/hydrogen.h>

// Local includes
#include "config_databases.h"

bool database_claim_token_ok(const char* token) {
    size_t n = 0;

    if (!token || token[0] == '\0') {
        return false;
    }

    {
        unsigned char c = (unsigned char)token[0];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_')) {
            return false;
        }
    }

    for (const char* p = token; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
        n++;
        if (n > 64) {
            return false;
        }
    }
    return true;
}

bool database_claim_path_ok(const char* path, bool* uses_session) {
    if (uses_session) {
        *uses_session = false;
    }
    if (!path) {
        return false;
    }
    if (strcmp(path, "user_id") == 0) {
        return true;
    }
    if (strncmp(path, "session.", 8) != 0) {
        return false;
    }
    if (!database_claim_token_ok(path + 8)) {
        return false;
    }
    if (uses_session) {
        *uses_session = true;
    }
    return true;
}

void cleanup_database_claim_config(DatabaseConnection* conn) {
    int i;

    if (!conn) {
        return;
    }

    for (i = 0; i < conn->claim_param_count && i < MAX_CLAIM_PARAMS; i++) {
        free(conn->claim_params[i].name);
        free(conn->claim_params[i].path);
        conn->claim_params[i].name = NULL;
        conn->claim_params[i].path = NULL;
    }
    conn->claim_param_count = 0;

    for (i = 0; i < conn->required_auth_param_count && i < MAX_CLAIM_PARAMS; i++) {
        free(conn->required_auth_params[i]);
        conn->required_auth_params[i] = NULL;
    }
    conn->required_auth_param_count = 0;
    conn->session_claims_query_ref = 0;
    free(conn->blob_cell);
    conn->blob_cell = NULL;
    conn->blob_cell_quota_query_ref = 0;
}

bool database_claim_config_fail(DatabaseConnection* conn, const char* detail) {
    const char* name = "(unnamed)";

    if (conn && conn->connection_name && conn->connection_name[0] != '\0') {
        name = conn->connection_name;
    }
    log_this(SR_CONFIG_CURRENT, "Database %s: %s", LOG_LEVEL_ERROR, 2, name, detail ? detail : "invalid session-claim config");
    cleanup_database_claim_config(conn);
    return false;
}

void dump_database_claim_config(const DatabaseConnection* conn) {
    int i;

    if (!conn) {
        return;
    }
    if (conn->claim_param_count <= 0) {
        log_this(SR_CONFIG_CURRENT, "――― ClaimParams: off", LOG_LEVEL_STATE, 0);
        return;
    }

    log_this(SR_CONFIG_CURRENT, "――― ClaimParams: %d", LOG_LEVEL_STATE, 1, conn->claim_param_count);
    for (i = 0; i < conn->claim_param_count; i++) {
        log_this(SR_CONFIG_CURRENT, "―――   %s: %s", LOG_LEVEL_STATE, 2,
                 conn->claim_params[i].name ? conn->claim_params[i].name : "",
                 conn->claim_params[i].path ? conn->claim_params[i].path : "");
    }
    if (conn->required_auth_param_count <= 0) {
        log_this(SR_CONFIG_CURRENT, "――― RequiredAuthParams: none", LOG_LEVEL_STATE, 0);
    } else {
        for (i = 0; i < conn->required_auth_param_count; i++) {
            log_this(SR_CONFIG_CURRENT, "――― RequiredAuthParams: %s", LOG_LEVEL_STATE, 1,
                     conn->required_auth_params[i] ? conn->required_auth_params[i] : "");
        }
    }
    if (conn->session_claims_query_ref > 0) {
        log_this(SR_CONFIG_CURRENT, "――― SessionClaimsQueryRef: %d", LOG_LEVEL_STATE, 1,
                 conn->session_claims_query_ref);
    } else {
        log_this(SR_CONFIG_CURRENT, "――― SessionClaimsQueryRef: (not used)", LOG_LEVEL_STATE, 0);
    }
    if (conn->blob_cell) {
        log_this(SR_CONFIG_CURRENT, "――― BlobCell: %s", LOG_LEVEL_STATE, 1, conn->blob_cell);
        if (conn->blob_cell_quota_query_ref > 0) {
            log_this(SR_CONFIG_CURRENT, "――― BlobCellQuotaQueryRef: %d", LOG_LEVEL_STATE, 1,
                     conn->blob_cell_quota_query_ref);
        } else {
            log_this(SR_CONFIG_CURRENT, "――― BlobCellQuotaQueryRef: (not used)", LOG_LEVEL_STATE, 0);
        }
    } else {
        log_this(SR_CONFIG_CURRENT, "――― BlobCell: off", LOG_LEVEL_STATE, 0);
    }
}

bool load_database_claim_config(const json_t* conn_obj, DatabaseConnection* conn) {
    json_t* claims;
    json_t* required;
    json_t* ref_obj;
    json_t* blob_key;
    json_t* quota;
    bool uses_session = false;
    const char* key;
    json_t* value;
    char detail[192];

    if (!conn) {
        return false;
    }
    if (!conn_obj || !json_is_object(conn_obj)) {
        return true;
    }

    claims = json_object_get(conn_obj, "ClaimParams");
    required = json_object_get(conn_obj, "RequiredAuthParams");
    ref_obj = json_object_get(conn_obj, "SessionClaimsQueryRef");
    blob_key = json_object_get(conn_obj, "BlobCell");
    quota = json_object_get(conn_obj, "BlobCellQuotaQueryRef");

    if (!claims && !required && !ref_obj && !blob_key && !quota) {
        return true;
    }
    if (quota && !blob_key) {
        return database_claim_config_fail(conn, "BlobCellQuotaQueryRef requires BlobCell");
    }
    if (blob_key && !claims) {
        return database_claim_config_fail(conn, "BlobCell requires ClaimParams");
    }
    if (required && !claims) {
        return database_claim_config_fail(conn, "RequiredAuthParams requires ClaimParams");
    }
    if (ref_obj && !claims) {
        return database_claim_config_fail(conn, "SessionClaimsQueryRef requires ClaimParams");
    }
    if (!json_is_object(claims)) {
        return database_claim_config_fail(conn, "ClaimParams must be a JSON object");
    }
    if (json_object_size(claims) == 0) {
        return database_claim_config_fail(conn, "ClaimParams is empty");
    }
    if (json_object_size(claims) > MAX_CLAIM_PARAMS) {
        return database_claim_config_fail(conn, "ClaimParams exceeds 32 entries");
    }

    json_object_foreach(claims, key, value) {
        bool session_path = false;
        const char* path;
        char* name_copy;
        char* path_copy;

        if (!database_claim_token_ok(key)) {
            snprintf(detail, sizeof(detail),
                     "ClaimParams name \"%.64s\" is not an identifier", key ? key : "");
            return database_claim_config_fail(conn, detail);
        }
        if (!json_is_string(value)) {
            snprintf(detail, sizeof(detail),
                     "ClaimParams value for \"%.64s\" must be a string", key);
            return database_claim_config_fail(conn, detail);
        }
        path = json_string_value(value);
        if (!database_claim_path_ok(path, &session_path)) {
            snprintf(detail, sizeof(detail),
                     "ClaimParams path \"%.80s\" must be user_id or session.<identifier>",
                     path ? path : "");
            return database_claim_config_fail(conn, detail);
        }
        name_copy = strdup(key);
        path_copy = strdup(path);
        if (!name_copy || !path_copy) {
            free(name_copy);
            free(path_copy);
            return database_claim_config_fail(conn, "ClaimParams out of memory");
        }
        conn->claim_params[conn->claim_param_count].name = name_copy;
        conn->claim_params[conn->claim_param_count].path = path_copy;
        conn->claim_param_count++;
        if (session_path) {
            uses_session = true;
        }
    }

    if (required) {
        size_t i;
        size_t count;

        if (!json_is_array(required)) {
            return database_claim_config_fail(conn, "RequiredAuthParams must be a JSON array");
        }
        count = json_array_size(required);
        if (count > MAX_CLAIM_PARAMS) {
            return database_claim_config_fail(conn, "RequiredAuthParams exceeds 32 entries");
        }
        for (i = 0; i < count; i++) {
            json_t* item = json_array_get(required, i);
            const char* rname;
            bool found = false;
            int k;
            size_t j;

            if (!json_is_string(item)) {
                return database_claim_config_fail(conn, "RequiredAuthParams entries must be strings");
            }
            rname = json_string_value(item);
            if (!database_claim_token_ok(rname)) {
                snprintf(detail, sizeof(detail),
                         "RequiredAuthParams name \"%.64s\" is not an identifier",
                         rname ? rname : "");
                return database_claim_config_fail(conn, detail);
            }
            for (j = 0; j < i; j++) {
                if (conn->required_auth_params[j] && strcmp(conn->required_auth_params[j], rname) == 0) {
                    snprintf(detail, sizeof(detail),
                             "RequiredAuthParams name \"%.64s\" is duplicated", rname);
                    return database_claim_config_fail(conn, detail);
                }
            }
            for (k = 0; k < conn->claim_param_count; k++) {
                if (conn->claim_params[k].name && strcmp(conn->claim_params[k].name, rname) == 0) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                snprintf(detail, sizeof(detail),
                         "RequiredAuthParams name \"%.64s\" is not in ClaimParams", rname);
                return database_claim_config_fail(conn, detail);
            }
            conn->required_auth_params[conn->required_auth_param_count] = strdup(rname);
            if (!conn->required_auth_params[conn->required_auth_param_count]) {
                return database_claim_config_fail(conn, "RequiredAuthParams out of memory");
            }
            conn->required_auth_param_count++;
        }
    }

    if (ref_obj) {
        json_int_t raw;

        if (!json_is_integer(ref_obj)) {
            return database_claim_config_fail(conn, "SessionClaimsQueryRef must be a JSON integer");
        }
        raw = json_integer_value(ref_obj);
        if (raw < 1 || raw > 999999) {
            return database_claim_config_fail(conn, "SessionClaimsQueryRef must be a positive integer");
        }
        conn->session_claims_query_ref = (int)raw;
    } else if (uses_session) {
        conn->session_claims_query_ref = SESSION_CLAIMS_QUERY_REF_DEFAULT;
    }

    if (blob_key) {
        const char* name;

        if (!json_is_string(blob_key)) {
            return database_claim_config_fail(conn, "BlobCell must be a string");
        }
        name = json_string_value(blob_key);
        if (!database_claim_token_ok(name)) {
            return database_claim_config_fail(conn, "BlobCell must be an identifier");
        }
        conn->blob_cell = strdup(name);
        if (!conn->blob_cell) {
            return database_claim_config_fail(conn, "BlobCell out of memory");
        }
    }
    if (quota) {
        json_int_t raw;

        if (!json_is_integer(quota)) {
            return database_claim_config_fail(conn, "BlobCellQuotaQueryRef must be a JSON integer");
        }
        raw = json_integer_value(quota);
        if (raw < 1 || raw > 999999) {
            return database_claim_config_fail(conn, "BlobCellQuotaQueryRef must be a positive integer");
        }
        conn->blob_cell_quota_query_ref = (int)raw;
    }
    return true;
}
