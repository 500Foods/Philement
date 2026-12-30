/*
 * Unity Test File: OIDC RP account proxy
 *
 * Allowlist matching, request-text rejection, and the upstream
 * response cap. The IdP row is seeded through the query hook.
 * GET /api/auth/oidc/account stays the password handler.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/auth_service_database.h>
#include <src/api/auth/oidc_rp/oidc_rp_account.h>
#include <src/api/auth/oidc_rp/oidc_rp_http.h>
#include <src/api/auth/oidc_rp/oidc_rp_idp.h>
#include <src/config/config_oidc_rp.h>

#include <stdlib.h>
#include <string.h>

static const char HASH_A[] =
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

typedef struct ProxySlot {
    int alive;
    char payload[4096];
    long access_exp;
    long refresh_exp;
} ProxySlot;

static AppConfig *g_saved_config = NULL;
static AppConfig *g_test_config = NULL;
static ProxySlot g_slot;
static time_t g_now = 1700000000;

static void test_text_rejected(void);
static void test_claims_post_matches_configured_path(void);
static void test_exact_allowlist(void);
static void test_rejected_paths_are_forbidden(void);
static void test_query_injection_is_forbidden(void);
static void test_upstream_ok(void);
static void test_upstream_too_large(void);
static void test_status_from_http(void);

static const char *json_string_field(json_t *params, const char *name) {
    json_t *strings;
    json_t *value;

    strings = params ? json_object_get(params, "STRING") : NULL;
    value = strings ? json_object_get(strings, name) : NULL;
    return json_string_value(value);
}

static QueryResult *ok_result(const char *data) {
    QueryResult *result = calloc(1, sizeof(*result));

    if (!result) {
        return NULL;
    }
    result->success = true;
    result->data_json = strdup(data ? data : "[]");
    result->row_count = 1;
    return result;
}

static QueryResult *proxy_query(int query_ref, json_t *params) {
    json_t *row;
    json_t *rows;
    char *text;
    QueryResult *result;
    const char *hash;

    if (query_ref == OIDC_RP_QREF_IDP_SWEEP) {
        return ok_result("[]");
    }
    if (query_ref != OIDC_RP_QREF_IDP_READ) {
        return ok_result("[]");
    }
    hash = json_string_field(params, "JWT_HASH");
    if (!g_slot.alive || !hash || strcmp(hash, HASH_A) != 0) {
        return ok_result("[]");
    }
    row = json_object();
    rows = json_array();
    json_object_set_new(row, "account_id", json_integer(7));
    json_object_set_new(row, "provider", json_string("idp"));
    json_object_set_new(row, "idp_sub", json_string("sub-1"));
    json_object_set_new(row, "idp_sid", json_null());
    json_object_set_new(row, "payload_enc", json_string(g_slot.payload));
    json_object_set_new(row, "access_exp_unix", json_integer(g_slot.access_exp));
    json_object_set_new(row, "refresh_exp_unix", json_integer(g_slot.refresh_exp));
    json_object_set_new(row, "token_version", json_integer(1));
    json_object_set_new(row, "refresh_owner", json_null());
    json_object_set_new(row, "refresh_until_unix", json_integer(0));
    json_object_set_new(row, "now_unix", json_integer(g_now));
    json_array_append_new(rows, row);
    text = json_dumps(rows, JSON_COMPACT);
    json_decref(rows);
    result = ok_result(text ? text : "[]");
    free(text);
    return result;
}

static time_t test_now(void) {
    return g_now;
}

static void seed_slot(void) {
    char *sealed;
    OIDCRPProviderConfig *provider = &g_test_config->oidc_rp.providers[0];

    sealed = oidc_rp_idp_seal_b64(provider, HASH_A, "access-1", "refresh-1");
    TEST_ASSERT_NOT_NULL(sealed);
    snprintf(g_slot.payload, sizeof(g_slot.payload), "%s", sealed);
    explicit_bzero(sealed, strlen(sealed));
    free(sealed);
    g_slot.alive = 1;
    g_slot.access_exp = (long)g_now + 3600;
    g_slot.refresh_exp = (long)g_now + 7200;
}

void setUp(void) {
    OIDCRPProviderConfig *provider;

    memset(&g_slot, 0, sizeof(g_slot));
    oidc_rp_idp_query_hook = proxy_query;
    oidc_rp_idp_refresh_hook = NULL;
    oidc_rp_idp_sleep_hook = NULL;
    oidc_rp_idp_now_hook = test_now;
    oidc_rp_idp_owner_override[0] = '\0';
    oidc_rp_idp_test_account_purge = 0;
    oidc_rp_http_test_clear_responses();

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
    provider->account_proxy_enabled = true;
    provider->account_proxy_paths[0].method = strdup("GET");
    provider->account_proxy_paths[0].path = strdup("/userinfo");
    provider->account_proxy_paths[0].allow_query = true;
    provider->account_proxy_path_count = 1;
    g_test_config->oidc_rp.enabled = true;
    g_test_config->oidc_rp.provider_count = 1;
    g_test_config->oidc_rp.database = strdup("Acuranzo");
    app_config = g_test_config;
    seed_slot();
}

void tearDown(void) {
    oidc_rp_idp_query_hook = NULL;
    oidc_rp_idp_now_hook = NULL;
    oidc_rp_idp_test_account_purge = 0;
    oidc_rp_http_test_clear_responses();
    if (g_test_config) {
        cleanup_oidc_rp_config(&g_test_config->oidc_rp);
        free(g_test_config);
        g_test_config = NULL;
    }
    app_config = g_saved_config;
}

static void test_text_rejected(void) {
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected(NULL, false));
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected("..", false));
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected("/%2e%2e/admin", true));
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected("/%2Fsecret", true));
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected("/a://b", true));
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected("/ok?x=1", true));
    TEST_ASSERT_FALSE(oidc_rp_account_text_rejected("id=1", false));
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected("a\\b", false));
    TEST_ASSERT_TRUE(oidc_rp_account_text_rejected("a\nb", false));
    TEST_ASSERT_FALSE(oidc_rp_account_text_rejected("/userinfo", true));
}

static void test_claims_post_matches_configured_path(void) {
    TEST_ASSERT_TRUE(oidc_rp_account_claims_post("POST", "auth/oidc/account"));
    TEST_ASSERT_FALSE(oidc_rp_account_claims_post("GET", "auth/oidc/account"));
    TEST_ASSERT_FALSE(oidc_rp_account_claims_post("POST", "somewhere"));
    g_test_config->oidc_rp.providers[0].account_proxy_enabled = false;
    TEST_ASSERT_FALSE(oidc_rp_account_claims_post("POST", "auth/oidc/account"));
    g_test_config->oidc_rp.providers[0].account_proxy_enabled = true;
    free(g_test_config->oidc_rp.providers[0].account_proxy_path);
    g_test_config->oidc_rp.providers[0].account_proxy_path = strdup("/api/custom");
    TEST_ASSERT_TRUE(oidc_rp_account_claims_post("POST", "custom"));
    TEST_ASSERT_FALSE(oidc_rp_account_claims_post("POST", "auth/oidc/account"));
}

static void test_exact_allowlist(void) {
    OidcRpProxyResult result;

    oidc_rp_http_test_set_response(NULL, 200, "{\"ok\":true}");
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_FORBIDDEN,
                          oidc_rp_account_request(HASH_A, "POST", "/userinfo", NULL, 0, &result));
    oidc_rp_account_result_clear(&result);
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_FORBIDDEN,
                          oidc_rp_account_request(HASH_A, "GET", "/userinfo/", NULL, 0, &result));
    oidc_rp_account_result_clear(&result);
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_UNBOUND,
                          oidc_rp_account_request("", "GET", "/userinfo", NULL, 0, &result));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_FORBIDDEN,
                          oidc_rp_account_request(HASH_A, "GET", "/missing", NULL, 0, &result));
    oidc_rp_account_result_clear(&result);
    g_slot.alive = 0;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_NOT_FOUND,
                          oidc_rp_account_request(HASH_A, "GET", "/userinfo", NULL, 0, &result));
    oidc_rp_account_result_clear(&result);
}

static void test_rejected_paths_are_forbidden(void) {
    OidcRpProxyResult result;
    const char *paths[] = {
        "/userinfo/../admin",
        "/%2e%2e/admin",
        "/%2f/admin",
        "/a://b"
    };
    size_t i;

    oidc_rp_http_test_set_response(NULL, 200, "{\"ok\":true}");
    for (i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        memset(&result, 0, sizeof(result));
        TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_FORBIDDEN,
                              oidc_rp_account_request(HASH_A, "GET", paths[i], NULL, 0, &result));
        oidc_rp_account_result_clear(&result);
    }
}

static void test_query_injection_is_forbidden(void) {
    OidcRpProxyResult result;

    oidc_rp_http_test_set_response(NULL, 200, "{\"ok\":true}");
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_FORBIDDEN,
                          oidc_rp_account_request(HASH_A, "GET", "/userinfo?x=1", NULL, 0, &result));
    oidc_rp_account_result_clear(&result);
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_FORBIDDEN,
                          oidc_rp_account_request(HASH_A, "GET", "/userinfo", "../etc", 0, &result));
    oidc_rp_account_result_clear(&result);
    g_test_config->oidc_rp.providers[0].account_proxy_paths[0].allow_query = false;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_FORBIDDEN,
                          oidc_rp_account_request(HASH_A, "GET", "/userinfo", "id=1", 0, &result));
    oidc_rp_account_result_clear(&result);
}

static void test_upstream_ok(void) {
    OidcRpProxyResult result;
    json_t *ok;

    oidc_rp_http_test_set_response("/userinfo", 200, "{\"ok\":true}");
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_OK,
                          oidc_rp_account_request(HASH_A, "GET", "/userinfo", "id=1", 0, &result));
    TEST_ASSERT_EQUAL_INT(200, (int)result.http_status);
    ok = result.json ? json_object_get(result.json, "ok") : NULL;
    TEST_ASSERT_TRUE(json_is_true(ok));
    oidc_rp_account_result_clear(&result);
}

static void test_upstream_too_large(void) {
    OidcRpProxyResult result;
    char body[2000];

    memset(body, 'x', sizeof(body) - 1);
    body[sizeof(body) - 1] = '\0';
    g_test_config->oidc_rp.providers[0].account_proxy_max_response_bytes = 1024;
    oidc_rp_http_test_set_response("/userinfo", 0, body);
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_TOO_LARGE,
                          oidc_rp_account_request(HASH_A, "GET", "/userinfo", NULL, 0, &result));
    oidc_rp_account_result_clear(&result);
}

static void test_status_from_http(void) {
    OidcRpHttpResponse http;

    memset(&http, 0, sizeof(http));
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_UPSTREAM, oidc_rp_account_status_from_http(NULL, 1024));
    http.http_status = 200;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_OK, oidc_rp_account_status_from_http(&http, 1024));
    http.http_status = 0;
    http.error_message = (char *)"timed out";
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_TIMEOUT, oidc_rp_account_status_from_http(&http, 1024));
    http.error_message = NULL;
    http.body_size = 2000;
    TEST_ASSERT_EQUAL_INT(OIDC_RP_PROXY_TOO_LARGE, oidc_rp_account_status_from_http(&http, 1024));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_text_rejected);
    RUN_TEST(test_claims_post_matches_configured_path);
    RUN_TEST(test_exact_allowlist);
    RUN_TEST(test_rejected_paths_are_forbidden);
    RUN_TEST(test_query_injection_is_forbidden);
    RUN_TEST(test_upstream_ok);
    RUN_TEST(test_upstream_too_large);
    RUN_TEST(test_status_from_http);
    return UNITY_END();
}
