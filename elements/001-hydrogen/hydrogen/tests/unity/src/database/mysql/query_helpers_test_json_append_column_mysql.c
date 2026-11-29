/*
 * Unity Test File: MySQL JSON Column Append Helper Tests
 * Tests for mysql_json_append_column in mysql/query_helpers.c
 */

/*
 * CHANGELOG
 * 2026-11-28: Created tests for the linear "name":value appender (NULL value,
 *             numeric raw, string quoting/escaping/trimming, NULL name,
 *             NULL buffer args, buffer growth, repeated appends)
 */

// Standard project header plus Unity Framework header
#include <src/hydrogen.h>
#include <unity.h>

// Include necessary headers for the module being tested
#include <src/database/database_serialize.h>
#include <src/database/mysql/query_helpers.h>

// Test function declarations
void test_mysql_json_append_column_null_value(void);
void test_mysql_json_append_column_numeric_raw(void);
void test_mysql_json_append_column_string_quoted(void);
void test_mysql_json_append_column_string_escaped(void);
void test_mysql_json_append_column_string_trailing_whitespace_trimmed(void);
void test_mysql_json_append_column_empty_string(void);
void test_mysql_json_append_column_null_col_name(void);
void test_mysql_json_append_column_null_buffer_args(void);
void test_mysql_json_append_column_grows_small_buffer(void);
void test_mysql_json_append_column_multiple_columns_with_separator(void);

static char* buf = NULL;
static size_t len = 0;
static size_t cap = 0;

void setUp(void) {
    cap = 4;
    len = 0;
    buf = calloc(1, cap);
}

void tearDown(void) {
    free(buf);
    buf = NULL;
}

void test_mysql_json_append_column_null_value(void) {
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "a", NULL, false));
    TEST_ASSERT_EQUAL_STRING("\"a\":null", buf);
    TEST_ASSERT_EQUAL_size_t(strlen(buf), len);
}

void test_mysql_json_append_column_numeric_raw(void) {
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "id", "42", true));
    TEST_ASSERT_EQUAL_STRING("\"id\":42", buf);
    TEST_ASSERT_EQUAL_size_t(strlen(buf), len);
}

void test_mysql_json_append_column_string_quoted(void) {
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "name", "bob", false));
    TEST_ASSERT_EQUAL_STRING("\"name\":\"bob\"", buf);
    TEST_ASSERT_EQUAL_size_t(strlen(buf), len);
}

void test_mysql_json_append_column_string_escaped(void) {
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "q", "a\"b\\c\nd", false));
    TEST_ASSERT_EQUAL_STRING("\"q\":\"a\\\"b\\\\c\\nd\"", buf);
    TEST_ASSERT_EQUAL_size_t(strlen(buf), len);
}

void test_mysql_json_append_column_string_trailing_whitespace_trimmed(void) {
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "c", "abc   ", false));
    TEST_ASSERT_EQUAL_STRING("\"c\":\"abc\"", buf);
}

void test_mysql_json_append_column_empty_string(void) {
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "e", "", false));
    TEST_ASSERT_EQUAL_STRING("\"e\":\"\"", buf);
}

void test_mysql_json_append_column_null_col_name(void) {
    TEST_ASSERT_FALSE(mysql_json_append_column(&buf, &len, &cap, NULL, "x", false));
    TEST_ASSERT_EQUAL_size_t(0, len);
}

void test_mysql_json_append_column_null_buffer_args(void) {
    TEST_ASSERT_FALSE(mysql_json_append_column(NULL, &len, &cap, "a", "x", false));
    TEST_ASSERT_FALSE(mysql_json_append_column(&buf, NULL, &cap, "a", "x", false));
    TEST_ASSERT_FALSE(mysql_json_append_column(&buf, &len, NULL, "a", "x", false));
}

void test_mysql_json_append_column_grows_small_buffer(void) {
    char longval[2048];
    memset(longval, 'v', sizeof(longval) - 1);
    longval[sizeof(longval) - 1] = '\0';
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "long", longval, false));
    TEST_ASSERT_TRUE(cap > 2048);
    TEST_ASSERT_EQUAL_size_t(strlen(buf), len);
    TEST_ASSERT_EQUAL_size_t(strlen("\"long\":\"") + 2047 + 1, len);
    TEST_ASSERT_EQUAL_CHAR('"', buf[len - 1]);
}

void test_mysql_json_append_column_multiple_columns_with_separator(void) {
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &len, &cap, "{", 1));
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "a", "1", true));
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &len, &cap, ",", 1));
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "b", "x ", false));
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &len, &cap, ",", 1));
    TEST_ASSERT_TRUE(mysql_json_append_column(&buf, &len, &cap, "c", NULL, false));
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &len, &cap, "}", 1));
    TEST_ASSERT_EQUAL_STRING("{\"a\":1,\"b\":\"x\",\"c\":null}", buf);
    TEST_ASSERT_EQUAL_size_t(strlen(buf), len);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_mysql_json_append_column_null_value);
    RUN_TEST(test_mysql_json_append_column_numeric_raw);
    RUN_TEST(test_mysql_json_append_column_string_quoted);
    RUN_TEST(test_mysql_json_append_column_string_escaped);
    RUN_TEST(test_mysql_json_append_column_string_trailing_whitespace_trimmed);
    RUN_TEST(test_mysql_json_append_column_empty_string);
    RUN_TEST(test_mysql_json_append_column_null_col_name);
    RUN_TEST(test_mysql_json_append_column_null_buffer_args);
    RUN_TEST(test_mysql_json_append_column_grows_small_buffer);
    RUN_TEST(test_mysql_json_append_column_multiple_columns_with_separator);

    return UNITY_END();
}
