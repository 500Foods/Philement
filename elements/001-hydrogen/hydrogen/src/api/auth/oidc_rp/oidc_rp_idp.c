/*
 * IdP token rows. QueryRefs #198-#206. #205 is read by back-channel
 * logout. #207 and #208 record and sweep logout jti hashes.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/rand.h>

#include <src/api/auth/auth_service_database.h>
#include <src/utils/utils_crypto.h>

#include "oidc_rp_crypto.h"
#include "oidc_rp_idp.h"
#include "oidc_rp_store_db.h"

QueryResult *(*oidc_rp_idp_query_hook)(int query_ref, json_t *params) = NULL;
int (*oidc_rp_idp_refresh_hook)(const OIDCRPProviderConfig *provider,
                                const char *refresh_token,
                                OidcRpRefreshResult *out) = NULL;
void (*oidc_rp_idp_sleep_hook)(int ms) = NULL;
time_t (*oidc_rp_idp_now_hook)(void) = NULL;
char oidc_rp_idp_owner_override[80];
int oidc_rp_idp_test_account_purge = 0;

static time_t g_oidc_rp_idp_sweep_at = 0;

bool oidc_rp_idp_any_store(void) {
    size_t i;
    if (!app_config) return false;
    for (i = 0; i < app_config->oidc_rp.provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        if (app_config->oidc_rp.providers[i].idp_tokens_store) return true;
    }
    return false;
}

bool oidc_rp_idp_any_logout(void) {
    size_t i;
    if (!app_config) return false;
    for (i = 0; i < app_config->oidc_rp.provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        if (app_config->oidc_rp.providers[i].backchannel_logout_enabled) return true;
    }
    return false;
}

bool oidc_rp_idp_db_ready(void) {
    const char *database;
    if (!app_config || !oidc_rp_idp_any_store()) return false;
    database = app_config->oidc_rp.database;
    return database && database[0] != '\0';
}

const OIDCRPProviderConfig *oidc_rp_idp_provider(const char *name) {
    size_t i;
    if (!app_config || !name || !name[0]) return NULL;
    for (i = 0; i < app_config->oidc_rp.provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        const char *have = app_config->oidc_rp.providers[i].name;
        if (have && strcmp(have, name) == 0) return &app_config->oidc_rp.providers[i];
    }
    return NULL;
}

time_t oidc_rp_idp_now(void) {
    if (oidc_rp_idp_now_hook) return oidc_rp_idp_now_hook();
    return time(NULL);
}

void oidc_rp_idp_sleep_ms(int ms) {
    struct timespec ts;
    if (oidc_rp_idp_sleep_hook) {
        oidc_rp_idp_sleep_hook(ms);
        return;
    }
    if (ms <= 0) return;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

bool oidc_rp_idp_make_owner(char *out, size_t cap) {
    unsigned char raw[16];
    static const char hex[] = "0123456789abcdef";
    size_t i;
    if (!out || cap < 33) return false;
    if (oidc_rp_idp_owner_override[0] != '\0') {
        snprintf(out, cap, "%s", oidc_rp_idp_owner_override);
        return out[0] != '\0';
    }
    if (RAND_bytes(raw, (int)sizeof(raw)) != 1) return false;
    for (i = 0; i < sizeof(raw); i++) {
        out[i * 2u] = hex[raw[i] >> 4];
        out[(i * 2u) + 1u] = hex[raw[i] & 0x0fu];
    }
    out[32] = '\0';
    explicit_bzero(raw, sizeof(raw));
    return true;
}

QueryResult *oidc_rp_idp_exec(int query_ref, json_t *params) {
    QueryResult *result;
    if (oidc_rp_idp_query_hook) return oidc_rp_idp_query_hook(query_ref, params);
    if (!app_config || !app_config->oidc_rp.database) return NULL;
    result = execute_auth_query(query_ref, app_config->oidc_rp.database, params);
    log_this(SR_AUTH, "OIDC IdP query %d %s", LOG_LEVEL_DEBUG, 2,
             query_ref, (result && result->success) ? "ok" : "fail");
    return result;
}

json_t *oidc_rp_idp_params_new(void) {
    json_t *params = json_object();
    json_t *strings = json_object();
    json_t *ints = json_object();
    if (!params || !strings || !ints) {
        json_decref(params);
        json_decref(strings);
        json_decref(ints);
        return NULL;
    }
    json_object_set_new(params, "STRING", strings);
    json_object_set_new(params, "INTEGER", ints);
    return params;
}

void oidc_rp_idp_param_string(json_t *params, const char *key, const char *value) {
    json_t *strings;
    if (!params || !key) return;
    strings = json_object_get(params, "STRING");
    if (!strings) return;
    json_object_set_new(strings, key, json_string(value ? value : ""));
}

void oidc_rp_idp_param_int(json_t *params, const char *key, long long value) {
    json_t *ints;
    if (!params || !key) return;
    ints = json_object_get(params, "INTEGER");
    if (!ints) return;
    json_object_set_new(ints, key, json_integer((json_int_t)value));
}

bool oidc_rp_idp_json_long(json_t *value, long *out) {
    char *end = NULL;
    if (!out) return false;
    if (!value || json_is_null(value)) {
        *out = 0;
        return true;
    }
    if (json_is_integer(value)) {
        *out = (long)json_integer_value(value);
        return true;
    }
    if (json_is_real(value)) {
        *out = (long)json_real_value(value);
        return true;
    }
    if (json_is_string(value) && json_string_value(value)) {
        *out = strtol(json_string_value(value), &end, 10);
        return end && *end == '\0';
    }
    return false;
}

char *oidc_rp_idp_dup_field(json_t *row, const char *key) {
    json_t *value = oidc_rp_json_get_ci(row, key);
    const char *text;
    if (!value || json_is_null(value) || !json_is_string(value)) return NULL;
    text = json_string_value(value);
    if (!text) return NULL;
    return strdup(text);
}

void oidc_rp_idp_row_free(OidcRpIdpRow *row) {
    if (!row) return;
    free(row->provider);
    free(row->idp_sub);
    free(row->idp_sid);
    if (row->payload_enc) {
        explicit_bzero(row->payload_enc, strlen(row->payload_enc));
        free(row->payload_enc);
    }
    free(row->refresh_owner);
    memset(row, 0, sizeof(*row));
}

int oidc_rp_idp_read(const char *jwt_hash, OidcRpIdpRow *row) {
    json_t *params;
    QueryResult *result;
    json_t *rows;
    json_t *item;
    long account_id = 0;
    if (!row) return -1;
    memset(row, 0, sizeof(*row));
    if (!jwt_hash || !jwt_hash[0]) return -1;
    params = oidc_rp_idp_params_new();
    if (!params) return -1;
    oidc_rp_idp_param_string(params, "JWT_HASH", jwt_hash);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_READ, params);
    json_decref(params);
    if (!result || !result->success) {
        free_query_result(result);
        return -1;
    }
    if (!result->data_json || !result->data_json[0]) {
        free_query_result(result);
        return 0;
    }
    rows = json_loads(result->data_json, 0, NULL);
    free_query_result(result);
    if (!rows || !json_is_array(rows) || json_array_size(rows) == 0) {
        json_decref(rows);
        return 0;
    }
    item = json_array_get(rows, 0);
    if (!oidc_rp_idp_json_long(oidc_rp_json_get_ci(item, "account_id"), &account_id) ||
        !oidc_rp_idp_json_long(oidc_rp_json_get_ci(item, "access_exp_unix"), &row->access_exp) ||
        !oidc_rp_idp_json_long(oidc_rp_json_get_ci(item, "refresh_exp_unix"), &row->refresh_exp) ||
        !oidc_rp_idp_json_long(oidc_rp_json_get_ci(item, "token_version"), &row->token_version) ||
        !oidc_rp_idp_json_long(oidc_rp_json_get_ci(item, "refresh_until_unix"), &row->refresh_until) ||
        !oidc_rp_idp_json_long(oidc_rp_json_get_ci(item, "now_unix"), &row->now_unix)) {
        json_decref(rows);
        oidc_rp_idp_row_free(row);
        return -1;
    }
    row->account_id = (int)account_id;
    row->provider = oidc_rp_idp_dup_field(item, "provider");
    row->idp_sub = oidc_rp_idp_dup_field(item, "idp_sub");
    row->idp_sid = oidc_rp_idp_dup_field(item, "idp_sid");
    row->payload_enc = oidc_rp_idp_dup_field(item, "payload_enc");
    row->refresh_owner = oidc_rp_idp_dup_field(item, "refresh_owner");
    row->found = true;
    json_decref(rows);
    return 1;
}

int oidc_rp_idp_affected(const QueryResult *result) {
    if (!result || !result->success) return -1;
    return result->affected_rows;
}

char *oidc_rp_idp_seal_b64(const OIDCRPProviderConfig *provider,
                           const char *jwt_hash,
                           const char *access_token,
                           const char *refresh_token) {
    json_t *obj;
    char *text;
    size_t text_len;
    unsigned char *sealed = NULL;
    size_t sealed_len = 0;
    char *b64;
    if (!provider || !provider->idp_tokens_key_set || !jwt_hash || !access_token) return NULL;
    obj = json_object();
    if (!obj) return NULL;
    json_object_set_new(obj, "access_token", json_string(access_token));
    json_object_set_new(obj, "refresh_token", json_string(refresh_token ? refresh_token : ""));
    text = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    if (!text) return NULL;
    text_len = strlen(text);
    if (!oidc_rp_crypto_seal(provider->idp_tokens_key, "idp_tokens",
                             provider->name ? provider->name : "", jwt_hash,
                             (const unsigned char *)text, text_len, &sealed, &sealed_len)) {
        explicit_bzero(text, text_len);
        free(text);
        return NULL;
    }
    explicit_bzero(text, text_len);
    free(text);
    b64 = utils_base64_encode(sealed, sealed_len);
    explicit_bzero(sealed, sealed_len);
    free(sealed);
    return b64;
}

char *oidc_rp_idp_open_b64(const OIDCRPProviderConfig *provider,
                           const char *jwt_hash,
                           const char *payload_b64) {
    unsigned char *raw;
    size_t raw_len = 0;
    unsigned char *plain = NULL;
    size_t plain_len = 0;
    char *copy;
    if (!provider || !provider->idp_tokens_key_set || !jwt_hash || !payload_b64) return NULL;
    raw = utils_base64_decode(payload_b64, &raw_len);
    if (!raw) return NULL;
    if (!oidc_rp_crypto_open(provider->idp_tokens_key, "idp_tokens",
                             provider->name ? provider->name : "", jwt_hash,
                             raw, raw_len, &plain, &plain_len)) {
        explicit_bzero(raw, raw_len);
        free(raw);
        return NULL;
    }
    explicit_bzero(raw, raw_len);
    free(raw);
    copy = malloc(plain_len + 1u);
    if (!copy) {
        explicit_bzero(plain, plain_len + 1u);
        free(plain);
        return NULL;
    }
    memcpy(copy, plain, plain_len + 1u);
    explicit_bzero(plain, plain_len + 1u);
    free(plain);
    return copy;
}

bool oidc_rp_idp_upsert(const char *jwt_hash, int account_id, const char *provider,
                        const char *idp_sub, const char *idp_sid, const char *payload_b64,
                        long access_exp, long refresh_exp) {
    json_t *params;
    QueryResult *result;
    bool ok;
    params = oidc_rp_idp_params_new();
    if (!params) return false;
    oidc_rp_idp_param_string(params, "JWT_HASH", jwt_hash);
    oidc_rp_idp_param_string(params, "PROVIDER", provider);
    oidc_rp_idp_param_string(params, "IDP_SUB", idp_sub);
    oidc_rp_idp_param_string(params, "IDP_SID", idp_sid ? idp_sid : "");
    oidc_rp_idp_param_string(params, "PAYLOAD_ENC", payload_b64 ? payload_b64 : "");
    oidc_rp_idp_param_int(params, "ACCOUNT_ID", account_id);
    oidc_rp_idp_param_int(params, "ACCESS_EXP_UNIX", access_exp);
    oidc_rp_idp_param_int(params, "REFRESH_EXP_UNIX", refresh_exp);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_UPSERT, params);
    json_decref(params);
    ok = result && result->success;
    free_query_result(result);
    return ok;
}

int oidc_rp_idp_claim(const char *jwt_hash, long expected_version,
                      const char *owner, int lock_seconds) {
    json_t *params;
    QueryResult *result;
    int affected;
    params = oidc_rp_idp_params_new();
    if (!params) return -1;
    oidc_rp_idp_param_string(params, "JWT_HASH", jwt_hash);
    oidc_rp_idp_param_string(params, "OWNER_UUID", owner);
    oidc_rp_idp_param_int(params, "EXPECTED_VERSION", expected_version);
    oidc_rp_idp_param_int(params, "LOCK_SECONDS", lock_seconds);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_CLAIM, params);
    json_decref(params);
    affected = oidc_rp_idp_affected(result);
    free_query_result(result);
    if (affected < 0) return -1;
    return affected == 1 ? 1 : 0;
}

int oidc_rp_idp_commit(const char *jwt_hash, const char *owner, long expected_version,
                       const char *payload_b64, long access_exp, long refresh_exp) {
    json_t *params;
    QueryResult *result;
    int affected;
    params = oidc_rp_idp_params_new();
    if (!params) return -1;
    oidc_rp_idp_param_string(params, "JWT_HASH", jwt_hash);
    oidc_rp_idp_param_string(params, "OWNER_UUID", owner);
    oidc_rp_idp_param_string(params, "PAYLOAD_ENC", payload_b64 ? payload_b64 : "");
    oidc_rp_idp_param_int(params, "EXPECTED_VERSION", expected_version);
    oidc_rp_idp_param_int(params, "ACCESS_EXP_UNIX", access_exp);
    oidc_rp_idp_param_int(params, "REFRESH_EXP_UNIX", refresh_exp);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_COMMIT, params);
    json_decref(params);
    affected = oidc_rp_idp_affected(result);
    free_query_result(result);
    if (affected < 0) return -1;
    return affected > 0 ? 1 : 0;
}

bool oidc_rp_idp_rekey(const char *old_hash, const char *new_hash) {
    json_t *params;
    QueryResult *result;
    OidcRpIdpRow row;
    int rd;
    char *sealed = NULL;
    bool ok;

    /* The ciphertext AAD includes jwt_hash. A hash change has to
     * reseal in the same update or the next open fails closed. */
    if (!oidc_rp_idp_any_store()) return true;
    if (!old_hash || !old_hash[0] || !new_hash || !new_hash[0] || !oidc_rp_idp_db_ready()) {
        return false;
    }
    if (strcmp(old_hash, new_hash) == 0) return true;

    memset(&row, 0, sizeof(row));
    rd = oidc_rp_idp_read(old_hash, &row);
    if (rd < 0) return false;
    if (rd == 1) {
        const OIDCRPProviderConfig *provider;
        char *plain;
        json_t *root;
        json_t *access;
        json_t *refresh;
        const char *access_text;
        const char *refresh_text;

        provider = oidc_rp_idp_provider(row.provider);
        if (!provider || !provider->idp_tokens_key_set || !row.payload_enc) {
            oidc_rp_idp_row_free(&row);
            return false;
        }
        plain = oidc_rp_idp_open_b64(provider, old_hash, row.payload_enc);
        if (!plain) {
            oidc_rp_idp_row_free(&row);
            return false;
        }
        root = json_loads(plain, 0, NULL);
        explicit_bzero(plain, strlen(plain));
        free(plain);
        access = (root && json_is_object(root)) ? json_object_get(root, "access_token") : NULL;
        refresh = (root && json_is_object(root)) ? json_object_get(root, "refresh_token") : NULL;
        access_text = json_is_string(access) ? json_string_value(access) : NULL;
        refresh_text = json_is_string(refresh) ? json_string_value(refresh) : "";
        if (!access_text || !access_text[0]) {
            json_decref(root);
            oidc_rp_idp_row_free(&row);
            return false;
        }
        sealed = oidc_rp_idp_seal_b64(provider, new_hash, access_text, refresh_text);
        json_decref(root);
        if (!sealed) {
            oidc_rp_idp_row_free(&row);
            return false;
        }
    }

    params = oidc_rp_idp_params_new();
    if (!params) {
        if (sealed) {
            explicit_bzero(sealed, strlen(sealed));
            free(sealed);
        }
        oidc_rp_idp_row_free(&row);
        return false;
    }
    oidc_rp_idp_param_string(params, "NEW_JWT_HASH", new_hash);
    oidc_rp_idp_param_string(params, "OLD_JWT_HASH", old_hash);
    oidc_rp_idp_param_string(params, "PAYLOAD_ENC", sealed ? sealed : "");
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_REKEY, params);
    json_decref(params);
    ok = result && result->success;
    free_query_result(result);
    if (sealed) {
        explicit_bzero(sealed, strlen(sealed));
        free(sealed);
    }
    oidc_rp_idp_row_free(&row);
    return ok;
}

