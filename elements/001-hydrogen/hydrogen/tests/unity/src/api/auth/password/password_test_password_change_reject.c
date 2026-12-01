/*
 * Unity tests for password_change_reject and password_change_message.
 *
 * CHANGELOG:
 * 2026-12-01: Initial version
 *
 * TEST_VERSION: 1.0.0
 */

#include <src/hydrogen.h>
#include <unity.h>
#include <src/api/auth/password/password.h>

void test_password_change_reject_null(void);
void test_password_change_reject_length(void);
void test_password_change_reject_unchanged(void);
void test_password_change_reject_ok(void);
void test_password_change_message(void);

void setUp(void) {}
void tearDown(void) {}

void test_password_change_reject_null(void) {
    TEST_ASSERT_EQUAL_STRING("invalid_password", password_change_reject(NULL, "new-password"));
    TEST_ASSERT_EQUAL_STRING("invalid_password", password_change_reject("old-password", NULL));
    TEST_ASSERT_EQUAL_STRING("invalid_password", password_change_reject("", "new-password"));
}

void test_password_change_reject_length(void) {
    TEST_ASSERT_EQUAL_STRING("invalid_password", password_change_reject("old-password", "short"));
    char long_pw[140];
    memset(long_pw, 'a', 129);
    long_pw[129] = '\0';
    TEST_ASSERT_EQUAL_STRING("invalid_password", password_change_reject("old-password", long_pw));
}

void test_password_change_reject_unchanged(void) {
    TEST_ASSERT_EQUAL_STRING("unchanged", password_change_reject("same-password", "same-password"));
}

void test_password_change_reject_ok(void) {
    TEST_ASSERT_NULL(password_change_reject("old-password", "new-password"));
    TEST_ASSERT_NULL(password_change_reject("short", "new-password"));
}

void test_password_change_message(void) {
    TEST_ASSERT_EQUAL_STRING("Choose a different password.", password_change_message("unchanged"));
    TEST_ASSERT_EQUAL_STRING("Current password is not correct.", password_change_message("current_password"));
    TEST_ASSERT_EQUAL_STRING("Password must be 8 to 128 characters.", password_change_message("invalid_password"));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_password_change_reject_null);
    RUN_TEST(test_password_change_reject_length);
    RUN_TEST(test_password_change_reject_unchanged);
    RUN_TEST(test_password_change_reject_ok);
    RUN_TEST(test_password_change_message);
    return UNITY_END();
}
