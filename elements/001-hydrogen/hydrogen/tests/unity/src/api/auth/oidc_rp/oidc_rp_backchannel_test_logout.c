/*
 * Unity Test File: OIDC back-channel logout.
 * Covers logout-token checks, sid and sub revoke, replay, and the
 * sid-only login row. JWKS is served through the HTTP test seam.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/auth_service_database.h>
#include <src/api/auth/oidc_rp/oidc_rp_backchannel.h>
#include <src/api/auth/oidc_rp/oidc_rp_discovery.h>
#include <src/api/auth/oidc_rp/oidc_rp_http.h>
#include <src/api/auth/oidc_rp/oidc_rp_idp.h>
#include <src/api/auth/oidc_rp/oidc_rp_jwks.h>
#include <src/api/auth/oidc_rp/oidc_rp_link.h>
#include <src/utils/utils_crypto.h>

#include <openssl/evp.h>
#include <openssl/bn.h>
#include <openssl/core_names.h>

#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *DISCOVERY_JSON =
    "{\"issuer\":\"https://idp.example\","
    "\"authorization_endpoint\":\"https://idp.example/auth\","
    "\"token_endpoint\":\"https://idp.example/token\","
    "\"jwks_uri\":\"https://idp.example/jwks\"}";

static EVP_PKEY *g_pkey = NULL;
static char *g_jwks = NULL;
static AppConfig *g_saved_config = NULL;
static AppConfig *g_cfg = NULL;
static time_t g_now = 0;
static int g_refs[40];
static int g_nrefs = 0;
static int g_fail_ref = 0;
static int g_record_affected = 1;
static int g_find_mode = 1;
static char g_payload_enc[8];
static long g_refresh_exp = -1;
static int g_link_ref = 0;
static int g_link_mode = 0;

static void test_claims_disabled_is_unrouted(void);
static void test_claims_enabled_post_only(void);
static void test_form_token_percent_decodes(void);
static void test_malformed_token_is_400(void);
static void test_unknown_issuer_is_400(void);
static void test_discovery_unavailable_is_400(void);
static void test_bad_signature_is_400(void);
static void test_nonce_present_is_400(void);
static void test_missing_events_is_400(void);
static void test_wrong_audience_is_400(void);
static void test_iat_skew_is_400(void);
static void test_expired_token_is_400(void);
static void test_missing_jti_is_400(void);
static void test_missing_sid_and_sub_is_400(void);
static void test_replayed_jti_is_400(void);
static void test_sid_revoke_calls_205_019_203(void);
static void test_unknown_sid_is_200(void);
static void test_sub_only_calls_080_020_204(void);
static void test_record_failure_is_503(void);
static void test_sid_only_login_stores_empty_payload(void);
static void test_launch_requires_database_when_enabled(void);

static time_t test_now(void) {
    return g_now;
}

static QueryResult *make_result(bool success, int affected, const char *json_text) {
    QueryResult *result = calloc(1, sizeof(*result));
    if (!result) return NULL;
    result->success = success;
    result->affected_rows = affected;
    if (json_text) result->data_json = strdup(json_text);
    return result;
}

static QueryResult *idp_hook(int query_ref, json_t *params) {
    json_t *strings;
    json_t *ints;
    json_t *payload;
    json_t *refresh;

    if (g_nrefs < (int)(sizeof(g_refs) / sizeof(g_refs[0]))) g_refs[g_nrefs++] = query_ref;
    strings = params ? json_object_get(params, "STRING") : NULL;
    ints = params ? json_object_get(params, "INTEGER") : NULL;
    payload = strings ? json_object_get(strings, "PAYLOAD_ENC") : NULL;
    refresh = ints ? json_object_get(ints, "REFRESH_EXP_UNIX") : NULL;
    if (json_is_string(payload) && json_string_value(payload)) {
        snprintf(g_payload_enc, sizeof(g_payload_enc), "%s", json_string_value(payload));
    }
    if (json_is_integer(refresh)) g_refresh_exp = (long)json_integer_value(refresh);
    if (g_fail_ref != 0 && query_ref == g_fail_ref) return NULL;
    if (query_ref == OIDC_RP_QREF_LOGOUT_RECORD) return make_result(true, g_record_affected, NULL);
    if (query_ref == OIDC_RP_QREF_IDP_FIND_SID) {
        if (g_find_mode == 2) return NULL;
        if (g_find_mode == 0) return make_result(true, 0, "[]");
        return make_result(true, 1,
                           "[{\"jwt_hash\":\"abc123\",\"account_id\":7,\"payload_enc\":\"\"}]");
    }
    return make_result(true, 1, NULL);
}

static QueryResult *link_hook(int query_ref, const char *database, json_t *params) {
    (void)database;
    (void)params;
    g_link_ref = query_ref;
    if (g_link_mode == 2) return NULL;
    if (g_link_mode == 0) return make_result(true, 0, "[]");
    return make_result(true, 1,
        "[{\"identity_id\":3,\"account_id\":9,\"issuer\":\"https://idp.example\","
        "\"subject\":\"sub-1\",\"email\":null,\"email_verified\":0,\"last_seen_at\":\"\"}]");
}

static bool saw(int query_ref) {
    int i;
    for (i = 0; i < g_nrefs; i++) {
        if (g_refs[i] == query_ref) return true;
    }
    return false;
}

static void ensure_key(void) {
    EVP_PKEY_CTX *ctx;
    BIGNUM *modulus = NULL;
    BIGNUM *exponent = NULL;
    unsigned char *n_buf;
    unsigned char *e_buf;
    char *n_b64;
    char *e_b64;
    int n_len;
    int e_len;

    if (g_pkey) return;
    ctx = EVP_PKEY_CTX_new_from_name(NULL, "RSA", NULL);
    TEST_ASSERT_NOT_NULL(ctx);
    TEST_ASSERT_TRUE(EVP_PKEY_keygen_init(ctx) > 0);
    TEST_ASSERT_TRUE(EVP_PKEY_CTX_set_rsa_keygen_bits(ctx, 2048) > 0);
    TEST_ASSERT_TRUE(EVP_PKEY_keygen(ctx, &g_pkey) > 0);
    EVP_PKEY_CTX_free(ctx);
    TEST_ASSERT_TRUE(EVP_PKEY_get_bn_param(g_pkey, OSSL_PKEY_PARAM_RSA_N, &modulus) > 0);
    TEST_ASSERT_TRUE(EVP_PKEY_get_bn_param(g_pkey, OSSL_PKEY_PARAM_RSA_E, &exponent) > 0);
    n_len = BN_num_bytes(modulus);
    e_len = BN_num_bytes(exponent);
    n_buf = malloc((size_t)n_len);
    e_buf = malloc((size_t)e_len);
    TEST_ASSERT_NOT_NULL(n_buf);
    TEST_ASSERT_NOT_NULL(e_buf);
    BN_bn2bin(modulus, n_buf);
    BN_bn2bin(exponent, e_buf);
    BN_free(modulus);
    BN_free(exponent);
    n_b64 = utils_base64url_encode(n_buf, (size_t)n_len);
    e_b64 = utils_base64url_encode(e_buf, (size_t)e_len);
    free(n_buf);
    free(e_buf);
    TEST_ASSERT_NOT_NULL(n_b64);
    TEST_ASSERT_NOT_NULL(e_b64);
    TEST_ASSERT_TRUE(asprintf(&g_jwks,
        "{\"keys\":[{\"kty\":\"RSA\",\"alg\":\"RS256\",\"use\":\"sig\","
        "\"kid\":\"k1\",\"n\":\"%s\",\"e\":\"%s\"}]}", n_b64, e_b64) > 0);
    free(n_b64);
    free(e_b64);
}

static char *sign_rs256(const char *signing_input) {
    EVP_MD_CTX *mdctx = EVP_MD_CTX_new();
    unsigned char *sig;
    size_t sig_len = 0;
    char *b64;

    TEST_ASSERT_NOT_NULL(mdctx);
    TEST_ASSERT_TRUE(EVP_DigestSignInit(mdctx, NULL, EVP_sha256(), NULL, g_pkey) == 1);
    TEST_ASSERT_TRUE(EVP_DigestSignUpdate(mdctx, signing_input, strlen(signing_input)) == 1);
    TEST_ASSERT_TRUE(EVP_DigestSignFinal(mdctx, NULL, &sig_len) == 1);
    sig = malloc(sig_len);
    TEST_ASSERT_NOT_NULL(sig);
    TEST_ASSERT_TRUE(EVP_DigestSignFinal(mdctx, sig, &sig_len) == 1);
    EVP_MD_CTX_free(mdctx);
    b64 = utils_base64url_encode(sig, sig_len);
    free(sig);
    TEST_ASSERT_NOT_NULL(b64);
    return b64;
}

static char *build_jwt(const char *header_json, const char *payload_json, bool sign) {
    char *header_b64 = utils_base64url_encode((const unsigned char *)header_json, strlen(header_json));
    char *payload_b64 = utils_base64url_encode((const unsigned char *)payload_json, strlen(payload_json));
    char *signing_input = NULL;
    char *sig_b64;
    char *jwt = NULL;

    TEST_ASSERT_NOT_NULL(header_b64);
    TEST_ASSERT_NOT_NULL(payload_b64);
    TEST_ASSERT_TRUE(asprintf(&signing_input, "%s.%s", header_b64, payload_b64) > 0);
    sig_b64 = sign ? sign_rs256(signing_input) : strdup("AAAA");
    TEST_ASSERT_TRUE(asprintf(&jwt, "%s.%s.%s", header_b64, payload_b64, sig_b64) > 0);
    free(header_b64);
    free(payload_b64);
    free(signing_input);
    free(sig_b64);
    return jwt;
}

static json_t *base_payload(void) {
    json_t *payload = json_object();
    json_t *events = json_object();

    json_object_set_new(events, OIDC_RP_BACKCHANNEL_EVENT, json_object());
    json_object_set_new(payload, "iss", json_string("https://idp.example"));
    json_object_set_new(payload, "aud", json_string("client"));
    json_object_set_new(payload, "iat", json_integer((json_int_t)g_now));
    json_object_set_new(payload, "exp", json_integer((json_int_t)g_now + 600));
    json_object_set_new(payload, "jti", json_string("jti-1"));
    json_object_set_new(payload, "sid", json_string("sid-1"));
    json_object_set_new(payload, "sub", json_string("sub-1"));
    json_object_set_new(payload, "events", events);
    return payload;
}

static char *token_from(json_t *payload, bool sign) {
    char *text = json_dumps(payload, JSON_COMPACT);
    char *jwt;
    TEST_ASSERT_NOT_NULL(text);
    jwt = build_jwt("{\"alg\":\"RS256\",\"kid\":\"k1\"}", text, sign);
    free(text);
    return jwt;
}

static int run_payload(json_t *payload, bool sign, const char **error_out) {
    char *jwt = token_from(payload, sign);
    int http = oidc_rp_backchannel_process(jwt, g_now, error_out);
    free(jwt);
    json_decref(payload);
    return http;
}

void setUp(void) {
    OIDCRPProviderConfig *provider;

    g_now = (g_now == 0) ? (time_t)1700000000 : g_now + 120;
    g_nrefs = 0;
    g_fail_ref = 0;
    g_record_affected = 1;
    g_find_mode = 1;
    g_payload_enc[0] = '\0';
    g_refresh_exp = -1;
    g_link_ref = 0;
    g_link_mode = 0;
    ensure_key();
    oidc_rp_idp_query_hook = idp_hook;
    oidc_rp_idp_now_hook = test_now;
    oidc_rp_link_test_set_query_fn(link_hook);
    oidc_rp_http_test_clear_responses();
    oidc_rp_http_test_set_response("openid-configuration", 200, DISCOVERY_JSON);
    oidc_rp_http_test_set_response("/jwks", 200, g_jwks);
    TEST_ASSERT_TRUE(oidc_rp_discovery_init());
    TEST_ASSERT_TRUE(oidc_rp_jwks_init());

    g_saved_config = app_config;
    g_cfg = calloc(1, sizeof(*g_cfg));
    TEST_ASSERT_NOT_NULL(g_cfg);
    g_cfg->api.prefix = strdup("/api");
    provider = &g_cfg->oidc_rp.providers[0];
    config_oidc_rp_provider_apply_defaults(provider);
    free(provider->name);
    free(provider->issuer);
    free(provider->client_id);
    provider->name = strdup("idp");
    provider->issuer = strdup("https://idp.example");
    provider->client_id = strdup("client");
    provider->verify_ssl = false;
    provider->backchannel_logout_enabled = true;
    g_cfg->oidc_rp.enabled = true;
    g_cfg->oidc_rp.provider_count = 1;
    g_cfg->oidc_rp.database = strdup("Acuranzo");
    app_config = g_cfg;
}

void tearDown(void) {
    oidc_rp_idp_query_hook = NULL;
    oidc_rp_idp_now_hook = NULL;
    oidc_rp_link_test_set_query_fn(NULL);
    oidc_rp_http_test_clear_responses();
    oidc_rp_discovery_shutdown();
    oidc_rp_jwks_shutdown();
    if (g_cfg) {
        cleanup_oidc_rp_config(&g_cfg->oidc_rp);
        free(g_cfg->api.prefix);
        free(g_cfg);
        g_cfg = NULL;
    }
    app_config = g_saved_config;
}

static void test_claims_disabled_is_unrouted(void) {
    g_cfg->oidc_rp.providers[0].backchannel_logout_enabled = false;
    TEST_ASSERT_FALSE(oidc_rp_backchannel_claims("POST", "auth/oidc/backchannel-logout"));
    TEST_ASSERT_FALSE(oidc_rp_ingress_claims("POST", "auth/oidc/backchannel-logout"));
}

static void test_claims_enabled_post_only(void) {
    TEST_ASSERT_TRUE(oidc_rp_backchannel_claims("POST", "auth/oidc/backchannel-logout"));
    TEST_ASSERT_TRUE(oidc_rp_ingress_claims("POST", "auth/oidc/backchannel-logout"));
    TEST_ASSERT_FALSE(oidc_rp_backchannel_claims("GET", "auth/oidc/backchannel-logout"));
    TEST_ASSERT_TRUE(oidc_rp_backchannel_form_type("application/x-www-form-urlencoded; charset=UTF-8"));
    TEST_ASSERT_FALSE(oidc_rp_backchannel_form_type("application/json"));
    TEST_ASSERT_FALSE(oidc_rp_backchannel_form_type(NULL));
}

static void test_form_token_percent_decodes(void) {
    const char *body = "a=1&logout_token=ab%2Bcd&b=2";
    char *token = oidc_rp_backchannel_form_token(body, strlen(body));
    TEST_ASSERT_EQUAL_STRING("ab+cd", token);
    free(token);
    TEST_ASSERT_NULL(oidc_rp_backchannel_form_token("a=1", 3));
}

static void test_malformed_token_is_400(void) {
    const char *error = NULL;
    TEST_ASSERT_EQUAL_INT(400, oidc_rp_backchannel_process("not-a-token", g_now, &error));
    TEST_ASSERT_EQUAL_STRING("malformed_logout_token", error);
}

static void test_unknown_issuer_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_set_new(payload, "iss", json_string("https://other.example"));
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, false, &error));
    TEST_ASSERT_EQUAL_STRING("unknown_issuer", error);
}

static void test_discovery_unavailable_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    oidc_rp_http_test_clear_responses();
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, false, &error));
    TEST_ASSERT_EQUAL_STRING("discovery_unavailable", error);
}

static void test_bad_signature_is_400(void) {
    const char *error = NULL;
    TEST_ASSERT_EQUAL_INT(400, run_payload(base_payload(), false, &error));
    TEST_ASSERT_EQUAL_STRING("invalid_logout_token", error);
}

static void test_nonce_present_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_set_new(payload, "nonce", json_null());
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, true, &error));
    TEST_ASSERT_EQUAL_STRING("nonce_present", error);
}

static void test_missing_events_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_del(payload, "events");
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, true, &error));
    TEST_ASSERT_EQUAL_STRING("missing_events", error);
}

static void test_wrong_audience_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_set_new(payload, "aud", json_string("other-client"));
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, true, &error));
    TEST_ASSERT_EQUAL_STRING("audience_mismatch", error);
}

static void test_iat_skew_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_set_new(payload, "iat", json_integer((json_int_t)g_now + 120));
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, true, &error));
    TEST_ASSERT_EQUAL_STRING("iat_out_of_range", error);
}

static void test_expired_token_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_set_new(payload, "exp", json_integer((json_int_t)g_now - 120));
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, true, &error));
    TEST_ASSERT_EQUAL_STRING("token_expired", error);
}

static void test_missing_jti_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_del(payload, "jti");
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, true, &error));
    TEST_ASSERT_EQUAL_STRING("missing_jti", error);
}

static void test_missing_sid_and_sub_is_400(void) {
    json_t *payload = base_payload();
    const char *error = NULL;
    json_object_del(payload, "sid");
    json_object_del(payload, "sub");
    TEST_ASSERT_EQUAL_INT(400, run_payload(payload, true, &error));
    TEST_ASSERT_EQUAL_STRING("missing_sid_or_sub", error);
}

static void test_replayed_jti_is_400(void) {
    const char *error = NULL;
    g_record_affected = 0;
    TEST_ASSERT_EQUAL_INT(400, run_payload(base_payload(), true, &error));
    TEST_ASSERT_EQUAL_STRING("replayed_jti", error);
    TEST_ASSERT_FALSE(saw(OIDC_RP_QREF_IDP_FIND_SID));
}

static void test_sid_revoke_calls_205_019_203(void) {
    const char *error = "set";
    TEST_ASSERT_EQUAL_INT(200, run_payload(base_payload(), true, &error));
    TEST_ASSERT_NULL(error);
    TEST_ASSERT_TRUE(saw(OIDC_RP_QREF_LOGOUT_SWEEP));
    TEST_ASSERT_TRUE(saw(OIDC_RP_QREF_LOGOUT_RECORD));
    TEST_ASSERT_TRUE(saw(OIDC_RP_QREF_IDP_FIND_SID));
    TEST_ASSERT_TRUE(saw(19));
    TEST_ASSERT_TRUE(saw(OIDC_RP_QREF_IDP_DELETE_JWT));
    TEST_ASSERT_EQUAL_INT(0, g_link_ref);
}

static void test_unknown_sid_is_200(void) {
    const char *error = "set";
    g_find_mode = 0;
    TEST_ASSERT_EQUAL_INT(200, run_payload(base_payload(), true, &error));
    TEST_ASSERT_NULL(error);
    TEST_ASSERT_FALSE(saw(19));
}

static void test_sub_only_calls_080_020_204(void) {
    json_t *payload = base_payload();
    const char *error = "set";
    json_object_del(payload, "sid");
    g_link_mode = 1;
    TEST_ASSERT_EQUAL_INT(200, run_payload(payload, true, &error));
    TEST_ASSERT_NULL(error);
    TEST_ASSERT_EQUAL_INT(80, g_link_ref);
    TEST_ASSERT_TRUE(saw(20));
    TEST_ASSERT_TRUE(saw(OIDC_RP_QREF_IDP_DELETE_ACCOUNT));
    TEST_ASSERT_FALSE(saw(OIDC_RP_QREF_IDP_FIND_SID));
}

static void test_record_failure_is_503(void) {
    const char *error = NULL;
    g_fail_ref = OIDC_RP_QREF_LOGOUT_RECORD;
    TEST_ASSERT_EQUAL_INT(503, run_payload(base_payload(), true, &error));
    TEST_ASSERT_EQUAL_STRING("temporarily_unavailable", error);
}

static void test_sid_only_login_stores_empty_payload(void) {
    OIDCRPProviderConfig *provider = &g_cfg->oidc_rp.providers[0];
    OidcRpIdpHeld held;
    OidcRpTokenResponse tokens;
    OidcRpIdTokenClaims claims;

    provider->idp_tokens_store = false;
    memset(&tokens, 0, sizeof(tokens));
    memset(&claims, 0, sizeof(claims));
    tokens.expires_in = 3600;
    claims.sub = (char *)"sub-1";
    claims.sid = (char *)"sid-1";
    oidc_rp_idp_capture(&held, provider, &tokens, &claims);
    TEST_ASSERT_NULL(held.access_token);
    TEST_ASSERT_EQUAL_STRING("sid-1", held.sid);
    oidc_rp_idp_save_login(provider, "hashhash", 7, &held);
    TEST_ASSERT_TRUE(saw(OIDC_RP_QREF_IDP_UPSERT));
    TEST_ASSERT_EQUAL_STRING("", g_payload_enc);
    TEST_ASSERT_EQUAL_INT(0, (int)g_refresh_exp);
    oidc_rp_idp_held_clear(&held);
}

static void test_launch_requires_database_when_enabled(void) {
    OIDCRelyingPartyConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.provider_count = 1;
    cfg.providers[0].backchannel_logout_enabled = true;
    TEST_ASSERT_FALSE(oidc_rp_idp_launch_ready(&cfg));
    cfg.database = (char *)"Acuranzo";
    TEST_ASSERT_TRUE(oidc_rp_idp_launch_ready(&cfg));
}

int main(void) {
    int result;

    UNITY_BEGIN();
    RUN_TEST(test_claims_disabled_is_unrouted);
    RUN_TEST(test_claims_enabled_post_only);
    RUN_TEST(test_form_token_percent_decodes);
    RUN_TEST(test_malformed_token_is_400);
    RUN_TEST(test_unknown_issuer_is_400);
    RUN_TEST(test_discovery_unavailable_is_400);
    RUN_TEST(test_bad_signature_is_400);
    RUN_TEST(test_nonce_present_is_400);
    RUN_TEST(test_missing_events_is_400);
    RUN_TEST(test_wrong_audience_is_400);
    RUN_TEST(test_iat_skew_is_400);
    RUN_TEST(test_expired_token_is_400);
    RUN_TEST(test_missing_jti_is_400);
    RUN_TEST(test_missing_sid_and_sub_is_400);
    RUN_TEST(test_replayed_jti_is_400);
    RUN_TEST(test_sid_revoke_calls_205_019_203);
    RUN_TEST(test_unknown_sid_is_200);
    RUN_TEST(test_sub_only_calls_080_020_204);
    RUN_TEST(test_record_failure_is_503);
    RUN_TEST(test_sid_only_login_stores_empty_payload);
    RUN_TEST(test_launch_requires_database_when_enabled);
    result = UNITY_END();
    EVP_PKEY_free(g_pkey);
    free(g_jwks);
    return result;
}
