/*
 * Unity Test File: OIDC RP database store consume
 *
 * Covers the database branch of oidc_rp_state_put / oidc_rp_state_take
 * and the handoff twins. execute_auth_query is the test seam. The
 * in-memory tables stay empty.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/auth_service_database.h>
#include <src/api/auth/oidc_rp/oidc_rp_handoff_store.h>
#include <src/api/auth/oidc_rp/oidc_rp_state.h>
#include <src/api/auth/oidc_rp/oidc_rp_store_db.h>
#include <src/config/config_api.h>
#include <src/config/config_oidc_rp.h>

#include <string.h>

static AppConfig *g_saved_config = NULL;
static AppConfig *g_test_config = NULL;
static int g_fail_queries = 0;

typedef struct StoreSlot {
    char hash[80];
    char provider[120];
    char payload[8192];
    int alive;
} StoreSlot;

static StoreSlot g_slots[4];

static void test_state_round_trip_is_single_use(void);
static void test_wrong_provider_does_not_consume(void);
static void test_query_failure_is_unavailable(void);
static void test_corrupt_payload_is_unavailable(void);
static void test_handoff_round_trip(void);
static void test_key_and_launch_helpers(void);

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

static StoreSlot *slot_for(const char *hash, const char *provider, int require_alive) {
    size_t i;

    for (i = 0; i < sizeof(g_slots) / sizeof(g_slots[0]); i++) {
        if (!g_slots[i].alive && require_alive) {
            continue;
        }
        if (g_slots[i].hash[0] == '\0') {
            continue;
        }
        if (strcmp(g_slots[i].hash, hash) == 0 &&
            strcmp(g_slots[i].provider, provider) == 0) {
            return &g_slots[i];
        }
    }
    return NULL;
}

static StoreSlot *empty_slot(void) {
    size_t i;

    for (i = 0; i < sizeof(g_slots) / sizeof(g_slots[0]); i++) {
        if (g_slots[i].hash[0] == '\0') {
            return &g_slots[i];
        }
    }
    return NULL;
}

static QueryResult *result_with_json(const char *data) {
    QueryResult *result = calloc(1, sizeof(*result));

    if (!result) {
        return NULL;
    }
    result->success = true;
    result->data_json = strdup(data ? data : "[]");
    result->row_count = 1;
    return result;
}

static QueryResult *store_query(int query_ref, const char *database, json_t *params) {
    const char *hash_name = NULL;
    const char *hash;
    const char *provider;
    StoreSlot *slot;

    if (g_fail_queries) {
        return NULL;
    }
    TEST_ASSERT_EQUAL_STRING("Acuranzo", database);
    if (query_ref == OIDC_RP_QREF_STATE_SWEEP || query_ref == OIDC_RP_QREF_HANDOFF_SWEEP) {
        return result_with_json("[]");
    }
    if (query_ref == OIDC_RP_QREF_STATE_INSERT) {
        hash_name = "STATE_HASH";
    } else if (query_ref == OIDC_RP_QREF_HANDOFF_INSERT) {
        hash_name = "HANDOFF_HASH";
    }
    if (hash_name) {
        const char *payload;

        hash = json_string_field(params, hash_name);
        provider = json_string_field(params, "PROVIDER");
        payload = json_string_field(params, "PAYLOAD_ENC");
        TEST_ASSERT_NOT_NULL(hash);
        TEST_ASSERT_NOT_NULL(payload);
        slot = empty_slot();
        TEST_ASSERT_NOT_NULL(slot);
        snprintf(slot->hash, sizeof(slot->hash), "%s", hash);
        snprintf(slot->provider, sizeof(slot->provider), "%s", provider ? provider : "");
        snprintf(slot->payload, sizeof(slot->payload), "%s", payload);
        slot->alive = 1;
        return result_with_json("[]");
    }
    if (query_ref == OIDC_RP_QREF_STATE_CONSUME) {
        hash_name = "STATE_HASH";
    } else if (query_ref == OIDC_RP_QREF_HANDOFF_CONSUME) {
        hash_name = "HANDOFF_HASH";
    }
    if (!hash_name) {
        return result_with_json("[]");
    }
    hash = json_string_field(params, hash_name);
    provider = json_string_field(params, "PROVIDER");
    slot = slot_for(hash ? hash : "", provider ? provider : "", 1);
    if (!slot) {
        return result_with_json("[]");
    }
    {
        char body[8400];
        json_t *row = json_object();
        json_t *rows = json_array();
        char *text;

        json_object_set_new(row, "payload_enc", json_string(slot->payload));
        json_array_append_new(rows, row);
        text = json_dumps(rows, JSON_COMPACT);
        json_decref(rows);
        snprintf(body, sizeof(body), "%s", text ? text : "[]");
        free(text);
        slot->alive = 0;
        return result_with_json(body);
    }
}

void setUp(void) {
    oidc_rp_state_test_disable_sweeper();
    oidc_rp_handoff_store_test_disable_sweeper();
    memset(g_slots, 0, sizeof(g_slots));
    g_fail_queries = 0;
    g_saved_config = app_config;
    g_test_config = calloc(1, sizeof(*g_test_config));
    TEST_ASSERT_NOT_NULL(g_test_config);
    g_test_config->oidc_rp.enabled = true;
    g_test_config->oidc_rp.provider_count = 1;
    g_test_config->oidc_rp.providers[0].name = strdup("500passwords");
    g_test_config->oidc_rp.database = strdup("Acuranzo");
    g_test_config->oidc_rp.store_backend = strdup("database");
    memset(g_test_config->oidc_rp.store_encryption_key, 0xab, 32);
    g_test_config->oidc_rp.store_encryption_key_set = true;
    app_config = g_test_config;
    auth_service_database_test_set_query_fn(store_query);
}

void tearDown(void) {
    auth_service_database_test_clear_query_fn();
    if (g_test_config) {
        cleanup_oidc_rp_config(&g_test_config->oidc_rp);
        free(g_test_config);
        g_test_config = NULL;
    }
    app_config = g_saved_config;
}

static void test_state_round_trip_is_single_use(void) {
    OidcRpStateRecord *rec;
    OidcRpStateRecord *again;

    TEST_ASSERT_TRUE(oidc_rp_state_put("state-value", "nonce-1", "verifier-1",
                                       "Acuranzo", "/return", "127.0.0.1",
                                       "500passwords", 600));
    TEST_ASSERT_EQUAL_size_t(0, oidc_rp_state_size());
    rec = oidc_rp_state_take("state-value");
    TEST_ASSERT_NOT_NULL(rec);
    TEST_ASSERT_EQUAL_STRING("nonce-1", rec->nonce);
    TEST_ASSERT_EQUAL_STRING("verifier-1", rec->code_verifier);
    TEST_ASSERT_EQUAL_STRING("Acuranzo", rec->database);
    TEST_ASSERT_EQUAL_STRING("/return", rec->return_to);
    TEST_ASSERT_EQUAL_STRING("127.0.0.1", rec->client_ip);
    TEST_ASSERT_EQUAL_STRING("500passwords", rec->provider_name);
    TEST_ASSERT_EQUAL_INT(OIDC_RP_STORE_OK, oidc_rp_store_status(OIDC_RP_STORE_KIND_STATE));
    oidc_rp_state_record_free(rec);

    again = oidc_rp_state_take("state-value");
    TEST_ASSERT_NULL(again);
    TEST_ASSERT_EQUAL_INT(OIDC_RP_STORE_MISS, oidc_rp_store_status(OIDC_RP_STORE_KIND_STATE));
    TEST_ASSERT_EQUAL_size_t(0, oidc_rp_state_size());
}

static void test_wrong_provider_does_not_consume(void) {
    OidcRpStateRecord *rec;

    TEST_ASSERT_TRUE(oidc_rp_state_put("state-keep", "nonce-2", "verifier-2",
                                       NULL, NULL, NULL, "500passwords", 0));
    free(g_test_config->oidc_rp.providers[0].name);
    g_test_config->oidc_rp.providers[0].name = strdup("other");
    TEST_ASSERT_NULL(oidc_rp_state_take("state-keep"));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_STORE_MISS, oidc_rp_store_status(OIDC_RP_STORE_KIND_STATE));

    free(g_test_config->oidc_rp.providers[0].name);
    g_test_config->oidc_rp.providers[0].name = strdup("500passwords");
    rec = oidc_rp_state_take("state-keep");
    TEST_ASSERT_NOT_NULL(rec);
    TEST_ASSERT_EQUAL_STRING("nonce-2", rec->nonce);
    oidc_rp_state_record_free(rec);
}

static void test_query_failure_is_unavailable(void) {
    g_fail_queries = 1;
    TEST_ASSERT_FALSE(oidc_rp_state_put("state-down", "nonce", "verifier",
                                        NULL, NULL, NULL, "500passwords", 30));
    TEST_ASSERT_NULL(oidc_rp_state_take("state-down"));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_STORE_UNAVAILABLE,
                          oidc_rp_store_status(OIDC_RP_STORE_KIND_STATE));
}

static void test_corrupt_payload_is_unavailable(void) {
    TEST_ASSERT_TRUE(oidc_rp_state_put("state-bad", "nonce", "verifier",
                                       NULL, NULL, NULL, "500passwords", 30));
    TEST_ASSERT_TRUE(g_slots[0].alive);
    snprintf(g_slots[0].payload, sizeof(g_slots[0].payload), "%s", "aaaa");
    TEST_ASSERT_NULL(oidc_rp_state_take("state-bad"));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_STORE_UNAVAILABLE,
                          oidc_rp_store_status(OIDC_RP_STORE_KIND_STATE));
    TEST_ASSERT_FALSE(g_slots[0].alive);
}

static void test_handoff_round_trip(void) {
    OidcRpHandoffRecord *rec;

    TEST_ASSERT_TRUE(oidc_rp_handoff_store_put("handoff-value", "jwt-1", 42,
                                               "ada", "member", "10.0.0.1",
                                               (time_t)1700000000, 60));
    TEST_ASSERT_EQUAL_size_t(0, oidc_rp_handoff_store_size());
    rec = oidc_rp_handoff_store_take("handoff-value");
    TEST_ASSERT_NOT_NULL(rec);
    TEST_ASSERT_EQUAL_STRING("jwt-1", rec->jwt);
    TEST_ASSERT_EQUAL_INT(42, rec->account_id);
    TEST_ASSERT_EQUAL_STRING("ada", rec->username);
    TEST_ASSERT_EQUAL_STRING("member", rec->roles);
    TEST_ASSERT_EQUAL_INT(OIDC_RP_STORE_OK, oidc_rp_store_status(OIDC_RP_STORE_KIND_HANDOFF));
    oidc_rp_handoff_record_free(rec);

    TEST_ASSERT_NULL(oidc_rp_handoff_store_take("handoff-value"));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_STORE_MISS, oidc_rp_store_status(OIDC_RP_STORE_KIND_HANDOFF));
}

static void test_key_and_launch_helpers(void) {
    unsigned char key[32];
    char hex[65];
    size_t i;
    OIDCRelyingPartyConfig cfg;
    static const char zeros_b64[] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=";

    memset(&cfg, 0, sizeof(cfg));
    TEST_ASSERT_TRUE(oidc_rp_store_launch_ready(NULL));
    TEST_ASSERT_TRUE(oidc_rp_store_launch_ready(&cfg));

    cfg.store_backend = (char *)"database";
    TEST_ASSERT_FALSE(oidc_rp_store_launch_ready(&cfg));
    cfg.database = (char *)"Acuranzo";
    cfg.store_encryption_key_set = true;
    TEST_ASSERT_TRUE(oidc_rp_store_launch_ready(&cfg));

    for (i = 0; i < 32; i++) {
        snprintf(hex + (i * 2u), 3, "%02x", 0xab);
    }
    TEST_ASSERT_TRUE(oidc_rp_decode_store_key(hex, key));
    TEST_ASSERT_EQUAL_UINT8(0xab, key[0]);
    TEST_ASSERT_EQUAL_UINT8(0xab, key[31]);
    TEST_ASSERT_TRUE(oidc_rp_decode_store_key(zeros_b64, key));
    TEST_ASSERT_EQUAL_UINT8(0, key[0]);
    TEST_ASSERT_FALSE(oidc_rp_decode_store_key("not-a-key", key));
    TEST_ASSERT_FALSE(oidc_rp_decode_store_key(NULL, key));

    TEST_ASSERT_FALSE(api_jwt_secret_is_strong(NULL));
    TEST_ASSERT_FALSE(api_jwt_secret_is_strong(""));
    TEST_ASSERT_FALSE(api_jwt_secret_is_strong("default"));
    TEST_ASSERT_FALSE(api_jwt_secret_is_strong("${env.JWT_SECRET}"));
    TEST_ASSERT_FALSE(api_jwt_secret_is_strong("short-secret"));
    TEST_ASSERT_TRUE(api_jwt_secret_is_strong("0123456789abcdef0123456789abcdef"));
    explicit_bzero(key, sizeof(key));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_state_round_trip_is_single_use);
    RUN_TEST(test_wrong_provider_does_not_consume);
    RUN_TEST(test_query_failure_is_unavailable);
    RUN_TEST(test_corrupt_payload_is_unavailable);
    RUN_TEST(test_handoff_round_trip);
    RUN_TEST(test_key_and_launch_helpers);
    return UNITY_END();
}
