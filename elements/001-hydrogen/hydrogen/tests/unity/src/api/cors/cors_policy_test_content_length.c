/*
 * Unity Test File: cors_policy_content_length_allowed
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdio.h>

#include <src/api/cors/cors_policy.h>

void test_content_length_bounds(void);

void setUp(void) {
}

void tearDown(void) {
}

void test_content_length_bounds(void) {
    char exact[32];
    char over[32];

    snprintf(exact, sizeof(exact), "%llu", (unsigned long long)CORS_PROXY_MAX_BYTES);
    snprintf(over, sizeof(over), "%llu", (unsigned long long)CORS_PROXY_MAX_BYTES + 1ull);

    TEST_ASSERT_TRUE(cors_policy_content_length_allowed(NULL));
    TEST_ASSERT_TRUE(cors_policy_content_length_allowed("0"));
    TEST_ASSERT_TRUE(cors_policy_content_length_allowed(exact));
    TEST_ASSERT_FALSE(cors_policy_content_length_allowed(over));
    TEST_ASSERT_FALSE(cors_policy_content_length_allowed("999999999999"));
    TEST_ASSERT_FALSE(cors_policy_content_length_allowed("-1"));
    TEST_ASSERT_FALSE(cors_policy_content_length_allowed("12a"));
    TEST_ASSERT_FALSE(cors_policy_content_length_allowed(""));
    TEST_ASSERT_FALSE(cors_policy_content_length_allowed(" 10"));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_content_length_bounds);
    return UNITY_END();
}
