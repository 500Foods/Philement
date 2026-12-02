/*
 * Unity tests for personal access token rules.
 *
 * CHANGELOG:
 * 2026-12-01: Initial version
 *
 * TEST_VERSION: 1.0.0
 */

#include <src/hydrogen.h>
#include <unity.h>
#include <src/api/auth/tokens/tokens.h>

#include <stdio.h>
#include <string.h>

void test_access_token_lifetime_seconds(void);
void test_access_token_name_ok(void);
void test_access_token_database_ok(void);
void test_access_token_timezone(void);
void test_access_token_split_and_hint(void);
void test_access_token_ceiling(void);
void test_access_token_ceiling_length(void);
void test_access_token_intersect_roles(void);

void setUp(void) {}
void tearDown(void) {}

static const char *BODY = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQ";

void test_access_token_lifetime_seconds(void) {
    TEST_ASSERT_EQUAL_INT(86400, access_token_lifetime_seconds("1d"));
    TEST_ASSERT_EQUAL_INT(2592000, access_token_lifetime_seconds("30d"));
    TEST_ASSERT_EQUAL_INT(31536000, access_token_lifetime_seconds("1y"));
    TEST_ASSERT_EQUAL_INT(0, access_token_lifetime_seconds("never"));
    TEST_ASSERT_EQUAL_INT(0, access_token_lifetime_seconds(NULL));
}

void test_access_token_name_ok(void) {
    TEST_ASSERT_TRUE(access_token_name_ok("MCP laptop"));
    TEST_ASSERT_TRUE(access_token_name_ok("A.B_C-1"));
    TEST_ASSERT_FALSE(access_token_name_ok(NULL));
    TEST_ASSERT_FALSE(access_token_name_ok(""));
    TEST_ASSERT_FALSE(access_token_name_ok(" leading"));
    TEST_ASSERT_FALSE(access_token_name_ok("trailing "));
    TEST_ASSERT_FALSE(access_token_name_ok("   "));
    TEST_ASSERT_FALSE(access_token_name_ok("bad/name"));
    char long_name[66];
    memset(long_name, 'a', 65);
    long_name[65] = '\0';
    TEST_ASSERT_FALSE(access_token_name_ok(long_name));
    long_name[64] = '\0';
    TEST_ASSERT_TRUE(access_token_name_ok(long_name));
}

void test_access_token_database_ok(void) {
    TEST_ASSERT_TRUE(access_token_database_ok("acuranzo_demo"));
    TEST_ASSERT_TRUE(access_token_database_ok("A-1"));
    TEST_ASSERT_FALSE(access_token_database_ok(NULL));
    TEST_ASSERT_FALSE(access_token_database_ok(""));
    TEST_ASSERT_FALSE(access_token_database_ok("has.dot"));
    TEST_ASSERT_FALSE(access_token_database_ok("has space"));
}

void test_access_token_timezone(void) {
    const char *zone = "America/Vancouver";
    TEST_ASSERT_EQUAL_PTR(zone, access_token_timezone(zone));
    TEST_ASSERT_EQUAL_STRING("UTC", access_token_timezone(NULL));
    TEST_ASSERT_EQUAL_STRING("UTC", access_token_timezone(""));
    TEST_ASSERT_EQUAL_STRING("UTC", access_token_timezone("bad zone"));
    TEST_ASSERT_EQUAL_STRING("UTC", access_token_timezone("UTC;drop"));
}

void test_access_token_split_and_hint(void) {
    char database[65];
    char hint[8];
    char *secret;

    TEST_ASSERT_EQUAL_INT(43, (int)strlen(BODY));
    secret = access_token_format("acuranzo_demo", BODY);
    TEST_ASSERT_NOT_NULL(secret);
    TEST_ASSERT_TRUE(access_token_split(secret, database, sizeof(database)));
    TEST_ASSERT_EQUAL_STRING("acuranzo_demo", database);
    TEST_ASSERT_TRUE(access_token_hint(BODY, hint, sizeof(hint)));
    TEST_ASSERT_EQUAL_STRING("abcde", hint);
    TEST_ASSERT_FALSE(access_token_split("pat_short", database, sizeof(database)));
    TEST_ASSERT_FALSE(access_token_format("bad.db", BODY));
    free(secret);
}

void test_access_token_ceiling(void) {
    const int requested[] = { 2, 2, 1 };
    const int missing[] = { 9 };
    char *out = NULL;

    TEST_ASSERT_EQUAL_INT(1, access_token_ceiling(requested, 3, "3,1,2", &out));
    TEST_ASSERT_EQUAL_STRING("1,2", out);
    free(out);
    out = NULL;

    TEST_ASSERT_EQUAL_INT(0, access_token_ceiling(missing, 1, "1,2", &out));
    TEST_ASSERT_NULL(out);
    TEST_ASSERT_EQUAL_INT(0, access_token_ceiling(requested, 0, "1,2", &out));
    TEST_ASSERT_NULL(out);
}

void test_access_token_ceiling_length(void) {
    int requested[40];
    char held[512];
    size_t used = 0;
    size_t i;
    char *out = NULL;

    held[0] = '\0';
    for (i = 0; i < 40; i++) {
        char piece[16];
        int wrote = snprintf(piece, sizeof(piece), "%s%d", used ? "," : "", 100000 + (int)i);
        TEST_ASSERT_TRUE(wrote > 0);
        memcpy(held + used, piece, (size_t)wrote);
        used += (size_t)wrote;
        held[used] = '\0';
        requested[i] = 100000 + (int)i;
    }
    TEST_ASSERT_TRUE(used > 250);
    TEST_ASSERT_EQUAL_INT(0, access_token_ceiling(requested, 40, held, &out));
    TEST_ASSERT_NULL(out);
}

void test_access_token_intersect_roles(void) {
    char *live = access_token_intersect_roles("1,2,3", "5,3");
    TEST_ASSERT_EQUAL_STRING("3", live);
    free(live);

    live = access_token_intersect_roles("1,2", "5,6");
    TEST_ASSERT_EQUAL_STRING("", live);
    free(live);

    live = access_token_intersect_roles("1,,2", "1,2");
    TEST_ASSERT_EQUAL_STRING("", live);
    free(live);

    live = access_token_intersect_roles("4,1", "1,9,4");
    TEST_ASSERT_EQUAL_STRING("1,4", live);
    free(live);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_access_token_lifetime_seconds);
    RUN_TEST(test_access_token_name_ok);
    RUN_TEST(test_access_token_database_ok);
    RUN_TEST(test_access_token_timezone);
    RUN_TEST(test_access_token_split_and_hint);
    RUN_TEST(test_access_token_ceiling);
    RUN_TEST(test_access_token_ceiling_length);
    RUN_TEST(test_access_token_intersect_roles);
    return UNITY_END();
}
