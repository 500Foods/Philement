/*
 * Unity tests for conduit_client_query_allowed.
 *
 * CHANGELOG:
 * 2026-12-01: Initial version
 *
 * TEST_VERSION: 1.0.0
 */

#include <src/hydrogen.h>
#include <unity.h>
#include <src/api/conduit/helpers/database_operations.h>

void test_conduit_client_query_allowed_blocks_password_write(void);
void test_conduit_client_query_allowed_blocks_access_tokens(void);
void test_conduit_client_query_allowed_leaves_others(void);

void setUp(void) {}
void tearDown(void) {}

void test_conduit_client_query_allowed_blocks_password_write(void) {
    TEST_ASSERT_FALSE(conduit_client_query_allowed(52));
}

void test_conduit_client_query_allowed_blocks_access_tokens(void) {
    TEST_ASSERT_FALSE(conduit_client_query_allowed(175));
    TEST_ASSERT_FALSE(conduit_client_query_allowed(176));
    TEST_ASSERT_FALSE(conduit_client_query_allowed(177));
    TEST_ASSERT_FALSE(conduit_client_query_allowed(178));
    TEST_ASSERT_FALSE(conduit_client_query_allowed(179));
    TEST_ASSERT_FALSE(conduit_client_query_allowed(180));
}

void test_conduit_client_query_allowed_leaves_others(void) {
    TEST_ASSERT_TRUE(conduit_client_query_allowed(12));
    TEST_ASSERT_TRUE(conduit_client_query_allowed(17));
    TEST_ASSERT_TRUE(conduit_client_query_allowed(155));
    TEST_ASSERT_TRUE(conduit_client_query_allowed(159));
    TEST_ASSERT_TRUE(conduit_client_query_allowed(174));
    TEST_ASSERT_TRUE(conduit_client_query_allowed(181));
    TEST_ASSERT_TRUE(conduit_client_query_allowed(0));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_conduit_client_query_allowed_blocks_password_write);
    RUN_TEST(test_conduit_client_query_allowed_blocks_access_tokens);
    RUN_TEST(test_conduit_client_query_allowed_leaves_others);
    return UNITY_END();
}
