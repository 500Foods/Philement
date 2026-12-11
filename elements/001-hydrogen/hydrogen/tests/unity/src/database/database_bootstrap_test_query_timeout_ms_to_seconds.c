/*
 * Unity Test File: query_timeout_ms_to_seconds
 * This file contains unit tests for the millisecond-to-second conversion
 * used when bootstrap loads queries.query_timeout into the query cache.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/database/database_bootstrap.h>

static void test_query_timeout_ms_to_seconds_non_positive(void);
static void test_query_timeout_ms_to_seconds_rounds_up(void);
static void test_query_timeout_ms_to_seconds_stored_budgets(void);
static void test_query_timeout_ms_to_seconds_int_max(void);

void setUp(void) {
}

void tearDown(void) {
}

static void test_query_timeout_ms_to_seconds_non_positive(void) {
    TEST_ASSERT_EQUAL_INT(0, query_timeout_ms_to_seconds(0));
    TEST_ASSERT_EQUAL_INT(0, query_timeout_ms_to_seconds(-1));
    TEST_ASSERT_EQUAL_INT(0, query_timeout_ms_to_seconds(-5000));
}

static void test_query_timeout_ms_to_seconds_rounds_up(void) {
    TEST_ASSERT_EQUAL_INT(1, query_timeout_ms_to_seconds(1));
    TEST_ASSERT_EQUAL_INT(1, query_timeout_ms_to_seconds(999));
    TEST_ASSERT_EQUAL_INT(1, query_timeout_ms_to_seconds(1000));
    TEST_ASSERT_EQUAL_INT(2, query_timeout_ms_to_seconds(1001));
}

static void test_query_timeout_ms_to_seconds_stored_budgets(void) {
    TEST_ASSERT_EQUAL_INT(5, query_timeout_ms_to_seconds(5000));
    TEST_ASSERT_EQUAL_INT(30, query_timeout_ms_to_seconds(30000));
    TEST_ASSERT_EQUAL_INT(60, query_timeout_ms_to_seconds(60000));
}

static void test_query_timeout_ms_to_seconds_int_max(void) {
    /* (2147483647 + 999) / 1000 == 2147484, and the sum is done in long long. */
    TEST_ASSERT_EQUAL_INT(2147484, query_timeout_ms_to_seconds(2147483647));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_query_timeout_ms_to_seconds_non_positive);
    RUN_TEST(test_query_timeout_ms_to_seconds_rounds_up);
    RUN_TEST(test_query_timeout_ms_to_seconds_stored_budgets);
    RUN_TEST(test_query_timeout_ms_to_seconds_int_max);
    return UNITY_END();
}
