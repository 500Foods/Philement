/*
 * Unity Test File: cors_policy_check_url
 *
 * Literals and reserved names only. A name that would be resolved is not
 * used here, because that would call getaddrinfo.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <src/api/cors/cors_policy.h>

void test_check_url_allows_public_literals(void);
void test_check_url_allows_public_ipv6(void);
void test_check_url_blocks_private_literals(void);
void test_check_url_blocks_names(void);
void test_check_url_rejects_bad_urls(void);
void test_check_url_missing(void);

static void assert_pin(const char *url, const char *pin, int port) {
    CorsTarget target;
    CorsPolicyStatus status = cors_policy_check_url(url, &target);

    TEST_ASSERT_EQUAL_INT(CORS_POLICY_OK, status);
    TEST_ASSERT_EQUAL_STRING(pin, target.pin);
    TEST_ASSERT_EQUAL_INT(port, target.port);
    TEST_ASSERT_NOT_EQUAL(0, target.host[0]);
}

static void assert_blocked(const char *url) {
    CorsTarget target;

    memset(&target, 0x5a, sizeof(target));
    TEST_ASSERT_EQUAL_INT(CORS_POLICY_BLOCKED, cors_policy_check_url(url, &target));
    TEST_ASSERT_EQUAL_STRING("", target.pin);
}

static void assert_bad(const char *url) {
    CorsTarget target;

    memset(&target, 0x5a, sizeof(target));
    TEST_ASSERT_EQUAL_INT(CORS_POLICY_BAD_URL, cors_policy_check_url(url, &target));
    TEST_ASSERT_EQUAL_STRING("", target.pin);
}

void setUp(void) {
}

void tearDown(void) {
}

void test_check_url_allows_public_literals(void) {
    assert_pin("https://8.8.8.8/x", "8.8.8.8", 443);
    assert_pin("https://1.1.1.1/", "1.1.1.1", 443);
    assert_pin("https://9.9.9.9/a?b=1", "9.9.9.9", 443);
    assert_pin("HTTPS://1.1.1.1/x", "1.1.1.1", 443);
    assert_pin("https://8.8.8.8:443/x", "8.8.8.8", 443);
    assert_pin("https://8.8.8.8:8443/x", "8.8.8.8", 8443);
    assert_pin("https://172.15.0.1/", "172.15.0.1", 443);
    assert_pin("https://172.32.0.1/", "172.32.0.1", 443);
    assert_pin("https://11.0.0.1/", "11.0.0.1", 443);
}

void test_check_url_allows_public_ipv6(void) {
    CorsTarget target;

    assert_pin("https://[2001:4860:4860::8888]/", "2001:4860:4860::8888", 443);
    TEST_ASSERT_EQUAL_INT(CORS_POLICY_OK,
                          cors_policy_check_url("https://[2002:808:808::]/", &target));
    TEST_ASSERT_EQUAL_STRING("2002:808:808::", target.pin);
    TEST_ASSERT_TRUE(target.pin_is_ipv6);
    TEST_ASSERT_TRUE(target.host_is_ipv6);
}

void test_check_url_blocks_private_literals(void) {
    assert_blocked("https://127.0.0.1/");
    assert_blocked("https://127.255.255.255/");
    assert_blocked("https://10.0.0.1/");
    assert_blocked("https://10.255.255.255/");
    assert_blocked("https://169.254.169.254/");
    assert_blocked("https://0.1.2.3/");
    assert_blocked("https://100.64.0.1/");
    assert_blocked("https://100.100.100.200/");
    assert_blocked("https://172.16.0.1/");
    assert_blocked("https://172.31.255.255/");
    assert_blocked("https://192.168.0.1/");
    assert_blocked("https://224.0.0.1/");
    assert_blocked("https://255.255.255.255/");
    assert_blocked("https://192.0.2.1/");
    assert_blocked("https://198.51.100.1/");
    assert_blocked("https://203.0.113.5/");
    assert_blocked("https://198.18.0.1/");
    assert_blocked("https://[::1]/");
    assert_blocked("https://[::]/");
    assert_blocked("https://[::ffff:8.8.8.8]/");
    assert_blocked("https://[fe80::1]/");
    assert_blocked("https://[fd00::1]/");
    assert_blocked("https://[2001:db8::1]/");
    assert_blocked("https://[2002:7f00:1::]/");
    assert_blocked("https://[2002:a00:1::]/");
}

void test_check_url_blocks_names(void) {
    assert_blocked("https://localhost/");
    assert_blocked("https://LocalHost/");
    assert_blocked("https://localhost.localdomain/");
    assert_blocked("https://metadata.google.internal/");
    assert_blocked("https://printer.local/");
    assert_blocked("https://db.internal/");
    assert_blocked("https://nas.lan/");
    assert_blocked("https://foo.home.arpa/");
}

void test_check_url_rejects_bad_urls(void) {
    char long_url[CORS_PROXY_URL_MAX + 8];
    size_t i;

    assert_bad("http://8.8.8.8/");
    assert_bad("file:///etc/passwd");
    assert_bad("https://user:pass@8.8.8.8/");
    assert_bad("https://0177.0.0.1/");
    assert_bad("https://127.0.0.01/");
    assert_bad("https://2130706433/");
    assert_bad("https://0x7f000001/");
    assert_bad("https://8.8.8.8%2eexample.com/");
    assert_bad("https://");
    assert_bad("https:///");
    assert_bad("https://[]/");
    assert_bad("https://8.8.8.8:0/");
    assert_bad("https://8.8.8.8:65536/");
    assert_bad("https://8.8.8.8:0443/");

    memcpy(long_url, "https://8.8.8.8/", 16);
    for (i = 16; i < CORS_PROXY_URL_MAX + 1; i++) {
        long_url[i] = 'a';
    }
    long_url[CORS_PROXY_URL_MAX + 1] = '\0';
    assert_bad(long_url);
}

void test_check_url_missing(void) {
    CorsTarget target;

    memset(&target, 0x5a, sizeof(target));
    TEST_ASSERT_EQUAL_INT(CORS_POLICY_MISSING, cors_policy_check_url(NULL, &target));
    TEST_ASSERT_EQUAL_STRING("", target.host);
    TEST_ASSERT_EQUAL_INT(CORS_POLICY_MISSING, cors_policy_check_url("", &target));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_check_url_allows_public_literals);
    RUN_TEST(test_check_url_allows_public_ipv6);
    RUN_TEST(test_check_url_blocks_private_literals);
    RUN_TEST(test_check_url_blocks_names);
    RUN_TEST(test_check_url_rejects_bad_urls);
    RUN_TEST(test_check_url_missing);
    return UNITY_END();
}
