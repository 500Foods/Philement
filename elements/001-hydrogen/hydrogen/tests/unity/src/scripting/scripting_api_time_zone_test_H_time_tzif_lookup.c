/*
 * Unity Test File: H_time_tzif_lookup
 *
 * A synthetic TZif version 1 exercises the 32-bit section. Real zoneinfo
 * files exercise the 64-bit section. A bad file falls back to UTC.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include <src/scripting/scripting_api_internal.h>

void test_H_time_tzif_lookup_fallback(void);
void test_H_time_tzif_lookup_v1(void);
void test_H_time_zone_resolve_files(void);
void test_H_time_zone_helpers(void);

static void store_be32(unsigned char* p, uint32_t value) {
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

static void fill_cet_v1(unsigned char out[59]) {
    memset(out, 0, 59u);
    memcpy(out, "TZif", 4u);
    store_be32(out + 32, 1u);
    store_be32(out + 36, 1u);
    store_be32(out + 40, 4u);
    store_be32(out + 49, 3600u);
    memcpy(out + 55, "CET", 4u);
}

static void assert_found(const unsigned char* data, size_t len, int64_t epoch,
                         long expect_off, int expect_dst, const char* expect_abbr) {
    long gmtoff = 0;
    int isdst = 0;
    char abbr[16];
    int rc = 0;

    rc = H_time_tzif_lookup(data, len, epoch, &gmtoff, &isdst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FOUND, rc);
    TEST_ASSERT_EQUAL_INT64((int64_t)expect_off, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_INT(expect_dst, isdst);
    TEST_ASSERT_EQUAL_STRING(expect_abbr, abbr);
}

static void assert_utc(const unsigned char* data, size_t len, int64_t epoch) {
    long gmtoff = 9L;
    int isdst = 9;
    char abbr[16];
    int rc = 0;

    rc = H_time_tzif_lookup(data, len, epoch, &gmtoff, &isdst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FALLBACK, rc);
    TEST_ASSERT_EQUAL_INT64(0, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_INT(0, isdst);
    TEST_ASSERT_EQUAL_STRING("UTC", abbr);
}

void setUp(void) {
}

void tearDown(void) {
}

void test_H_time_tzif_lookup_fallback(void) {
    unsigned char cet[59];
    unsigned char short_buf[4] = {'X', 'X', 'X', 'X'};
    unsigned char v2[51];
    long gmtoff = 0;
    int isdst = 0;
    char abbr[16];

    fill_cet_v1(cet);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_BAD,
                          H_time_tzif_lookup(cet, sizeof cet, 0, NULL, &isdst,
                                             abbr, sizeof abbr));
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_BAD,
                          H_time_tzif_lookup(cet, sizeof cet, 0, &gmtoff, &isdst,
                                             abbr, 3u));
    assert_utc(NULL, 0u, 0);
    assert_utc(short_buf, sizeof short_buf, 0);

    cet[4] = '9';
    assert_utc(cet, sizeof cet, 0);
    cet[4] = '\0';

    cet[48] = 5;
    assert_utc(cet, sizeof cet, 0);
    cet[48] = 0;

    memset(cet + 55, 0, 4u);
    assert_utc(cet, sizeof cet, 0);

    memset(v2, 0, sizeof v2);
    memcpy(v2, "TZif", 4u);
    v2[4] = '2';
    store_be32(v2 + 36, 1u);
    store_be32(v2 + 40, 1u);
    assert_utc(v2, sizeof v2, 0);
}

void test_H_time_tzif_lookup_v1(void) {
    unsigned char cet[59];
    unsigned char with_tail[65];
    const unsigned char bytes[] = {0xffu, 0xffu, 0xffu, 0xffu};
    const unsigned char wide[] = {
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu
    };

    fill_cet_v1(cet);
    assert_found(cet, sizeof cet, 0, 3600L, 0, "CET");
    assert_found(cet, sizeof cet, -1, 3600L, 0, "CET");
    assert_found(cet, sizeof cet, 1, 3600L, 0, "CET");

    memcpy(with_tail, cet, sizeof cet);
    memcpy(with_tail + 59, "\nMST7\n", 6u);
    assert_found(with_tail, sizeof with_tail, 0, 3600L, 0, "CET");
    assert_found(with_tail, sizeof with_tail, 1, -25200L, 0, "MST");

    TEST_ASSERT_EQUAL_INT(0, H_time_be_i32(NULL));
    TEST_ASSERT_EQUAL_INT(-1, H_time_be_i32(bytes));
    TEST_ASSERT_EQUAL_INT64(0, H_time_be_i64(NULL));
    TEST_ASSERT_EQUAL_INT64(-1, H_time_be_i64(wide));
}

void test_H_time_zone_resolve_files(void) {
    long gmtoff = 0;
    int isdst = 0;
    char abbr[16];
    char long_name[65];
    int rc = 0;

    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_BAD,
                          H_time_zone_resolve("UTC", 3u, 0, NULL, &isdst,
                                              abbr, sizeof abbr));
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_BAD,
                          H_time_zone_resolve("", 0u, 0, &gmtoff, &isdst,
                                              abbr, sizeof abbr));
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_BAD,
                          H_time_zone_resolve("..", 2u, 0, &gmtoff, &isdst,
                                              abbr, sizeof abbr));
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_BAD,
                          H_time_zone_resolve(".", 1u, 0, &gmtoff, &isdst,
                                              abbr, sizeof abbr));

    rc = H_time_zone_resolve("No/SuchZone", 11u, 1579118400, &gmtoff, &isdst,
                             abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FALLBACK, rc);
    TEST_ASSERT_EQUAL_INT64(0, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_INT(0, isdst);
    TEST_ASSERT_EQUAL_STRING("UTC", abbr);

    rc = H_time_zone_resolve("America/Vancouver", 17u, 1579118400, &gmtoff,
                             &isdst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FOUND, rc);
    TEST_ASSERT_EQUAL_INT64(-28800, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_INT(0, isdst);
    TEST_ASSERT_EQUAL_STRING("PST", abbr);

    rc = H_time_zone_resolve("America/Vancouver", 17u, 1593630000, &gmtoff,
                             &isdst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FOUND, rc);
    TEST_ASSERT_EQUAL_INT64(-25200, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_INT(1, isdst);
    TEST_ASSERT_EQUAL_STRING("PDT", abbr);

    rc = H_time_zone_resolve("Etc/GMT+8", 9u, 1579118400, &gmtoff, &isdst,
                             abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FOUND, rc);
    TEST_ASSERT_EQUAL_INT64(-28800, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_STRING("-08", abbr);

    rc = H_time_zone_resolve("UTC", 3u, 0, &gmtoff, &isdst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FOUND, rc);
    TEST_ASSERT_EQUAL_INT64(0, (int64_t)gmtoff);
    TEST_ASSERT_EQUAL_STRING("UTC", abbr);

    memset(long_name, 'A', sizeof long_name);
    rc = H_time_zone_resolve(long_name, 64u, 0, &gmtoff, &isdst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_FALLBACK, rc);
    rc = H_time_zone_resolve(long_name, 65u, 0, &gmtoff, &isdst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT(H_TIME_ZONE_BAD, rc);
}

void test_H_time_zone_helpers(void) {
    unsigned char buf[4];
    unsigned char header[63];
    HTimeSection sec;
    char abbr[8];
    const unsigned char chars[] = {'C', 'E', 'T', '\0'};
    const unsigned char bare[] = {'C', 'E', 'T'};
    int fd = -1;
    int rc = 0;

    long off = 5L;
    int dst = 5;

    H_time_zone_set_utc(NULL, NULL, NULL, 0u);
    H_time_zone_set_utc(&off, &dst, abbr, sizeof abbr);
    TEST_ASSERT_EQUAL_INT64(0, (int64_t)off);
    TEST_ASSERT_EQUAL_INT(0, dst);
    TEST_ASSERT_EQUAL_STRING("UTC", abbr);

    TEST_ASSERT_TRUE(H_time_name_ok("America/Vancouver", 17u));
    TEST_ASSERT_TRUE(H_time_name_ok("A", 1u));
    TEST_ASSERT_TRUE(H_time_name_ok("Etc/GMT+8", 9u));
    TEST_ASSERT_TRUE(H_time_name_ok("A_B-C", 5u));
    TEST_ASSERT_FALSE(H_time_name_ok(NULL, 1u));
    TEST_ASSERT_FALSE(H_time_name_ok("", 0u));
    TEST_ASSERT_FALSE(H_time_name_ok(".", 1u));
    TEST_ASSERT_FALSE(H_time_name_ok("..", 2u));
    TEST_ASSERT_FALSE(H_time_name_ok("America/.", 9u));
    TEST_ASSERT_FALSE(H_time_name_ok("America/..", 10u));
    TEST_ASSERT_FALSE(H_time_name_ok("/UTC", 4u));
    TEST_ASSERT_FALSE(H_time_name_ok("America/", 8u));
    TEST_ASSERT_FALSE(H_time_name_ok("America//UTC", 12u));
    TEST_ASSERT_FALSE(H_time_name_ok("Bad Name", 8u));

    TEST_ASSERT_FALSE(H_time_path_inside(NULL));
    TEST_ASSERT_FALSE(H_time_path_inside("/usr/share/zoneinfo"));
    TEST_ASSERT_FALSE(H_time_path_inside("/usr/share/zoneinfo/"));
    TEST_ASSERT_FALSE(H_time_path_inside("/usr/share/zoneinfo-extra/UTC"));
    TEST_ASSERT_FALSE(H_time_path_inside("/etc/passwd"));
    TEST_ASSERT_TRUE(H_time_path_inside("/usr/share/zoneinfo/UTC"));

    TEST_ASSERT_FALSE(H_time_read_all(-1, buf, sizeof buf));
    TEST_ASSERT_FALSE(H_time_read_all(0, NULL, 1u));
    fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_TRUE(H_time_read_all(fd, buf, 0u));
    TEST_ASSERT_FALSE(H_time_read_all(fd, buf, sizeof buf));
    rc = close(fd);
    TEST_ASSERT_EQUAL_INT(0, rc);

    TEST_ASSERT_TRUE(H_time_copy_abbr(chars, 4u, 0u, abbr, sizeof abbr));
    TEST_ASSERT_EQUAL_STRING("CET", abbr);
    TEST_ASSERT_FALSE(H_time_copy_abbr(chars, 4u, 0u, abbr, 2u));
    TEST_ASSERT_FALSE(H_time_copy_abbr(chars, 4u, 4u, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_copy_abbr(chars, 4u, 3u, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_copy_abbr(bare, 3u, 0u, abbr, sizeof abbr));
    TEST_ASSERT_FALSE(H_time_copy_abbr(NULL, 1u, 0u, abbr, sizeof abbr));

    memset(header, 0, sizeof header);
    TEST_ASSERT_FALSE(H_time_section(NULL, sizeof header, 0u, 0, &sec));
    TEST_ASSERT_FALSE(H_time_section(header, 10u, 0u, 0, &sec));
    TEST_ASSERT_FALSE(H_time_section(header, sizeof header, 0u, 0, &sec));
    store_be32(header + 32, 1u);
    store_be32(header + 36, 1u);
    store_be32(header + 40, 4u);
    TEST_ASSERT_TRUE(H_time_section(header, 59u, 0u, 0, &sec));
    TEST_ASSERT_EQUAL_UINT64(15u, (uint64_t)sec.span);
    TEST_ASSERT_FALSE(H_time_section(header, 59u, 0u, 1, &sec));
    TEST_ASSERT_TRUE(H_time_section(header, sizeof header, 0u, 1, &sec));
    TEST_ASSERT_EQUAL_UINT64(19u, (uint64_t)sec.span);
    store_be32(header + 36, 0u);
    TEST_ASSERT_FALSE(H_time_section(header, sizeof header, 0u, 0, &sec));
    store_be32(header + 36, 1u);
    store_be32(header + 32, 2001u);
    TEST_ASSERT_FALSE(H_time_section(header, sizeof header, 0u, 0, &sec));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_time_tzif_lookup_fallback);
    RUN_TEST(test_H_time_tzif_lookup_v1);
    RUN_TEST(test_H_time_zone_resolve_files);
    RUN_TEST(test_H_time_zone_helpers);
    return UNITY_END();
}
