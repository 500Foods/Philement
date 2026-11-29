/*
 * Unity Test File: Database JSON Buffer Append Function - Edge Case Tests
 * Additional edge cases for database_json_buffer_append in database_serialize.c
 */

/*
 * CHANGELOG
 * 2026-11-28: Created edge-case tests (exact-fit capacity, growth boundary,
 *             partial piece lengths, embedded NULs, zero-length no-ops,
 *             failed-validation leaves state untouched, large single piece)
 */

// Standard project header plus Unity Framework header
#include <src/hydrogen.h>
#include <unity.h>

// Include necessary headers for the module being tested
#include <src/database/database_serialize.h>

// Test function declarations
void test_database_json_buffer_append_exact_fit_does_not_grow(void);
void test_database_json_buffer_append_one_over_grows(void);
void test_database_json_buffer_append_growth_at_least_doubles(void);
void test_database_json_buffer_append_partial_length_only_copies_len(void);
void test_database_json_buffer_append_embedded_nul_counts_in_size(void);
void test_database_json_buffer_append_zero_len_nonnull_piece_is_noop(void);
void test_database_json_buffer_append_failure_leaves_state_untouched(void);
void test_database_json_buffer_append_large_piece_single_growth(void);
void test_database_json_buffer_append_offset_tracks_across_calls(void);

void setUp(void) {
}

void tearDown(void) {
}

void test_database_json_buffer_append_exact_fit_does_not_grow(void) {
    // capacity 8: 7 bytes of data + NUL terminator fits exactly
    char* buf = calloc(1, 8);
    TEST_ASSERT_NOT_NULL(buf);
    char* original = buf;
    size_t size = 0;
    size_t cap = 8;
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "1234567", 7));
    TEST_ASSERT_EQUAL_size_t(7, size);
    TEST_ASSERT_EQUAL_size_t(8, cap);
    TEST_ASSERT_TRUE(buf == original);
    TEST_ASSERT_EQUAL_STRING("1234567", buf);
    free(buf);
}

void test_database_json_buffer_append_one_over_grows(void) {
    // capacity 8: 8 bytes of data needs 9 with the terminator, so must grow
    char* buf = calloc(1, 8);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 8;
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "12345678", 8));
    TEST_ASSERT_EQUAL_size_t(8, size);
    TEST_ASSERT_TRUE(cap >= 9);
    TEST_ASSERT_EQUAL_STRING("12345678", buf);
    free(buf);
}

void test_database_json_buffer_append_growth_at_least_doubles(void) {
    char* buf = calloc(1, 64);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 64;
    char piece[64];
    memset(piece, 'a', sizeof(piece));
    // Fill to the brim, then force one growth
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, piece, 63));
    TEST_ASSERT_EQUAL_size_t(64, cap);
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "b", 1));
    TEST_ASSERT_TRUE(cap >= 128);
    TEST_ASSERT_EQUAL_size_t(64, size);
    TEST_ASSERT_EQUAL_CHAR('b', buf[63]);
    TEST_ASSERT_EQUAL_CHAR('\0', buf[64]);
    free(buf);
}

void test_database_json_buffer_append_partial_length_only_copies_len(void) {
    char* buf = calloc(1, 16);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 16;
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "abcdef", 3));
    TEST_ASSERT_EQUAL_size_t(3, size);
    TEST_ASSERT_EQUAL_STRING("abc", buf);
    free(buf);
}

void test_database_json_buffer_append_embedded_nul_counts_in_size(void) {
    char* buf = calloc(1, 16);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 16;
    const char piece[] = { 'a', '\0', 'b' };
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, piece, sizeof(piece)));
    TEST_ASSERT_EQUAL_size_t(3, size);
    TEST_ASSERT_EQUAL_CHAR('a', buf[0]);
    TEST_ASSERT_EQUAL_CHAR('\0', buf[1]);
    TEST_ASSERT_EQUAL_CHAR('b', buf[2]);
    TEST_ASSERT_EQUAL_CHAR('\0', buf[3]);
    free(buf);
}

void test_database_json_buffer_append_zero_len_nonnull_piece_is_noop(void) {
    char* buf = calloc(1, 8);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 8;
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "ab", 2));
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "zzz", 0));
    TEST_ASSERT_EQUAL_size_t(2, size);
    TEST_ASSERT_EQUAL_size_t(8, cap);
    TEST_ASSERT_EQUAL_STRING("ab", buf);
    free(buf);
}

void test_database_json_buffer_append_failure_leaves_state_untouched(void) {
    char* buf = calloc(1, 8);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 8;
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "ab", 2));
    // NULL piece with len > 0 is rejected without modifying anything
    TEST_ASSERT_FALSE(database_json_buffer_append(&buf, &size, &cap, NULL, 5));
    TEST_ASSERT_EQUAL_size_t(2, size);
    TEST_ASSERT_EQUAL_size_t(8, cap);
    TEST_ASSERT_EQUAL_STRING("ab", buf);
    free(buf);
}

void test_database_json_buffer_append_large_piece_single_growth(void) {
    char* buf = calloc(1, 4);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 4;
    size_t big = 100000;
    char* piece = malloc(big);
    TEST_ASSERT_NOT_NULL(piece);
    memset(piece, 'x', big);
    TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, piece, big));
    TEST_ASSERT_EQUAL_size_t(big, size);
    TEST_ASSERT_TRUE(cap > big);
    TEST_ASSERT_EQUAL_CHAR('x', buf[big - 1]);
    TEST_ASSERT_EQUAL_CHAR('\0', buf[big]);
    free(piece);
    free(buf);
}

void test_database_json_buffer_append_offset_tracks_across_calls(void) {
    char* buf = calloc(1, 2);
    TEST_ASSERT_NOT_NULL(buf);
    size_t size = 0;
    size_t cap = 2;
    size_t expected = 0;
    for (int i = 0; i < 1000; i++) {
        TEST_ASSERT_TRUE(database_json_buffer_append(&buf, &size, &cap, "ab", 2));
        expected += 2;
        TEST_ASSERT_EQUAL_size_t(expected, size);
        TEST_ASSERT_TRUE(cap > size);
    }
    TEST_ASSERT_EQUAL_size_t(strlen(buf), size);
    TEST_ASSERT_EQUAL_CHAR('a', buf[0]);
    TEST_ASSERT_EQUAL_CHAR('b', buf[size - 1]);
    free(buf);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_database_json_buffer_append_exact_fit_does_not_grow);
    RUN_TEST(test_database_json_buffer_append_one_over_grows);
    RUN_TEST(test_database_json_buffer_append_growth_at_least_doubles);
    RUN_TEST(test_database_json_buffer_append_partial_length_only_copies_len);
    RUN_TEST(test_database_json_buffer_append_embedded_nul_counts_in_size);
    RUN_TEST(test_database_json_buffer_append_zero_len_nonnull_piece_is_noop);
    RUN_TEST(test_database_json_buffer_append_failure_leaves_state_untouched);
    RUN_TEST(test_database_json_buffer_append_large_piece_single_growth);
    RUN_TEST(test_database_json_buffer_append_offset_tracks_across_calls);

    return UNITY_END();
}
