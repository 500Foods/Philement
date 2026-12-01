/*
 * Unity tests for oidc_account_password_url.
 *
 * CHANGELOG:
 * 2026-12-01: Initial version
 *
 * TEST_VERSION: 1.0.0
 */

#include <src/hydrogen.h>
#include <unity.h>
#include <src/api/auth/password/password.h>

void test_oidc_account_password_url_null(void);
void test_oidc_account_password_url_scheme(void);
void test_oidc_account_password_url_builds(void);

void setUp(void) {}
void tearDown(void) {}

void test_oidc_account_password_url_null(void) {
    TEST_ASSERT_NULL(oidc_account_password_url(NULL));
    TEST_ASSERT_NULL(oidc_account_password_url(""));
}

void test_oidc_account_password_url_scheme(void) {
    TEST_ASSERT_NULL(oidc_account_password_url("www.500passwords.com/realms/festival"));
    TEST_ASSERT_NULL(oidc_account_password_url("javascript:alert(1)"));
}

void test_oidc_account_password_url_builds(void) {
    char *url = oidc_account_password_url("https://www.500passwords.com/realms/festival/");
    TEST_ASSERT_EQUAL_STRING(
        "https://www.500passwords.com/realms/festival/account/account-security/signing-in",
        url);
    free(url);

    url = oidc_account_password_url("http://localhost:8080/realms/festival");
    TEST_ASSERT_EQUAL_STRING(
        "http://localhost:8080/realms/festival/account/account-security/signing-in",
        url);
    free(url);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_oidc_account_password_url_null);
    RUN_TEST(test_oidc_account_password_url_scheme);
    RUN_TEST(test_oidc_account_password_url_builds);
    return UNITY_END();
}
