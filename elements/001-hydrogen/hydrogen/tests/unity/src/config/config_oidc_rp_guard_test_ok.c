/*
 * Unity tests for the provisioning-brake and email-key config checks.
 * Maps to src/config/config_oidc_rp_guard.c.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/config/config_oidc_rp.h>
#include <src/config/config_oidc_rp_guard.h>

#include <string.h>

static void test_defaults_pass(void);
static void test_json_overlay(void);
static void test_partial_json_keeps_retry(void);
static void test_ranges_reject(void);
static void test_required_refs(void);
static void test_null_is_safe(void);

static void fresh(OIDCRPProviderConfig *provider) {
    memset(provider, 0, sizeof(*provider));
    config_oidc_rp_provider_apply_defaults(provider);
}

void setUp(void) {
}

void tearDown(void) {
}

static void test_defaults_pass(void) {
    OIDCRPProviderConfig provider;

    fresh(&provider);
    TEST_ASSERT_EQUAL_INT(0, provider.provision_max_new_accounts_per_hour);
    TEST_ASSERT_EQUAL_INT(0, provider.provision_counter_query_ref);
    TEST_ASSERT_EQUAL_INT(900, provider.provision_retry_after_seconds);
    TEST_ASSERT_EQUAL_INT(0, provider.account_linking.email_lookup_query_ref);
    TEST_ASSERT_EQUAL_INT(0, provider.account_linking.email_claim_query_ref);
    TEST_ASSERT_EQUAL_INT(0, provider.account_linking.email_finish_query_ref);
    TEST_ASSERT_EQUAL_INT(0, provider.account_linking.email_contact_query_ref);
    TEST_ASSERT_TRUE(oidc_rp_provider_idp_ok(&provider));
    config_oidc_rp_guard_dump(&provider);
    config_oidc_rp_provider_cleanup(&provider);
}

static void test_json_overlay(void) {
    OIDCRPProviderConfig provider;
    json_t *obj = json_object();
    json_t *limit = json_object();
    json_t *linking = json_object();

    fresh(&provider);
    json_object_set_new(limit, "MaxNewAccountsPerHour", json_integer(7200));
    json_object_set_new(limit, "CounterQueryRef", json_integer(4656));
    json_object_set_new(limit, "RetryAfterSeconds", json_integer(300));
    json_object_set_new(linking, "NormalizedEmailLookupQueryRef", json_integer(4657));
    json_object_set_new(linking, "EmailKeyClaimQueryRef", json_integer(4658));
    json_object_set_new(linking, "EmailKeyFinishQueryRef", json_integer(4659));
    json_object_set_new(linking, "ProvisionContactQueryRef", json_integer(4660));
    json_object_set_new(obj, "ProvisioningLimit", limit);
    json_object_set_new(obj, "AccountLinking", linking);
    config_oidc_rp_guard_load(&provider, obj);
    TEST_ASSERT_EQUAL_INT(7200, provider.provision_max_new_accounts_per_hour);
    TEST_ASSERT_EQUAL_INT(4656, provider.provision_counter_query_ref);
    TEST_ASSERT_EQUAL_INT(300, provider.provision_retry_after_seconds);
    TEST_ASSERT_EQUAL_INT(4657, provider.account_linking.email_lookup_query_ref);
    TEST_ASSERT_EQUAL_INT(4658, provider.account_linking.email_claim_query_ref);
    TEST_ASSERT_EQUAL_INT(4659, provider.account_linking.email_finish_query_ref);
    TEST_ASSERT_EQUAL_INT(4660, provider.account_linking.email_contact_query_ref);
    TEST_ASSERT_TRUE(config_oidc_rp_guard_ok(&provider));
    json_decref(obj);
    config_oidc_rp_provider_cleanup(&provider);
}

static void test_partial_json_keeps_retry(void) {
    OIDCRPProviderConfig provider;
    json_t *obj = json_object();
    json_t *limit = json_object();

    fresh(&provider);
    json_object_set_new(limit, "MaxNewAccountsPerHour", json_integer(0));
    json_object_set_new(obj, "ProvisioningLimit", limit);
    config_oidc_rp_guard_load(&provider, obj);
    TEST_ASSERT_EQUAL_INT(900, provider.provision_retry_after_seconds);
    TEST_ASSERT_EQUAL_INT(0, provider.provision_counter_query_ref);
    json_decref(obj);
    config_oidc_rp_provider_cleanup(&provider);
}

static void test_ranges_reject(void) {
    OIDCRPProviderConfig provider;

    fresh(&provider);
    provider.provision_max_new_accounts_per_hour = 1000001;
    TEST_ASSERT_FALSE(config_oidc_rp_guard_ok(&provider));
    provider.provision_max_new_accounts_per_hour = 0;
    provider.provision_retry_after_seconds = 0;
    TEST_ASSERT_FALSE(config_oidc_rp_guard_ok(&provider));
    provider.provision_retry_after_seconds = 86401;
    TEST_ASSERT_FALSE(config_oidc_rp_guard_ok(&provider));
    provider.provision_retry_after_seconds = 900;
    provider.account_linking.email_lookup_query_ref = -1;
    TEST_ASSERT_FALSE(config_oidc_rp_guard_ok(&provider));
    config_oidc_rp_provider_cleanup(&provider);
}

static void test_required_refs(void) {
    OIDCRPProviderConfig provider;

    fresh(&provider);
    provider.provision_max_new_accounts_per_hour = 10;
    TEST_ASSERT_FALSE(config_oidc_rp_guard_ok(&provider));
    provider.provision_counter_query_ref = 4656;
    TEST_ASSERT_TRUE(config_oidc_rp_guard_ok(&provider));
    provider.account_linking.email_claim_query_ref = 4658;
    TEST_ASSERT_FALSE(config_oidc_rp_guard_ok(&provider));
    provider.account_linking.email_finish_query_ref = 4659;
    TEST_ASSERT_TRUE(config_oidc_rp_guard_ok(&provider));
    config_oidc_rp_provider_cleanup(&provider);
}

static void test_null_is_safe(void) {
    config_oidc_rp_guard_defaults(NULL);
    config_oidc_rp_guard_load(NULL, NULL);
    config_oidc_rp_guard_dump(NULL);
    TEST_ASSERT_FALSE(config_oidc_rp_guard_ok(NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_defaults_pass);
    RUN_TEST(test_json_overlay);
    RUN_TEST(test_partial_json_keeps_retry);
    RUN_TEST(test_ranges_reject);
    RUN_TEST(test_required_refs);
    RUN_TEST(test_null_is_safe);
    return UNITY_END();
}
