/*
 * Unity Test File: OIDC RP IdP token store
 *
 * In-memory QueryRefs #198-#206. Claim-before-refresh, reseal on
 * rekey, and the feature-off no-op. The query hook replaces
 * execute_auth_query for this file.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/auth_service_database.h>
#include <src/api/auth/oidc_rp/oidc_rp_discovery.h>
#include <src/api/auth/oidc_rp/oidc_rp_http.h>
#include <src/api/auth/oidc_rp/oidc_rp_idp.h>
#include <src/config/config_oidc_rp.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const char HASH_A[] =
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static const char HASH_B[] =
    "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
static const char DISCOVERY_JSON[] =
    "{\"issuer\":\"https://idp.example\","
    "\"authorization_endpoint\":\"https://idp.example/auth\","
    "\"token_endpoint\":\"https://idp.example/token\","
    "\"jwks_uri\":\"https://idp.example/jwks\","
    "\"revocation_endpoint\":\"https://idp.example/protocol/revoke\"}";

typedef struct IdpSlot {
    int alive;
    char jwt_hash[80];
    int account_id;
    char provider[64];
    char idp_sub[80];
    char idp_sid[80];
    char payload[4096];
    long access_exp;
    long refresh_exp;
    long token_version;
    char refresh_owner[80];
    long refresh_until;
} IdpSlot;

static AppConfig *g_saved_config = NULL;
static AppConfig *g_test_config = NULL;
static IdpSlot g_slots[4];
static time_t g_now = 0;
static int g_execs = 0;
static int g_sweeps = 0;
static int g_refresh_calls = 0;
static int g_refresh_mode = 0;
static int g_commit_lose = 0;
static char *g_reread_payload = NULL;

static void test_store_off_is_a_noop(void);
static void test_upsert_read_round_trip(void);
static void test_fresh_access_does_not_refresh(void);
static void test_claim_win_then_loss(void);
static void test_loser_does_not_call_token_endpoint(void);
static void test_expired_lease_is_reclaimable(void);
static void test_invalid_grant_deletes_row(void);
static void test_commit_loss_rereads(void);
static void test_rekey_reseals_under_new_hash(void);
static void test_delete_and_account_purge(void);
static void test_sweep_is_once_per_minute(void);
static void test_idp_config_gates(void);

static const char *json_string_field(json_t *params, const char *name) {
    json_t *strings;
    json_t *value;

    if (!params) {
        return NULL;
    }
    strings = json_object_get(params, "STRING");
    value = strings ? json_object_get(strings, name) : NULL;
    return json_string_value(value);
}

static long json_int_field(json_t *params, const char *name) {
    json_t *ints;
    json_t *value;

    if (!params) {
        return 0;
    }
    ints = json_object_get(params, "INTEGER");
    value = ints ? json_object_get(ints, name) : NULL;
    if (!value || !json_is_integer(value)) {
        return 0;
    }
    return (long)json_integer_value(value);
}

static void copy_text(char *dst, size_t cap, const char *src) {
    snprintf(dst, cap, "%s", src ? src : "");
}

static IdpSlot *find_hash(const char *hash) {
    size_t i;

    if (!hash) {
        return NULL;
    }
    for (i = 0; i < sizeof(g_slots) / sizeof(g_slots[0]); i++) {
        if (g_slots[i].alive && strcmp(g_slots[i].jwt_hash, hash) == 0) {
            return &g_slots[i];
        }
    }
    return NULL;
}

static IdpSlot *empty_slot(void) {
    size_t i;

    for (i = 0; i < sizeof(g_slots) / sizeof(g_slots[0]); i++) {
        if (!g_slots[i].alive) {
            return &g_slots[i];
        }
    }
    return NULL;
}

static QueryResult *ok_result(const char *data, int affected) {
    QueryResult *result = calloc(1, sizeof(*result));

    if (!result) {
        return NULL;
    }
    result->success = true;
    result->data_json = strdup(data ? data : "[]");
    result->affected_rows = affected;
    result->row_count = 1;
    return result;
}

static char *dump_slot(const IdpSlot *slot) {
    json_t *row = json_object();
    json_t *rows = json_array();
    char *text;

    json_object_set_new(row, "account_id", json_integer(slot->account_id));
    json_object_set_new(row, "provider", json_string(slot->provider));
    json_object_set_new(row, "idp_sub", json_string(slot->idp_sub));
    if (slot->idp_sid[0] != '\0') {
        json_object_set_new(row, "idp_sid", json_string(slot->idp_sid));
    } else {
        json_object_set_new(row, "idp_sid", json_null());
    }
    json_object_set_new(row, "payload_enc", json_string(slot->payload));
    json_object_set_new(row, "access_exp_unix", json_integer(slot->access_exp));
    json_object_set_new(row, "refresh_exp_unix", json_integer(slot->refresh_exp));
    json_object_set_new(row, "token_version", json_integer(slot->token_version));
    if (slot->refresh_owner[0] != '\0') {
        json_object_set_new(row, "refresh_owner", json_string(slot->refresh_owner));
    } else {
        json_object_set_new(row, "refresh_owner", json_null());
    }
    json_object_set_new(row, "refresh_until_unix", json_integer(slot->refresh_until));
    json_object_set_new(row, "now_unix", json_integer(g_now));
    json_array_append_new(rows, row);
    text = json_dumps(rows, JSON_COMPACT);
    json_decref(rows);
    return text;
}

static QueryResult *read_slot(const char *hash) {
    IdpSlot *slot = find_hash(hash);
    char *text;
    QueryResult *result;

    if (!slot) {
        return ok_result("[]", 0);
    }
    text = dump_slot(slot);
    result = ok_result(text ? text : "[]", 1);
    free(text);
    return result;
}

static void clear_slot(IdpSlot *slot) {
    if (!slot) {
        return;
    }
    explicit_bzero(slot->payload, sizeof(slot->payload));
    memset(slot, 0, sizeof(*slot));
}

static QueryResult *idp_query(int query_ref, json_t *params) {
    const char *hash;
    const char *provider;
    const char *sub;
    const char *sid;
    const char *payload;
    const char *owner;
    const char *new_hash;
    IdpSlot *slot;
    long expected;

    g_execs++;
    if (query_ref == OIDC_RP_QREF_IDP_SWEEP) {
        g_sweeps++;
        return ok_result("[]", 0);
    }
    if (query_ref == OIDC_RP_QREF_IDP_UPSERT) {
        hash = json_string_field(params, "JWT_HASH");
        provider = json_string_field(params, "PROVIDER");
        sub = json_string_field(params, "IDP_SUB");
        sid = json_string_field(params, "IDP_SID");
        payload = json_string_field(params, "PAYLOAD_ENC");
        slot = find_hash(hash);
        if (!slot) {
            slot = empty_slot();
        }
        if (!slot || !hash || !payload || strlen(payload) >= sizeof(slot->payload)) {
            return NULL;
        }
        memset(slot, 0, sizeof(*slot));
        slot->alive = 1;
        copy_text(slot->jwt_hash, sizeof(slot->jwt_hash), hash);
        copy_text(slot->provider, sizeof(slot->provider), provider);
        copy_text(slot->idp_sub, sizeof(slot->idp_sub), sub);
        copy_text(slot->idp_sid, sizeof(slot->idp_sid), sid);
        copy_text(slot->payload, sizeof(slot->payload), payload);
        slot->account_id = (int)json_int_field(params, "ACCOUNT_ID");
        slot->access_exp = json_int_field(params, "ACCESS_EXP_UNIX");
        slot->refresh_exp = json_int_field(params, "REFRESH_EXP_UNIX");
        slot->token_version = 1;
        return ok_result("[]", 1);
    }
    if (query_ref == OIDC_RP_QREF_IDP_READ) {
        return read_slot(json_string_field(params, "JWT_HASH"));
    }
    if (query_ref == OIDC_RP_QREF_IDP_CLAIM) {
        hash = json_string_field(params, "JWT_HASH");
        owner = json_string_field(params, "OWNER_UUID");
        expected = json_int_field(params, "EXPECTED_VERSION");
        slot = find_hash(hash);
        if (!slot || slot->token_version != expected ||
            (slot->refresh_owner[0] != '\0' && slot->refresh_until > g_now)) {
            return ok_result("[]", 0);
        }
        copy_text(slot->refresh_owner, sizeof(slot->refresh_owner), owner);
        slot->refresh_until = g_now + json_int_field(params, "LOCK_SECONDS");
        return ok_result("[]", 1);
    }
    if (query_ref == OIDC_RP_QREF_IDP_COMMIT) {
        hash = json_string_field(params, "JWT_HASH");
        owner = json_string_field(params, "OWNER_UUID");
        payload = json_string_field(params, "PAYLOAD_ENC");
        expected = json_int_field(params, "EXPECTED_VERSION");
        slot = find_hash(hash);
        if (!slot || slot->token_version != expected || !owner ||
            strcmp(slot->refresh_owner, owner) != 0) {
            return ok_result("[]", 0);
        }
        if (g_commit_lose) {
            slot->token_version = expected + 1;
            slot->access_exp = g_now + 5000;
            slot->refresh_owner[0] = '\0';
            slot->refresh_until = 0;
            if (g_reread_payload) {
                copy_text(slot->payload, sizeof(slot->payload), g_reread_payload);
            }
            return ok_result("[]", 0);
        }
        if (payload) {
            copy_text(slot->payload, sizeof(slot->payload), payload);
        }
        slot->access_exp = json_int_field(params, "ACCESS_EXP_UNIX");
        slot->refresh_exp = json_int_field(params, "REFRESH_EXP_UNIX");
        slot->token_version = expected + 1;
        slot->refresh_owner[0] = '\0';
        slot->refresh_until = 0;
        return ok_result("[]", 1);
    }
    if (query_ref == OIDC_RP_QREF_IDP_REKEY) {
        hash = json_string_field(params, "OLD_JWT_HASH");
        new_hash = json_string_field(params, "NEW_JWT_HASH");
        payload = json_string_field(params, "PAYLOAD_ENC");
        slot = find_hash(hash);
        if (!slot || !new_hash) {
            return ok_result("[]", 0);
        }
        copy_text(slot->jwt_hash, sizeof(slot->jwt_hash), new_hash);
        if (payload && payload[0] != '\0') {
            copy_text(slot->payload, sizeof(slot->payload), payload);
        }
        return ok_result("[]", 1);
    }
    if (query_ref == OIDC_RP_QREF_IDP_DELETE_JWT) {
        clear_slot(find_hash(json_string_field(params, "JWT_HASH")));
        return ok_result("[]", 1);
    }
    if (query_ref == OIDC_RP_QREF_IDP_DELETE_ACCOUNT) {
        expected = json_int_field(params, "ACCOUNT_ID");
        for (size_t i = 0; i < sizeof(g_slots) / sizeof(g_slots[0]); i++) {
            if (g_slots[i].alive && g_slots[i].account_id == (int)expected) {
                clear_slot(&g_slots[i]);
            }
        }
        return ok_result("[]", 1);
    }
    return ok_result("[]", 0);
}

static time_t test_now(void) {
    return g_now;
}

static void test_sleep(int ms) {
    (void)ms;
}

static int test_refresh(const OIDCRPProviderConfig *provider,
                        const char *refresh_token,
                        OidcRpRefreshResult *out) {
    (void)provider;
    (void)refresh_token;
    g_refresh_calls++;
    if (g_refresh_mode == 1) {
        return OIDC_RP_TOKEN_ERR_INVALID_GRANT;
    }
    out->access_token = strdup("access-new");
    out->refresh_token = strdup("refresh-new");
    out->expires_in = 600;
    out->refresh_expires_in = 6000;
    return OIDC_RP_TOKEN_OK;
}

static void hold_login(const char *hash, const char *access, const char *refresh,
                       long expires_in) {
    OidcRpIdpHeld held;
    OidcRpTokenResponse tokens;
    OidcRpIdTokenClaims claims;
    OIDCRPProviderConfig *provider = &g_test_config->oidc_rp.providers[0];

    memset(&tokens, 0, sizeof(tokens));
    memset(&claims, 0, sizeof(claims));
    tokens.access_token = (char *)access;
    tokens.refresh_token = (char *)refresh;
    tokens.expires_in = expires_in;
    tokens.refresh_expires_in = 7200;
    claims.sub = (char *)"sub-1";
    claims.sid = (char *)"sid-1";
    oidc_rp_idp_capture(&held, provider, &tokens, &claims);
    oidc_rp_idp_save_login(provider, hash, 7, &held);
    oidc_rp_idp_held_clear(&held);
}

void setUp(void) {
    OIDCRPProviderConfig *provider;

    memset(g_slots, 0, sizeof(g_slots));
    g_execs = 0;
    g_sweeps = 0;
    g_refresh_calls = 0;
    g_refresh_mode = 0;
    g_commit_lose = 0;
    if (g_reread_payload) {
        explicit_bzero(g_reread_payload, strlen(g_reread_payload));
        free(g_reread_payload);
        g_reread_payload = NULL;
    }
    g_now = (g_now == 0) ? (time_t)1700000000 : g_now + 120;
    oidc_rp_idp_owner_override[0] = '\0';
    oidc_rp_idp_test_account_purge = 0;
    oidc_rp_idp_query_hook = idp_query;
    oidc_rp_idp_refresh_hook = test_refresh;
    oidc_rp_idp_sleep_hook = test_sleep;
    oidc_rp_idp_now_hook = test_now;
    oidc_rp_http_test_clear_responses();
    oidc_rp_http_test_set_response("openid-configuration", 200, DISCOVERY_JSON);
    TEST_ASSERT_TRUE(oidc_rp_discovery_init());

    g_saved_config = app_config;
    g_test_config = calloc(1, sizeof(*g_test_config));
    TEST_ASSERT_NOT_NULL(g_test_config);
    provider = &g_test_config->oidc_rp.providers[0];
    config_oidc_rp_provider_apply_defaults(provider);
    provider->name = strdup("idp");
    provider->issuer = strdup("https://idp.example");
    provider->client_id = strdup("client");
    provider->client_secret = strdup("secret");
    provider->idp_tokens_store = true;
    memset(provider->idp_tokens_key, 0x3c, sizeof(provider->idp_tokens_key));
    provider->idp_tokens_key_set = true;
    g_test_config->oidc_rp.enabled = true;
    g_test_config->oidc_rp.provider_count = 1;
    g_test_config->oidc_rp.database = strdup("Acuranzo");
    app_config = g_test_config;
}

void tearDown(void) {
    oidc_rp_idp_query_hook = NULL;
    oidc_rp_idp_refresh_hook = NULL;
    oidc_rp_idp_sleep_hook = NULL;
    oidc_rp_idp_now_hook = NULL;
    oidc_rp_idp_owner_override[0] = '\0';
    oidc_rp_idp_test_account_purge = 0;
    oidc_rp_http_test_clear_responses();
    oidc_rp_discovery_shutdown();
    if (g_reread_payload) {
        explicit_bzero(g_reread_payload, strlen(g_reread_payload));
        free(g_reread_payload);
        g_reread_payload = NULL;
    }
    if (g_test_config) {
        cleanup_oidc_rp_config(&g_test_config->oidc_rp);
        free(g_test_config);
        g_test_config = NULL;
    }
    app_config = g_saved_config;
}

static void test_store_off_is_a_noop(void) {
    OidcRpIdpHeld held;
    char *access = (char *)"sentinel";
    const OIDCRPProviderConfig *provider = (const OIDCRPProviderConfig *)(uintptr_t)1;

    g_test_config->oidc_rp.providers[0].idp_tokens_store = false;
    memset(&held, 0, sizeof(held));
    oidc_rp_idp_capture(&held, &g_test_config->oidc_rp.providers[0], NULL, NULL);
    TEST_ASSERT_NULL(held.access_token);
    oidc_rp_idp_save_login(&g_test_config->oidc_rp.providers[0], HASH_A, 7, &held);
    TEST_ASSERT_TRUE(oidc_rp_idp_rekey(HASH_A, HASH_B));
    TEST_ASSERT_EQUAL_INT(0, g_execs);
    TEST_ASSERT_EQUAL_INT(OIDC_RP_IDP_ACCESS_NONE,
                          oidc_rp_idp_ensure_access(HASH_A, &access, &provider));
    TEST_ASSERT_NULL(access);
    TEST_ASSERT_NULL(provider);
}

static void test_upsert_read_round_trip(void) {
    OidcRpIdpRow row;
    char *plain;

    hold_login(HASH_A, "access-1", "refresh-1", 3600);
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(1, oidc_rp_idp_read(HASH_A, &row));
    TEST_ASSERT_EQUAL_INT(7, row.account_id);
    TEST_ASSERT_EQUAL_STRING("idp", row.provider);
    TEST_ASSERT_EQUAL_STRING("sub-1", row.idp_sub);
    TEST_ASSERT_EQUAL_STRING("sid-1", row.idp_sid);
    TEST_ASSERT_EQUAL_INT(1, (int)row.token_version);
    TEST_ASSERT_NULL(row.refresh_owner);
    plain = oidc_rp_idp_open_b64(&g_test_config->oidc_rp.providers[0], HASH_A,
                                 row.payload_enc);
    TEST_ASSERT_NOT_NULL(plain);
    TEST_ASSERT_NOT_NULL(strstr(plain, "access-1"));
    TEST_ASSERT_NOT_NULL(strstr(plain, "refresh-1"));
    explicit_bzero(plain, strlen(plain));
    free(plain);
    oidc_rp_idp_row_free(&row);
}

static void test_fresh_access_does_not_refresh(void) {
    char *access = NULL;
    const OIDCRPProviderConfig *provider = NULL;

    hold_login(HASH_A, "access-1", "refresh-1", 3600);
    g_refresh_calls = 0;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_IDP_ACCESS_OK,
                          oidc_rp_idp_ensure_access(HASH_A, &access, &provider));
    TEST_ASSERT_EQUAL_STRING("access-1", access);
    TEST_ASSERT_NOT_NULL(provider);
    TEST_ASSERT_EQUAL_INT(0, g_refresh_calls);
    token_scrub_free(&access);
}

static void test_claim_win_then_loss(void) {
    hold_login(HASH_A, "access-1", "refresh-1", 1);
    TEST_ASSERT_EQUAL_INT(1, oidc_rp_idp_claim(HASH_A, 1, "owner-a", 15));
    TEST_ASSERT_EQUAL_INT(0, oidc_rp_idp_claim(HASH_A, 1, "owner-b", 15));
}

static void test_loser_does_not_call_token_endpoint(void) {
    char *access = NULL;

    hold_login(HASH_A, "access-1", "refresh-1", 1);
    TEST_ASSERT_EQUAL_INT(1, oidc_rp_idp_claim(HASH_A, 1, "owner-a", 15));
    g_refresh_calls = 0;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_IDP_ACCESS_TIMEOUT,
                          oidc_rp_idp_ensure_access(HASH_A, &access, NULL));
    TEST_ASSERT_EQUAL_INT(0, g_refresh_calls);
    TEST_ASSERT_NULL(access);
}

static void test_expired_lease_is_reclaimable(void) {
    char *access = NULL;
    OidcRpIdpRow row;

    hold_login(HASH_A, "access-1", "refresh-1", 1);
    TEST_ASSERT_EQUAL_INT(1, oidc_rp_idp_claim(HASH_A, 1, "owner-a", 15));
    g_now += 100;
    g_refresh_calls = 0;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_IDP_ACCESS_OK,
                          oidc_rp_idp_ensure_access(HASH_A, &access, NULL));
    TEST_ASSERT_EQUAL_INT(1, g_refresh_calls);
    TEST_ASSERT_EQUAL_STRING("access-new", access);
    token_scrub_free(&access);
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(1, oidc_rp_idp_read(HASH_A, &row));
    TEST_ASSERT_EQUAL_INT(2, (int)row.token_version);
    TEST_ASSERT_NULL(row.refresh_owner);
    oidc_rp_idp_row_free(&row);
}

static void test_invalid_grant_deletes_row(void) {
    char *access = NULL;
    OidcRpIdpRow row;

    hold_login(HASH_A, "access-1", "refresh-1", 1);
    g_refresh_mode = 1;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_IDP_ACCESS_EXPIRED,
                          oidc_rp_idp_ensure_access(HASH_A, &access, NULL));
    TEST_ASSERT_NULL(access);
    TEST_ASSERT_EQUAL_INT(1, g_refresh_calls);
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(0, oidc_rp_idp_read(HASH_A, &row));
    oidc_rp_idp_row_free(&row);
}

static void test_commit_loss_rereads(void) {
    char *access = NULL;

    hold_login(HASH_A, "access-1", "refresh-1", 1);
    g_reread_payload = oidc_rp_idp_seal_b64(&g_test_config->oidc_rp.providers[0],
                                            HASH_A, "access-reread", "refresh-reread");
    TEST_ASSERT_NOT_NULL(g_reread_payload);
    g_commit_lose = 1;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_IDP_ACCESS_OK,
                          oidc_rp_idp_ensure_access(HASH_A, &access, NULL));
    TEST_ASSERT_EQUAL_STRING("access-reread", access);
    token_scrub_free(&access);
}

static void test_rekey_reseals_under_new_hash(void) {
    OidcRpIdpRow row;
    char *plain;

    TEST_ASSERT_TRUE(oidc_rp_idp_rekey(HASH_A, HASH_A));
    TEST_ASSERT_EQUAL_INT(0, g_execs);
    TEST_ASSERT_TRUE(oidc_rp_idp_rekey(HASH_A, HASH_B));
    hold_login(HASH_A, "access-1", "refresh-1", 3600);
    TEST_ASSERT_TRUE(oidc_rp_idp_rekey(HASH_A, HASH_B));
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(0, oidc_rp_idp_read(HASH_A, &row));
    oidc_rp_idp_row_free(&row);
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(1, oidc_rp_idp_read(HASH_B, &row));
    plain = oidc_rp_idp_open_b64(&g_test_config->oidc_rp.providers[0], HASH_B,
                                 row.payload_enc);
    TEST_ASSERT_NOT_NULL(plain);
    TEST_ASSERT_NOT_NULL(strstr(plain, "access-1"));
    explicit_bzero(plain, strlen(plain));
    free(plain);
    oidc_rp_idp_row_free(&row);
}

static void test_delete_and_account_purge(void) {
    OidcRpIdpRow row;

    hold_login(HASH_A, "access-1", "refresh-1", 3600);
    hold_login(HASH_B, "access-2", "refresh-2", 3600);
    TEST_ASSERT_TRUE(oidc_rp_idp_delete_jwt(HASH_A));
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(0, oidc_rp_idp_read(HASH_A, &row));
    oidc_rp_idp_row_free(&row);
    TEST_ASSERT_TRUE(oidc_rp_idp_delete_jwt(HASH_A));

    hold_login(HASH_A, "access-1", "refresh-1", 3600);
    oidc_rp_http_test_set_response("protocol/revoke", 200, "{}");
    oidc_rp_idp_test_account_purge = 1;
    oidc_rp_idp_forget_jwt(HASH_A);
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(0, oidc_rp_idp_read(HASH_A, &row));
    oidc_rp_idp_row_free(&row);
    memset(&row, 0, sizeof(row));
    TEST_ASSERT_EQUAL_INT(0, oidc_rp_idp_read(HASH_B, &row));
    oidc_rp_idp_row_free(&row);
}

static void test_sweep_is_once_per_minute(void) {
    int first;

    hold_login(HASH_A, "access-1", "refresh-1", 3600);
    first = g_sweeps;
    TEST_ASSERT_EQUAL_INT(1, first);
    hold_login(HASH_B, "access-2", "refresh-2", 3600);
    TEST_ASSERT_EQUAL_INT(first, g_sweeps);
}

static void test_idp_config_gates(void) {
    OIDCRPProviderConfig provider;
    OIDCRelyingPartyConfig cfg;

    memset(&provider, 0, sizeof(provider));
    config_oidc_rp_provider_apply_defaults(&provider);
    TEST_ASSERT_TRUE(oidc_rp_provider_idp_ok(&provider));
    provider.idp_refresh_skew_seconds = 3601;
    TEST_ASSERT_FALSE(oidc_rp_provider_idp_ok(&provider));
    provider.idp_refresh_skew_seconds = 30;
    provider.idp_refresh_lock_seconds = 4;
    TEST_ASSERT_FALSE(oidc_rp_provider_idp_ok(&provider));
    provider.idp_refresh_lock_seconds = 15;
    provider.account_proxy_max_response_bytes = 100;
    TEST_ASSERT_FALSE(oidc_rp_provider_idp_ok(&provider));
    provider.account_proxy_max_response_bytes = 65536;
    provider.account_proxy_timeout_seconds = 0;
    TEST_ASSERT_FALSE(oidc_rp_provider_idp_ok(&provider));
    provider.account_proxy_timeout_seconds = 5;
    provider.idp_tokens_key_rejected = true;
    TEST_ASSERT_FALSE(oidc_rp_provider_idp_ok(&provider));
    provider.idp_tokens_key_rejected = false;
    provider.idp_tokens_store = true;
    TEST_ASSERT_TRUE(oidc_rp_provider_idp_ok(&provider));
    provider.account_proxy_enabled = true;
    free(provider.account_proxy_path);
    provider.account_proxy_path = NULL;
    TEST_ASSERT_FALSE(oidc_rp_provider_idp_ok(&provider));
    provider.account_proxy_path = strdup("/api/auth/oidc/account");
    TEST_ASSERT_TRUE(oidc_rp_provider_idp_ok(&provider));
    TEST_ASSERT_FALSE(oidc_rp_proxy_path_ok(NULL));
    TEST_ASSERT_FALSE(oidc_rp_proxy_path_ok("api"));
    TEST_ASSERT_FALSE(oidc_rp_proxy_path_ok("/a/../b"));
    TEST_ASSERT_FALSE(oidc_rp_proxy_path_ok("/a://b"));
    TEST_ASSERT_FALSE(oidc_rp_proxy_path_ok("/a b"));
    TEST_ASSERT_TRUE(oidc_rp_proxy_path_ok("/api/auth/oidc/account"));
    config_oidc_rp_provider_cleanup(&provider);

    memset(&cfg, 0, sizeof(cfg));
    TEST_ASSERT_TRUE(oidc_rp_idp_launch_ready(NULL));
    TEST_ASSERT_TRUE(oidc_rp_idp_launch_ready(&cfg));
    cfg.provider_count = 1;
    cfg.providers[0].idp_tokens_store = true;
    TEST_ASSERT_FALSE(oidc_rp_idp_launch_ready(&cfg));
    cfg.database = (char *)"Acuranzo";
    cfg.providers[0].idp_tokens_key_set = true;
    TEST_ASSERT_TRUE(oidc_rp_idp_launch_ready(&cfg));
    cfg.providers[0].account_proxy_enabled = true;
    TEST_ASSERT_FALSE(oidc_rp_idp_launch_ready(&cfg));
    cfg.providers[0].account_proxy_path_count = 1;
    TEST_ASSERT_TRUE(oidc_rp_idp_launch_ready(&cfg));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_store_off_is_a_noop);
    RUN_TEST(test_upsert_read_round_trip);
    RUN_TEST(test_fresh_access_does_not_refresh);
    RUN_TEST(test_claim_win_then_loss);
    RUN_TEST(test_loser_does_not_call_token_endpoint);
    RUN_TEST(test_expired_lease_is_reclaimable);
    RUN_TEST(test_invalid_grant_deletes_row);
    RUN_TEST(test_commit_loss_rereads);
    RUN_TEST(test_rekey_reseals_under_new_hash);
    RUN_TEST(test_delete_and_account_purge);
    RUN_TEST(test_sweep_is_once_per_minute);
    RUN_TEST(test_idp_config_gates);
    return UNITY_END();
}
