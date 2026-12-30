/*
 * Database backend for the OIDC RP state and handoff stores.
 * Rows hold a SHA-256 hash and an HOD1 envelope. Consume is one query.
 * Logs name the query ref and success or failure only.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/sha.h>

#include <src/api/auth/auth_service_database.h>
#include <src/utils/utils_crypto.h>

#include "oidc_rp_crypto.h"
#include "oidc_rp_service.h"
#include "oidc_rp_store_db.h"

static _Thread_local OidcRpStoreStatus g_oidc_rp_store_status[2] = {
    OIDC_RP_STORE_OK,
    OIDC_RP_STORE_OK
};

static time_t g_oidc_rp_sweep_at[2] = {0, 0};

void oidc_rp_store_note(OidcRpStoreKind kind, OidcRpStoreStatus status) {
    if ((int)kind < 0 || (int)kind > (int)OIDC_RP_STORE_KIND_HANDOFF) {
        return;
    }
    g_oidc_rp_store_status[kind] = status;
}

OidcRpStoreStatus oidc_rp_store_status(OidcRpStoreKind kind) {
    if ((int)kind < 0 || (int)kind > (int)OIDC_RP_STORE_KIND_HANDOFF) {
        return OIDC_RP_STORE_UNAVAILABLE;
    }
    return g_oidc_rp_store_status[kind];
}

bool oidc_rp_store_is_database(void) {
    const char *backend;

    if (!app_config) {
        return false;
    }
    backend = app_config->oidc_rp.store_backend;
    return backend && strcmp(backend, "database") == 0;
}

bool oidc_rp_store_sha256_hex(const char *text, char out[65]) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    static const char hex[] = "0123456789abcdef";
    size_t i;

    if (!text || !out) {
        return false;
    }
    if (SHA256((const unsigned char *)text, strlen(text), hash) == NULL) {
        return false;
    }
    for (i = 0; i < SHA256_DIGEST_LENGTH; i++) {
        out[i * 2u] = hex[hash[i] >> 4];
        out[(i * 2u) + 1u] = hex[hash[i] & 0x0fu];
    }
    out[64] = '\0';
    explicit_bzero(hash, sizeof(hash));
    return true;
}

json_t *oidc_rp_store_query_params(const char *hash_name,
                                   const char *hash,
                                   const char *provider,
                                   const char *payload,
                                   int ttl_seconds,
                                   bool with_ttl) {
    json_t *params = json_object();
    json_t *strings = json_object();

    if (!params || !strings || !hash_name) {
        json_decref(params);
        json_decref(strings);
        return NULL;
    }
    json_object_set_new(strings, hash_name, json_string(hash ? hash : ""));
    json_object_set_new(strings, "PROVIDER", json_string(provider ? provider : ""));
    if (payload) {
        json_object_set_new(strings, "PAYLOAD_ENC", json_string(payload));
    }
    json_object_set_new(params, "STRING", strings);
    if (with_ttl) {
        json_t *ints = json_object();
        if (!ints) {
            json_decref(params);
            return NULL;
        }
        json_object_set_new(ints, "TTL_SECONDS", json_integer(ttl_seconds));
        json_object_set_new(params, "INTEGER", ints);
    }
    return params;
}

json_t *oidc_rp_json_get_ci(json_t *obj, const char *key) {
    const char *found;
    json_t *value;

    if (!obj || !key || !json_is_object(obj)) {
        return NULL;
    }
    value = json_object_get(obj, key);
    if (value) {
        return value;
    }
    json_object_foreach(obj, found, value) {
        if (found && strcasecmp(found, key) == 0) {
            return value;
        }
    }
    return NULL;
}

const char *oidc_rp_store_purpose(OidcRpStoreKind kind) {
    if (kind == OIDC_RP_STORE_KIND_HANDOFF) {
        return "handoff";
    }
    return "state";
}

const char *oidc_rp_store_hash_name(OidcRpStoreKind kind) {
    if (kind == OIDC_RP_STORE_KIND_HANDOFF) {
        return "HANDOFF_HASH";
    }
    return "STATE_HASH";
}

int oidc_rp_store_insert_ref(OidcRpStoreKind kind) {
    if (kind == OIDC_RP_STORE_KIND_HANDOFF) {
        return OIDC_RP_QREF_HANDOFF_INSERT;
    }
    return OIDC_RP_QREF_STATE_INSERT;
}

int oidc_rp_store_consume_ref(OidcRpStoreKind kind) {
    if (kind == OIDC_RP_STORE_KIND_HANDOFF) {
        return OIDC_RP_QREF_HANDOFF_CONSUME;
    }
    return OIDC_RP_QREF_STATE_CONSUME;
}

int oidc_rp_store_sweep_ref(OidcRpStoreKind kind) {
    if (kind == OIDC_RP_STORE_KIND_HANDOFF) {
        return OIDC_RP_QREF_HANDOFF_SWEEP;
    }
    return OIDC_RP_QREF_STATE_SWEEP;
}

bool oidc_rp_store_db_ready(void) {
    const OIDCRelyingPartyConfig *rp;

    if (!app_config || !oidc_rp_store_is_database()) {
        return false;
    }
    rp = &app_config->oidc_rp;
    return rp->database && rp->database[0] != '\0' && rp->store_encryption_key_set;
}

QueryResult *oidc_rp_store_db_exec(int query_ref, json_t *params) {
    QueryResult *result;
    const char *database;

    if (!app_config || !app_config->oidc_rp.database) {
        return NULL;
    }
    database = app_config->oidc_rp.database;
    result = execute_auth_query(query_ref, database, params);
    log_this(SR_AUTH, "OIDC RP store query %d %s", LOG_LEVEL_DEBUG, 2,
             query_ref, (result && result->success) ? "ok" : "fail");
    return result;
}

void oidc_rp_store_db_sweep(OidcRpStoreKind kind) {
    time_t now;
    json_t *params;
    QueryResult *result;
    int index;

    if (!oidc_rp_store_db_ready()) {
        return;
    }
    index = (kind == OIDC_RP_STORE_KIND_HANDOFF) ? 1 : 0;
    now = time(NULL);
    if (g_oidc_rp_sweep_at[index] != 0 && (now - g_oidc_rp_sweep_at[index]) < 60) {
        return;
    }
    g_oidc_rp_sweep_at[index] = now;
    params = json_object();
    if (!params) {
        return;
    }
    result = oidc_rp_store_db_exec(oidc_rp_store_sweep_ref(kind), params);
    json_decref(params);
    free_query_result(result);
}

bool oidc_rp_store_db_insert(OidcRpStoreKind kind,
                             const char *hash_hex,
                             const char *provider,
                             const char *payload_b64,
                             int ttl_seconds) {
    json_t *params;
    QueryResult *result;
    bool ok;

    params = oidc_rp_store_query_params(oidc_rp_store_hash_name(kind), hash_hex, provider,
                                        payload_b64, ttl_seconds, true);
    if (!params) {
        return false;
    }
    result = oidc_rp_store_db_exec(oidc_rp_store_insert_ref(kind), params);
    json_decref(params);
    ok = result && result->success;
    free_query_result(result);
    return ok;
}

char *oidc_rp_store_seal_b64(OidcRpStoreKind kind,
                             const char *provider,
                             const char *hash_hex,
                             json_t *payload) {
    char *text;
    unsigned char *sealed = NULL;
    size_t sealed_len = 0;
    char *b64;
    size_t text_len;

    if (!payload || !oidc_rp_store_db_ready() || !provider || !hash_hex) {
        return NULL;
    }
    text = json_dumps(payload, JSON_COMPACT);
    if (!text) {
        return NULL;
    }
    text_len = strlen(text);
    if (!oidc_rp_crypto_seal(app_config->oidc_rp.store_encryption_key,
                             oidc_rp_store_purpose(kind), provider, hash_hex,
                             (const unsigned char *)text, text_len,
                             &sealed, &sealed_len)) {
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

char *oidc_rp_store_open_b64(OidcRpStoreKind kind,
                             const char *provider,
                             const char *hash_hex,
                             const char *payload_b64) {
    unsigned char *raw;
    size_t raw_len = 0;
    unsigned char *plain = NULL;
    size_t plain_len = 0;
    char *copy;

    if (!payload_b64 || !oidc_rp_store_db_ready() || !provider || !hash_hex) {
        return NULL;
    }
    raw = utils_base64_decode(payload_b64, &raw_len);
    if (!raw) {
        return NULL;
    }
    if (!oidc_rp_crypto_open(app_config->oidc_rp.store_encryption_key,
                             oidc_rp_store_purpose(kind), provider, hash_hex,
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

char *oidc_rp_store_payload_text(const QueryResult *result) {
    json_t *rows;
    json_t *row;
    json_t *value;
    const char *text;
    char *copy;

    if (!result || !result->success || !result->data_json || result->data_json[0] == '\0') {
        return NULL;
    }
    rows = json_loads(result->data_json, 0, NULL);
    if (!rows || !json_is_array(rows) || json_array_size(rows) == 0) {
        json_decref(rows);
        return NULL;
    }
    row = json_array_get(rows, 0);
    value = oidc_rp_json_get_ci(row, "payload_enc");
    if (!value || json_is_null(value) || !json_is_string(value)) {
        json_decref(rows);
        return NULL;
    }
    text = json_string_value(value);
    if (!text || text[0] == '\0') {
        json_decref(rows);
        return NULL;
    }
    copy = strdup(text);
    json_decref(rows);
    return copy;
}

json_t *oidc_rp_store_db_consume_json(OidcRpStoreKind kind, const char *primary) {
    char hash[65];
    size_t i;
    size_t attempts = 0;
    const OIDCRelyingPartyConfig *rp;

    if (!oidc_rp_store_db_ready() || !primary || primary[0] == '\0') {
        oidc_rp_store_note(kind, OIDC_RP_STORE_UNAVAILABLE);
        return NULL;
    }
    if (!oidc_rp_store_sha256_hex(primary, hash)) {
        oidc_rp_store_note(kind, OIDC_RP_STORE_UNAVAILABLE);
        return NULL;
    }
    rp = &app_config->oidc_rp;
    if (rp->provider_count == 0) {
        oidc_rp_store_note(kind, OIDC_RP_STORE_UNAVAILABLE);
        explicit_bzero(hash, sizeof(hash));
        return NULL;
    }

    for (i = 0; i < rp->provider_count && i < OIDC_RP_MAX_PROVIDERS; i++) {
        const char *name = rp->providers[i].name;
        json_t *params;
        QueryResult *result;
        char *payload;
        char *plain;
        json_t *obj;

        if (!name || name[0] == '\0') {
            continue;
        }
        attempts++;
        params = oidc_rp_store_query_params(oidc_rp_store_hash_name(kind), hash, name,
                                            NULL, 0, false);
        if (!params) {
            oidc_rp_store_note(kind, OIDC_RP_STORE_UNAVAILABLE);
            explicit_bzero(hash, sizeof(hash));
            return NULL;
        }
        result = oidc_rp_store_db_exec(oidc_rp_store_consume_ref(kind), params);
        json_decref(params);
        if (!result || !result->success) {
            free_query_result(result);
            oidc_rp_store_note(kind, OIDC_RP_STORE_UNAVAILABLE);
            explicit_bzero(hash, sizeof(hash));
            return NULL;
        }
        payload = oidc_rp_store_payload_text(result);
        free_query_result(result);
        if (!payload) {
            continue;
        }
        plain = oidc_rp_store_open_b64(kind, name, hash, payload);
        explicit_bzero(payload, strlen(payload));
        free(payload);
        if (!plain) {
            oidc_rp_store_note(kind, OIDC_RP_STORE_UNAVAILABLE);
            explicit_bzero(hash, sizeof(hash));
            return NULL;
        }
        obj = json_loads(plain, 0, NULL);
        explicit_bzero(plain, strlen(plain));
        free(plain);
        if (!obj || !json_is_object(obj)) {
            json_decref(obj);
            oidc_rp_store_note(kind, OIDC_RP_STORE_UNAVAILABLE);
            explicit_bzero(hash, sizeof(hash));
            return NULL;
        }
        oidc_rp_store_note(kind, OIDC_RP_STORE_OK);
        explicit_bzero(hash, sizeof(hash));
        return obj;
    }

    explicit_bzero(hash, sizeof(hash));
    oidc_rp_store_note(kind, attempts == 0 ? OIDC_RP_STORE_UNAVAILABLE : OIDC_RP_STORE_MISS);
    return NULL;
}

OidcRpStateRecord *oidc_rp_store_state_from_json(const char *state, json_t *obj) {
    const char *nonce;
    const char *verifier;
    const char *database;
    const char *return_to;
    const char *ip;
    const char *provider;
    OidcRpStateRecord *rec;

    if (!state || !json_is_object(obj)) {
        return NULL;
    }
    nonce = json_string_value(json_object_get(obj, "nonce"));
    verifier = json_string_value(json_object_get(obj, "pkce_verifier"));
    if (!nonce || nonce[0] == '\0' || !verifier || verifier[0] == '\0') {
        return NULL;
    }
    database = json_string_value(json_object_get(obj, "database"));
    return_to = json_string_value(json_object_get(obj, "return_to"));
    ip = json_string_value(json_object_get(obj, "ip"));
    provider = json_string_value(json_object_get(obj, "provider"));
    rec = calloc(1, sizeof(*rec));
    if (!rec) {
        return NULL;
    }
    rec->state = strdup(state);
    rec->nonce = strdup(nonce);
    rec->code_verifier = strdup(verifier);
    rec->database = opt_strdup(database);
    rec->return_to = opt_strdup(return_to);
    rec->client_ip = opt_strdup(ip);
    rec->provider_name = opt_strdup(provider);
    rec->created_at = (time_t)json_integer_value(json_object_get(obj, "created_unix"));
    if (rec->created_at <= 0) {
        rec->created_at = time(NULL);
    }
    rec->ttl_seconds = (int)json_integer_value(json_object_get(obj, "ttl_seconds"));
    if (rec->ttl_seconds <= 0) {
        rec->ttl_seconds = OIDC_RP_STATE_TTL_DEFAULT;
    }
    if (!rec->state || !rec->nonce || !rec->code_verifier ||
        (database && database[0] != '\0' && !rec->database) ||
        (return_to && return_to[0] != '\0' && !rec->return_to) ||
        (ip && ip[0] != '\0' && !rec->client_ip) ||
        (provider && provider[0] != '\0' && !rec->provider_name)) {
        oidc_rp_state_record_free(rec);
        return NULL;
    }
    return rec;
}

OidcRpHandoffRecord *oidc_rp_store_handoff_from_json(const char *handoff, json_t *obj) {
    const char *jwt;
    const char *username;
    const char *roles;
    const char *ip;
    OidcRpHandoffRecord *rec;

    if (!handoff || !json_is_object(obj)) {
        return NULL;
    }
    jwt = json_string_value(json_object_get(obj, "jwt"));
    if (!jwt || jwt[0] == '\0') {
        return NULL;
    }
    username = json_string_value(json_object_get(obj, "username"));
    roles = json_string_value(json_object_get(obj, "roles"));
    ip = json_string_value(json_object_get(obj, "ip"));
    rec = calloc(1, sizeof(*rec));
    if (!rec) {
        return NULL;
    }
    rec->handoff = strdup(handoff);
    rec->jwt = strdup(jwt);
    rec->username = handoff_opt_strdup(username);
    rec->roles = handoff_opt_strdup(roles);
    rec->client_ip = handoff_opt_strdup(ip);
    rec->account_id = (int)json_integer_value(json_object_get(obj, "user_id"));
    rec->expires_at = (time_t)json_integer_value(json_object_get(obj, "expires_at"));
    rec->created_at = (time_t)json_integer_value(json_object_get(obj, "created_unix"));
    if (rec->created_at <= 0) {
        rec->created_at = time(NULL);
    }
    rec->ttl_seconds = (int)json_integer_value(json_object_get(obj, "ttl_seconds"));
    if (rec->ttl_seconds <= 0) {
        rec->ttl_seconds = OIDC_RP_HANDOFF_TTL_DEFAULT;
    }
    if (!rec->handoff || !rec->jwt ||
        (username && username[0] != '\0' && !rec->username) ||
        (roles && roles[0] != '\0' && !rec->roles) ||
        (ip && ip[0] != '\0' && !rec->client_ip)) {
        oidc_rp_handoff_record_free(rec);
        return NULL;
    }
    return rec;
}

bool oidc_rp_store_db_put_state(const char *state,
                                const char *nonce,
                                const char *code_verifier,
                                const char *database,
                                const char *return_to,
                                const char *client_ip,
                                const char *provider_name,
                                int ttl_seconds) {
    json_t *obj;
    char hash[65];
    char *b64;
    int ttl;
    bool ok;

    if (!oidc_rp_store_db_ready() || !state || !nonce || !code_verifier) {
        return false;
    }
    if (!provider_name || provider_name[0] == '\0' || strlen(provider_name) > 100) {
        return false;
    }
    if (!oidc_rp_store_sha256_hex(state, hash)) {
        return false;
    }
    ttl = ttl_seconds > 0 ? ttl_seconds : OIDC_RP_STATE_TTL_DEFAULT;
    obj = json_object();
    if (!obj) {
        explicit_bzero(hash, sizeof(hash));
        return false;
    }
    json_object_set_new(obj, "nonce", json_string(nonce));
    json_object_set_new(obj, "pkce_verifier", json_string(code_verifier));
    if (database) {
        json_object_set_new(obj, "database", json_string(database));
    }
    if (return_to) {
        json_object_set_new(obj, "return_to", json_string(return_to));
    }
    if (client_ip) {
        json_object_set_new(obj, "ip", json_string(client_ip));
    }
    json_object_set_new(obj, "provider", json_string(provider_name));
    json_object_set_new(obj, "created_unix", json_integer((json_int_t)time(NULL)));
    json_object_set_new(obj, "ttl_seconds", json_integer(ttl));
    oidc_rp_store_db_sweep(OIDC_RP_STORE_KIND_STATE);
    b64 = oidc_rp_store_seal_b64(OIDC_RP_STORE_KIND_STATE, provider_name, hash, obj);
    json_decref(obj);
    if (!b64) {
        explicit_bzero(hash, sizeof(hash));
        return false;
    }
    ok = oidc_rp_store_db_insert(OIDC_RP_STORE_KIND_STATE, hash, provider_name, b64, ttl);
    explicit_bzero(b64, strlen(b64));
    free(b64);
    explicit_bzero(hash, sizeof(hash));
    return ok;
}

OidcRpStateRecord *oidc_rp_store_db_take_state(const char *state) {
    json_t *obj;
    OidcRpStateRecord *rec;

    obj = oidc_rp_store_db_consume_json(OIDC_RP_STORE_KIND_STATE, state);
    if (!obj) {
        return NULL;
    }
    rec = oidc_rp_store_state_from_json(state, obj);
    json_decref(obj);
    if (!rec) {
        oidc_rp_store_note(OIDC_RP_STORE_KIND_STATE, OIDC_RP_STORE_UNAVAILABLE);
        return NULL;
    }
    oidc_rp_store_note(OIDC_RP_STORE_KIND_STATE, OIDC_RP_STORE_OK);
    return rec;
}

bool oidc_rp_store_db_put_handoff(const char *handoff,
                                  const char *jwt,
                                  int account_id,
                                  const char *username,
                                  const char *roles,
                                  const char *client_ip,
                                  time_t expires_at,
                                  int ttl_seconds) {
    const OIDCRPProviderConfig *provider;
    json_t *obj;
    char hash[65];
    char *b64;
    int ttl;
    bool ok;

    if (!oidc_rp_store_db_ready() || !handoff || !jwt) {
        return false;
    }
    provider = oidc_rp_get_active_provider();
    if (!provider || !provider->name || provider->name[0] == '\0' ||
        strlen(provider->name) > 100) {
        return false;
    }
    if (!oidc_rp_store_sha256_hex(handoff, hash)) {
        return false;
    }
    ttl = ttl_seconds > 0 ? ttl_seconds : OIDC_RP_HANDOFF_TTL_DEFAULT;
    obj = json_object();
    if (!obj) {
        explicit_bzero(hash, sizeof(hash));
        return false;
    }
    json_object_set_new(obj, "jwt", json_string(jwt));
    json_object_set_new(obj, "user_id", json_integer(account_id));
    if (username) {
        json_object_set_new(obj, "username", json_string(username));
    }
    if (roles) {
        json_object_set_new(obj, "roles", json_string(roles));
    }
    if (client_ip) {
        json_object_set_new(obj, "ip", json_string(client_ip));
    }
    json_object_set_new(obj, "expires_at", json_integer((json_int_t)expires_at));
    json_object_set_new(obj, "created_unix", json_integer((json_int_t)time(NULL)));
    json_object_set_new(obj, "ttl_seconds", json_integer(ttl));
    oidc_rp_store_db_sweep(OIDC_RP_STORE_KIND_HANDOFF);
    b64 = oidc_rp_store_seal_b64(OIDC_RP_STORE_KIND_HANDOFF, provider->name, hash, obj);
    json_decref(obj);
    if (!b64) {
        explicit_bzero(hash, sizeof(hash));
        return false;
    }
    ok = oidc_rp_store_db_insert(OIDC_RP_STORE_KIND_HANDOFF, hash, provider->name, b64, ttl);
    explicit_bzero(b64, strlen(b64));
    free(b64);
    explicit_bzero(hash, sizeof(hash));
    return ok;
}

OidcRpHandoffRecord *oidc_rp_store_db_take_handoff(const char *handoff) {
    json_t *obj;
    OidcRpHandoffRecord *rec;

    obj = oidc_rp_store_db_consume_json(OIDC_RP_STORE_KIND_HANDOFF, handoff);
    if (!obj) {
        return NULL;
    }
    rec = oidc_rp_store_handoff_from_json(handoff, obj);
    json_decref(obj);
    if (!rec) {
        oidc_rp_store_note(OIDC_RP_STORE_KIND_HANDOFF, OIDC_RP_STORE_UNAVAILABLE);
        return NULL;
    }
    oidc_rp_store_note(OIDC_RP_STORE_KIND_HANDOFF, OIDC_RP_STORE_OK);
    return rec;
}
