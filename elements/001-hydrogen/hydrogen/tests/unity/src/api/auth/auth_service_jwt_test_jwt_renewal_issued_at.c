/*
 * Unity tests for jwt_renewal_issued_at.
 *
 * CHANGELOG:
 * 2026-12-01: Initial version
 *
 * TEST_VERSION: 1.0.0
 */

#include <src/hydrogen.h>
#include <unity.h>
#include <src/api/auth/auth_service_jwt.h>

void test_jwt_renewal_issued_at_keeps_original(void);
void test_jwt_renewal_issued_at_falls_back(void);

void setUp(void) {}
void tearDown(void) {}

void test_jwt_renewal_issued_at_keeps_original(void) {
    TEST_ASSERT_EQUAL(1700000000, (int)jwt_renewal_issued_at(1700000000, 1800000000));
}

void test_jwt_renewal_issued_at_falls_back(void) {
    TEST_ASSERT_EQUAL(1800000000, (int)jwt_renewal_issued_at(0, 1800000000));
    TEST_ASSERT_EQUAL(1800000000, (int)jwt_renewal_issued_at(-1, 1800000000));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_jwt_renewal_issued_at_keeps_original);
    RUN_TEST(test_jwt_renewal_issued_at_falls_back);
    return UNITY_END();
}
