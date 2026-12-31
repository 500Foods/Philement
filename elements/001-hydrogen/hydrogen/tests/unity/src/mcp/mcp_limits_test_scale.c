/*
 * Unity Test File: MCP limiter scale embed
 */

#include <src/hydrogen.h>
#include <unity.h>

#define MCP_LIMITS_SCALE_EMBEDDED 1
#include "../../standalone/mcp_limits_scale.c"

static AppConfig *saved_app = NULL;

static void test_mcp_limits_scale_collision(void);
static void test_mcp_limits_scale_eviction(void);
static void test_mcp_limits_scale_stress(void);
static void test_mcp_limits_scale_bench(void);

void setUp(void) {
    saved_app = app_config;
    app_config = NULL;
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
}

void tearDown(void) {
    app_config = saved_app;
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
}

static void test_mcp_limits_scale_collision(void) {
    TEST_ASSERT_EQUAL_INT(0, mcp_limits_scale_collision());
}

static void test_mcp_limits_scale_eviction(void) {
    TEST_ASSERT_EQUAL_INT(0, mcp_limits_scale_eviction());
}

static void test_mcp_limits_scale_stress(void) {
    TEST_ASSERT_EQUAL_INT(0, mcp_limits_scale_stress());
}

static void test_mcp_limits_scale_bench(void) {
    TEST_ASSERT_EQUAL_INT(0, mcp_limits_scale_bench());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_mcp_limits_scale_collision);
    RUN_TEST(test_mcp_limits_scale_eviction);
    RUN_TEST(test_mcp_limits_scale_stress);
    RUN_TEST(test_mcp_limits_scale_bench);
    return UNITY_END();
}
