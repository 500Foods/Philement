/*
 * Unity Test File: Database JSON Buffer Append Function Tests
 * Tests for database_json_buffer_append in database_serialize.c
 */

/*
 * CHANGELOG
 * 2026-11-28: Created tests for the linear row-JSON append helper (parameter
 *             validation, offset tracking, geometric growth, NUL termination,
 *             byte-identical result vs strcat building)
 */

// Standard project header plus Unity Framework header
#include <src/hydrogen.h>
#include <unity.h>

// Include necessary headers for the module being tested
#include <src/database/database_serialize.h>

// Test function declarations
void test_database_json_buffer_append_null_args(void);
void test_database_json_buffer_append_null_piece_zero_len(void);
void test_database_json_buffer_append_basic(void);
void test_database_json_buffer_append_grows_geometrically(void);
void test_database_json_buffer_append_matches_strcat(void);

void setUp(void) {
}

void tearDown(void) {
}

void test_database_json_buffer_append_null_args(void) {
    char* buf = calloc(1, 8);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 8;
    char* null_buf = NULL;
    TEST_ASSERT_FALSE(database_json_buffer_append(NULL, &size, &cap, "x", 1));
    TEST_ASSERT_FALSE(database_json_buffer_append(&null_buf, &size, &cap, "x", 1));
    TEST_ASSERT_FALSE(database_json_buffer_append(&buf, NULL, &cap, "x", 1));
    TEST_ASSERT_FALSE(database_json_buffer_append(&buf, &size, NULL, "x", 1));
    TEST_ASSERT_FALSE(database_json_buffer_append(&buf, &size, &cap, NULL, 1));
    TEST_ASSERT_EQUAL_size_t(0, size);
    free(buf);
}

void test_database_json_buffer_append_null_piece_zero_len(void) {
    char* buf = calloc(1, 8);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 8;
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, NULL, 0));
    TEST_ASSERT_EQUAL_size_t(0, size);
    TEST_ASSERT_EQUAL_STRING("", buf);
    free(buf);
}

void test_database_json_buffer_append_basic(void) {
    char* buf = calloc(1, 16);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 16;
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "[", 1));
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "\"a\":1xyz", 5));
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "]", 1));
    TEST_ASSERT_EQUAL_size_t(7, size);
    TEST_ASSERT_EQUAL_STRING("[\"a\":1]", buf);
    TEST_ASSERT_EQUAL_size_t(16, cap);
    free(buf);
}

void test_database_json_buffer_append_grows_geometrically(void) {
    char* buf = calloc(1, 4);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 4;
    char piece[100];
    memset(piece, 'z', sizeof(piece));
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, piece, sizeof(piece)));
    TEST_ASSERT_EQUAL_size_t(100, size);
    TEST_ASSERT_TRUE(cap >= 101);
    TEST_ASSERT_EQUAL_CHAR('\0', buf[size]);
    size_t old_cap = cap;
    while (cap == old_cap) {
        TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, piece, sizeof(piece)));
    }
    TEST_ASSERT_TRUE(cap >= old_cap * 2);
    TEST_ASSERT_EQUAL_size_t(strlen(buf), size);
    free(buf);
}

void test_database_json_buffer_append_matches_strcat(void) {
    char* buf = calloc(1, 2);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 2;
    char expected[4096] = "";
    const char* parts[] = { "[", "{", "\"id\":", "1", ",", "\"q\":\"x\\n\"", "}", "]" };
    for (int round = 0; round < 50; round++) {
        for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
            TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, parts[i], strlen(parts[i])));
            strcat(expected, parts[i]);
        }
    }
    TEST_ASSERT_EQUAL_size_t(strlen(expected), size);
    TEST_ASSERT_EQUAL_STRING(expected, buf);
    free(buf);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_database_json_buffer_append_null_args);
    RUN_TEST(test_database_json_buffer_append_null_piece_zero_len);
    RUN_TEST(test_database_json_buffer_append_basic);
    RUN_TEST(test_database_json_buffer_append_grows_geometrically);
    RUN_TEST(test_database_json_buffer_append_matches_strcat);

    return UNITY_END();
}