bool oidc_rp_idp_delete_jwt(const char *jwt_hash) {
    json_t *params;
    QueryResult *result;
    bool ok;
    if (!jwt_hash) return false;
    params = oidc_rp_idp_params_new();
    if (!params) return false;
    oidc_rp_idp_param_string(params, "JWT_HASH", jwt_hash);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_DELETE_JWT, params);
    json_decref(params);
    ok = result && result->success;
    free_query_result(result);
    return ok;
}

bool oidc_rp_idp_purge_account(int account_id) {
    json_t *params;
    QueryResult *result;
    bool ok;
    params = oidc_rp_idp_params_new();
    if (!params) return false;
    oidc_rp_idp_param_int(params, "ACCOUNT_ID", account_id);
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_DELETE_ACCOUNT, params);
    json_decref(params);
    ok = result && result->success;
    free_query_result(result);
    return ok;
}

void oidc_rp_idp_sweep(void) {
    time_t now;
    json_t *params;
    QueryResult *result;
    const char *database;
    if (!app_config) return;
    database = app_config->oidc_rp.database;
    if (!database || database[0] == '\0') return;
    if (!oidc_rp_idp_any_store() && !oidc_rp_idp_any_logout()) return;
    now = oidc_rp_idp_now();
    if (g_oidc_rp_idp_sweep_at != 0 && (now - g_oidc_rp_idp_sweep_at) < 60) return;
    g_oidc_rp_idp_sweep_at = now;
    params = json_object();
    if (!params) return;
    result = oidc_rp_idp_exec(OIDC_RP_QREF_IDP_SWEEP, params);
    json_decref(params);
    free_query_result(result);
}
