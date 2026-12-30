/*
 * Unity Test File: OIDC RP HOD1 round trip
 *
 * Covers oidc_rp_crypto_seal and oidc_rp_crypto_open from
 * src/api/auth/oidc_rp/oidc_rp_crypto.c.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/auth/oidc_rp/oidc_rp_crypto.h>

#include <string.h>

static void test_seal_open_round_trip(void);
static void test_open_rejects_tamper(void);
static void test_open_rejects_wrong_purpose(void);
static void test_open_rejects_wrong_provider(void);
static void test_open_rejects_wrong_hash(void);
static void test_open_rejects_other_key(void);
static void test_open_failure_clears_outputs(void);
static void test_seal_rejects_oversized_aad(void);

static void fill_key(unsigned char key[OIDC_RP_CRYPTO_KEY_LEN], unsigned char byte) {
    memset(key, byte, OIDC_RP_CRYPTO_KEY_LEN);
}

void setUp(void) {
}

void tearDown(void) {
}

static void test_seal_open_round_trip(void) {
    unsigned char key[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *sealed = NULL;
    unsigned char *plain = NULL;
    size_t sealed_len = 0;
    size_t plain_len = 0;
    const char *text = "{\"nonce\":\"n1\",\"pkce_verifier\":\"v1\"}";

    fill_key(key, 0xab);
    TEST_ASSERT_TRUE(oidc_rp_crypto_seal(key, "state", "500passwords",
                                         "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
                                         (const unsigned char *)text, strlen(text),
                                         &sealed, &sealed_len));
    TEST_ASSERT_NOT_NULL(sealed);
    TEST_ASSERT_TRUE(sealed_len >= (size_t)OIDC_RP_CRYPTO_OVERHEAD + strlen(text));
    TEST_ASSERT_EQUAL_MEMORY(OIDC_RP_CRYPTO_MAGIC, sealed, OIDC_RP_CRYPTO_MAGIC_LEN);

    TEST_ASSERT_TRUE(oidc_rp_crypto_open(key, "state", "500passwords",
                                         "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
                                         sealed, sealed_len, &plain, &plain_len));
    TEST_ASSERT_NOT_NULL(plain);
    TEST_ASSERT_EQUAL_size_t(strlen(text), plain_len);
    TEST_ASSERT_EQUAL_STRING(text, (const char *)plain);
    free(plain);
    free(sealed);
    explicit_bzero(key, sizeof(key));
}

static void test_open_rejects_tamper(void) {
    unsigned char key[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *sealed = NULL;
    unsigned char *plain = (unsigned char *)0x1;
    size_t sealed_len = 0;
    size_t plain_len = 99;
    const char *text = "payload";

    fill_key(key, 0x11);
    TEST_ASSERT_TRUE(oidc_rp_crypto_seal(key, "state", "p", "h",
                                         (const unsigned char *)text, strlen(text),
                                         &sealed, &sealed_len));
    sealed[OIDC_RP_CRYPTO_HEADER_LEN] ^= 0x01u;
    TEST_ASSERT_FALSE(oidc_rp_crypto_open(key, "state", "p", "h",
                                          sealed, sealed_len, &plain, &plain_len));
    TEST_ASSERT_NULL(plain);
    TEST_ASSERT_EQUAL_size_t(0, plain_len);
    free(sealed);
    explicit_bzero(key, sizeof(key));
}

static void test_open_rejects_wrong_purpose(void) {
    unsigned char key[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *sealed = NULL;
    unsigned char *plain = NULL;
    size_t sealed_len = 0;
    size_t plain_len = 1;

    fill_key(key, 0x22);
    TEST_ASSERT_TRUE(oidc_rp_crypto_seal(key, "state", "p", "h",
                                         (const unsigned char *)"abc", 3,
                                         &sealed, &sealed_len));
    TEST_ASSERT_FALSE(oidc_rp_crypto_open(key, "handoff", "p", "h",
                                          sealed, sealed_len, &plain, &plain_len));
    TEST_ASSERT_NULL(plain);
    TEST_ASSERT_EQUAL_size_t(0, plain_len);
    free(sealed);
    explicit_bzero(key, sizeof(key));
}

static void test_open_rejects_wrong_provider(void) {
    unsigned char key[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *sealed = NULL;
    unsigned char *plain = NULL;
    size_t sealed_len = 0;
    size_t plain_len = 1;

    fill_key(key, 0x33);
    TEST_ASSERT_TRUE(oidc_rp_crypto_seal(key, "handoff", "500passwords", "h",
                                         (const unsigned char *)"abc", 3,
                                         &sealed, &sealed_len));
    TEST_ASSERT_FALSE(oidc_rp_crypto_open(key, "handoff", "other", "h",
                                          sealed, sealed_len, &plain, &plain_len));
    TEST_ASSERT_NULL(plain);
    free(sealed);
    explicit_bzero(key, sizeof(key));
}

static void test_open_rejects_wrong_hash(void) {
    unsigned char key[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *sealed = NULL;
    unsigned char *plain = NULL;
    size_t sealed_len = 0;
    size_t plain_len = 1;

    fill_key(key, 0x44);
    TEST_ASSERT_TRUE(oidc_rp_crypto_seal(key, "state", "p", "hash-a",
                                         (const unsigned char *)"abc", 3,
                                         &sealed, &sealed_len));
    TEST_ASSERT_FALSE(oidc_rp_crypto_open(key, "state", "p", "hash-b",
                                          sealed, sealed_len, &plain, &plain_len));
    TEST_ASSERT_NULL(plain);
    free(sealed);
    explicit_bzero(key, sizeof(key));
}

static void test_open_rejects_other_key(void) {
    unsigned char key_a[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char key_b[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *sealed = NULL;
    unsigned char *plain = NULL;
    size_t sealed_len = 0;
    size_t plain_len = 1;

    fill_key(key_a, 0x55);
    fill_key(key_b, 0x66);
    TEST_ASSERT_TRUE(oidc_rp_crypto_seal(key_a, "state", "p", "h",
                                         (const unsigned char *)"abc", 3,
                                         &sealed, &sealed_len));
    TEST_ASSERT_FALSE(oidc_rp_crypto_open(key_b, "state", "p", "h",
                                          sealed, sealed_len, &plain, &plain_len));
    TEST_ASSERT_NULL(plain);
    TEST_ASSERT_EQUAL_size_t(0, plain_len);
    free(sealed);
    explicit_bzero(key_a, sizeof(key_a));
    explicit_bzero(key_b, sizeof(key_b));
}

static void test_open_failure_clears_outputs(void) {
    unsigned char key[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *plain = (unsigned char *)0x1;
    size_t plain_len = 4;
    unsigned char short_in[4] = {0};

    fill_key(key, 0x77);
    TEST_ASSERT_FALSE(oidc_rp_crypto_open(key, "state", "p", "h",
                                          short_in, sizeof(short_in), &plain, &plain_len));
    TEST_ASSERT_NULL(plain);
    TEST_ASSERT_EQUAL_size_t(0, plain_len);
    TEST_ASSERT_FALSE(oidc_rp_crypto_seal(NULL, "state", "p", "h",
                                          (const unsigned char *)"a", 1, &plain, &plain_len));
    explicit_bzero(key, sizeof(key));
}

static void test_seal_rejects_oversized_aad(void) {
    unsigned char key[OIDC_RP_CRYPTO_KEY_LEN];
    unsigned char *sealed = (unsigned char *)0x1;
    size_t sealed_len = 3;
    char provider[500];

    memset(provider, 'p', sizeof(provider) - 1u);
    provider[sizeof(provider) - 1u] = '\0';
    fill_key(key, 0x88);
    TEST_ASSERT_FALSE(oidc_rp_crypto_seal(key, "state", provider,
                                          "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
                                          (const unsigned char *)"abc", 3,
                                          &sealed, &sealed_len));
    TEST_ASSERT_NULL(sealed);
    explicit_bzero(key, sizeof(key));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_seal_open_round_trip);
    RUN_TEST(test_open_rejects_tamper);
    RUN_TEST(test_open_rejects_wrong_purpose);
    RUN_TEST(test_open_rejects_wrong_provider);
    RUN_TEST(test_open_rejects_wrong_hash);
    RUN_TEST(test_open_rejects_other_key);
    RUN_TEST(test_open_failure_clears_outputs);
    RUN_TEST(test_seal_rejects_oversized_aad);
    return UNITY_END();
}
