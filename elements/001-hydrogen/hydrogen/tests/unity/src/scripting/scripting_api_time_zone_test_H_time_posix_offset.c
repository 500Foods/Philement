/*
 * Unity Test File: H_time_posix_offset
 *
 * POSIX TZ strings. No start/end rule means standard time only.
 * The offset is hours west. A southern year has start after end.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdint.h>
#include <string.h>
#include <time.h>

#include <src/scripting/scripting_api_internal.h>

void test_H_time_posix_offset_rejects(void);
void test_H_time_posix_offset_vectors(void);
void test_H_time_posix_pieces(void);

static void assert_off(const char* tz, int64_t epoch, long expect_off,
                       int expect_dst, const char* expect_abbr) {
    long gmtoff = 99L;
    int isdst = 9;
    char abbr[16];

    memset(abbr, 'x', sizeof abbr);
    TEST_ASSERT_TRUE_MESSAGE(H_time_posix_offset(tz, epoch, &gmtoff, &isdst,
                                                 abbr, sizeof abbr), tz);
    TEST_ASSERT_EQUAL_INT64_MESSAGE((int64_t)expect_off, (int64_t)gmtoff, tz);
    TEST_ASSERT_EQUAL_INT_MESSAGE(expect_dst, isdst, tz);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expect_abbr, abbr, tz);
}

static void assert_rule(const char* text, int kind, int a, int b, int c, int sec) {
    HTimeRule rule;
    const char* end = NULL;
    const char* next = NULL;

    memset(&rule, 0, sizeof rule);
    end = text + strlen(text);
    next = H_time_posix_rule(text, end, &rule);
    TEST_ASSERT_NOT_NULL_MESSAGE(next, text);
    TEST_ASSERT_EQUAL_PTR(end, next);
    TEST_ASSERT_EQUAL_INT(kind, rule.kind);
    TEST_ASSERT_EQUAL_INT(a, rule.a);
    TEST_ASSERT_EQUAL_INT(b, rule.b);
    TEST_ASSERT_EQUAL_INT(c, rule.c);
    TEST_ASSERT_EQUAL_INT(sec, rule.sec);
}

void setUp(void) {
}

void tearDown(void) {
}

void test_H_time_posix_offset_rejects(void) {
    long gmtoff = 1L;
    int isdst = 1;
    char abbr[16];
    const unsigned char open_only[] = {'\n', 'M', 'S', 'T', '7'};

    abbr[0] = '\0';
    TEST_ASSERT_FALSE(H_time_posix_offset(NULL, 0, &gmtoff, &isdst, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_offset("MST7", 0, NULL, &isdst, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_offset("MST7", 0, &gmtoff, NULL, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_offset("MST7", 0, &gmtoff, &isdst, NULL, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_offset("MST7", 0, &gmtoff, &isdst, abbr, 3u));
    TEST_ASSERT_FALSE(H_time_posix_offset("", 0, &gmtoff, &isdst, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_offset("AB1", 0, &gmtoff, &isdst, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_offset("ABC25", 0, &gmtoff, &isdst, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_offset("PST8PDT,M3.2.0", 0, &gmtoff, &isdst,
                                          abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_at(NULL, 0u, 0u, 0, &gmtoff, &isdst,
                                      abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_posix_at(open_only, sizeof open_only, 0u, 0,
                                      &gmtoff, &isdst, abbr, sizeof abbr));
}

void test_H_time_posix_offset_vectors(void) {
    const char* pacific = "PST8PDT,M3.2.0,M11.1.0";
    const unsigned char tail[] = {'\n', 'M', 'S', 'T', '7', '\n'};
    long gmtoff = 0;
    int isdst = 0;
    char abbr[16];

    assert_off(pacific, 1583661540, -28800L, 0, "PST");
    assert_off(pacific, 1583661600, -25200L, 1, "PDT");
    assert_off(pacific, 1604221140, -25200L, 1, "PDT");
    assert_off(pacific, 1604221200, -28800L, 0, "PST");
    assert_off("MST7", 0, -25200L, 0, "MST");
    assert_off("MST7", 1593630000, -25200L, 0, "MST");
    assert_off("PST8PDT", 1593630000, -28800L, 0, "PST");
    assert_off("AEST-10AEDT,M10.1.0,M4.1.0", 1579118400, 39600L, 1, "AEDT");
    assert_off("AEST-10AEDT,M10.1.0,M4.1.0", 1593630000, 36000L, 0, "AEST");
    assert_off("IST-5:30", 0, 19800L, 0, "IST");
    assert_off("IST-5:30:00", 0, 19800L, 0, "IST");
    assert_off("<GMT>0", 0, 0L, 0, "GMT");
    assert_off("ABC24", 0, -86400L, 0, "ABC");
    assert_off("EST5EDT,J1,J365", 1577836800, -18000L, 0, "EST");
    assert_off("EST5EDT,J1,J365", 1593630000, -14400L, 1, "EDT");
    assert_off("XXX0YYY,0/0,365/0", 1577836800, 3600L, 1, "YYY");
    assert_off("XXX0YYY,0/0,365/0", 1609372800, 0L, 0, "XXX");

    TEST_ASSERT_TRUE(H_time_posix_at(tail, sizeof tail, 0u, 0, &gmtoff, &isdst,
                                     abbr, sizeof abbr));
    TEST_ASSERT_EQUAL_INT64(-25200, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_INT(0, isdst);
    TEST_ASSERT_EQUAL_STRING("MST", abbr);
}

void test_H_time_posix_pieces(void) {
    char name[16];
    const char* text = NULL;
    const char* next = NULL;
    const char* end = NULL;
    long west = 0;
    int value = 0;
    HTimeRule rule;
    int64_t at = 0;
    int64_t expect = 0;
    struct tm when;
    time_t stamp;

    text = "PST8";
    end = text + strlen(text);
    next = H_time_posix_name(text, end, name, sizeof name);
    TEST_ASSERT_EQUAL_PTR(text + 3, next);
    TEST_ASSERT_EQUAL_STRING("PST", name);
    TEST_ASSERT_NULL(H_time_posix_name(NULL, end, name, sizeof name));
    TEST_ASSERT_NULL(H_time_posix_name("AB", "AB" + 2, name, sizeof name));
    TEST_ASSERT_NULL(H_time_posix_name("<>", "<>" + 2, name, sizeof name));
    next = H_time_posix_name("<GMT>0", "<GMT>0" + 6, name, sizeof name);
    TEST_ASSERT_NOT_NULL(next);
    TEST_ASSERT_EQUAL_STRING("GMT", name);

    next = H_time_posix_west("5:30:01", "5:30:01" + 7, &west);
    TEST_ASSERT_NOT_NULL(next);
    TEST_ASSERT_EQUAL_INT64(19801, (int64_t)west);
    next = H_time_posix_west("-5", "-5" + 2, &west);
    TEST_ASSERT_NOT_NULL(next);
    TEST_ASSERT_EQUAL_INT64(-18000, (int64_t)west);
    TEST_ASSERT_NULL(H_time_posix_west("5:60", "5:60" + 4, &west));
    TEST_ASSERT_NULL(H_time_posix_west(NULL, NULL, &west));
    TEST_ASSERT_NULL(H_time_posix_west("25", "25" + 2, &west));

    next = H_time_posix_int("12,", "12," + 3, &value);
    TEST_ASSERT_EQUAL_PTR("12," + 2, next);
    TEST_ASSERT_EQUAL_INT(12, value);
    TEST_ASSERT_NULL(H_time_posix_int("366", "366" + 3, &value));
    TEST_ASSERT_NULL(H_time_posix_int("", "", &value));

    assert_rule("M3.2.0", 'M', 3, 2, 0, 7200);
    assert_rule("J60/2:30:00", 'J', 60, 0, 0, 9000);
    assert_rule("0", 'D', 0, 0, 0, 7200);
    assert_rule("M3.2.0/-1", 'M', 3, 2, 0, -3600);
    TEST_ASSERT_NULL(H_time_posix_rule("M13.1.0", "M13.1.0" + 7, &rule));
    TEST_ASSERT_NULL(H_time_posix_rule("X", "X" + 1, &rule));
    TEST_ASSERT_NULL(H_time_posix_rule("J0", "J0" + 2, &rule));
    TEST_ASSERT_NULL(H_time_posix_rule("J366", "J366" + 4, &rule));
    TEST_ASSERT_NULL(H_time_posix_rule(NULL, NULL, &rule));

    TEST_ASSERT_TRUE(H_time_parse_text("2020-01-01T02:00:00Z", 20u, &expect));
    memset(&rule, 0, sizeof rule);
    TEST_ASSERT_NOT_NULL(H_time_posix_rule("J1", "J1" + 2, &rule));
    TEST_ASSERT_TRUE(H_time_posix_rule_epoch(2020, &rule, 0L, &at));
    TEST_ASSERT_EQUAL_INT64(expect, at);

    TEST_ASSERT_TRUE(H_time_parse_text("2020-02-29T02:00:00Z", 20u, &expect));
    TEST_ASSERT_NOT_NULL(H_time_posix_rule("59", "59" + 2, &rule));
    TEST_ASSERT_TRUE(H_time_posix_rule_epoch(2020, &rule, 0L, &at));
    TEST_ASSERT_EQUAL_INT64(expect, at);

    TEST_ASSERT_TRUE(H_time_parse_text("2020-03-08T10:00:00Z", 20u, &expect));
    TEST_ASSERT_NOT_NULL(H_time_posix_rule("M3.2.0", "M3.2.0" + 6, &rule));
    TEST_ASSERT_TRUE(H_time_posix_rule_epoch(2020, &rule, -28800L, &at));
    TEST_ASSERT_EQUAL_INT64(expect, at);

    TEST_ASSERT_NOT_NULL(H_time_posix_rule("M10.5.0", "M10.5.0" + 7, &rule));
    TEST_ASSERT_TRUE(H_time_posix_rule_epoch(2020, &rule, 0L, &at));
    stamp = (time_t)at;
    TEST_ASSERT_NOT_NULL(gmtime_r(&stamp, &when));
    TEST_ASSERT_EQUAL_INT(2020 - 1900, when.tm_year);
    TEST_ASSERT_EQUAL_INT(9, when.tm_mon);
    TEST_ASSERT_EQUAL_INT(0, when.tm_wday);
    TEST_ASSERT_EQUAL_INT(2, when.tm_hour);
    TEST_ASSERT_TRUE(when.tm_mday >= 25);

    TEST_ASSERT_NOT_NULL(H_time_posix_rule("M10.1.0", "M10.1.0" + 7, &rule));
    TEST_ASSERT_TRUE(H_time_posix_rule_epoch(2020, &rule, 0L, &at));
    stamp = (time_t)at;
    TEST_ASSERT_NOT_NULL(gmtime_r(&stamp, &when));
    TEST_ASSERT_EQUAL_INT(9, when.tm_mon);
    TEST_ASSERT_EQUAL_INT(0, when.tm_wday);
    TEST_ASSERT_TRUE(when.tm_mday <= 7);

    TEST_ASSERT_FALSE(H_time_posix_rule_epoch(2020, NULL, 0L, &at));
    rule.kind = 'Q';
    TEST_ASSERT_FALSE(H_time_posix_rule_epoch(2020, &rule, 0L, &at));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_time_posix_offset_rejects);
    RUN_TEST(test_H_time_posix_offset_vectors);
    RUN_TEST(test_H_time_posix_pieces);
    return UNITY_END();
}
