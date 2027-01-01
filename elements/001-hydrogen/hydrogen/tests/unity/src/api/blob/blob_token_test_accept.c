/*
 * Unity Test File: blob token, path, and role checks
 *
 * The signed text is the store, the sha256 id, the byte length, and the
 * expiry, one field per line. The header value is the expiry, a dot, and
 * the base64url HMAC. These tests do not open a socket.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/blob/blob_api.h>

#include <stdio.h>
#include <string.h>

static char g_hex[BLOB_ID_HEX_LEN + 1];
static char g_id[BLOB_ID_TEXT_LEN + 1];

static void test_canonical_round_trip(void);
static void test_token_rejects(void);
static void test_roles(void);
static void test_parse_and_method(void);
static void test_read_probe(void);
static void test_content_length_and_reason(void);

void setUp(void) {
    size_t i;

    for (i = 0; i < BLOB_ID_HEX_LEN; i++) {
        g_hex[i] = 'a';
    }
    g_hex[BLOB_ID_HEX_LEN] = '\0';
    snprintf(g_id, sizeof(g_id), "%s%s", BLOB_ID_PREFIX, g_hex);
}

void tearDown(void) {
}

static void test_canonical_round_trip(void) {
    char message[256];
    char expect[256];
    char token[BLOB_API_TOKEN_MAX];
    const char *dot;
    size_t newlines = 0;
    size_t i;

    TEST_ASSERT_TRUE(blob_api_canonical("mail", g_id, 8, 1700000900, message, sizeof(message)));
    snprintf(expect, sizeof(expect), "mail\n%s\n8\n1700000900", g_id);
    TEST_ASSERT_EQUAL_STRING(expect, message);
    for (i = 0; message[i] != '\0'; i++) {
        if (message[i] == '\n') {
            newlines++;
        }
    }
    TEST_ASSERT_EQUAL_INT(3, (int)newlines);
    TEST_ASSERT_TRUE(message[strlen(message) - 1] != '\n');

    TEST_ASSERT_FALSE(blob_api_canonical("mail", g_id, 0, 1700000900, message, sizeof(message)));
    TEST_ASSERT_FALSE(blob_api_canonical("", g_id, 8, 1700000900, message, sizeof(message)));
    TEST_ASSERT_FALSE(blob_api_canonical("mail", "sha256:nope", 8, 1700000900, message, sizeof(message)));

    TEST_ASSERT_TRUE(blob_api_token_sign("blob-test-secret", "mail", g_id, 8, 1700000900,
                                        token, sizeof(token)));
    dot = strchr(token, '.');
    TEST_ASSERT_NOT_NULL(dot);
    TEST_ASSERT_EQUAL_INT(0, strncmp(token, "1700000900.", 11));
    TEST_ASSERT_NULL(strchr(dot + 1, '.'));
    TEST_ASSERT_TRUE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, token, 1700000000));
    TEST_ASSERT_FALSE(blob_api_token_sign(NULL, "mail", g_id, 8, 1700000900, token, sizeof(token)));
    TEST_ASSERT_FALSE(blob_api_token_sign("blob-test-secret", "mail", g_id, 8, 1700000900, token, 4));
}

static void test_token_rejects(void) {
    char token[BLOB_API_TOKEN_MAX];
    char bad[BLOB_API_TOKEN_MAX + 4];
    char other_id[BLOB_ID_TEXT_LEN + 1];
    size_t n;

    TEST_ASSERT_TRUE(blob_api_token_sign("blob-test-secret", "mail", g_id, 8, 1700000900,
                                        token, sizeof(token)));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, token, 1700000900));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, token, 1700000901));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, token, 0));
    TEST_ASSERT_FALSE(blob_api_token_accept("other-secret", "mail", g_id, 8, token, 1700000000));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "other", g_id, 8, token, 1700000000));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 9, token, 1700000000));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, NULL, 1700000000));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, "", 1700000000));

    memcpy(other_id, g_id, sizeof(other_id));
    other_id[BLOB_ID_TEXT_LEN - 1] = 'b';
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", other_id, 8, token, 1700000000));

    n = strlen(token);
    memcpy(bad, token, n + 1);
    bad[n - 1] = (char)(bad[n - 1] ^ 1);
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, bad, 1700000000));

    bad[0] = '0';
    memcpy(bad + 1, token, n + 1);
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, bad, 1700000000));
    bad[0] = '+';
    memcpy(bad + 1, token, n + 1);
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, bad, 1700000000));
    memcpy(bad, token, n);
    bad[n] = '.';
    bad[n + 1] = 'x';
    bad[n + 2] = '\0';
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, bad, 1700000000));
    TEST_ASSERT_FALSE(blob_api_token_accept("blob-test-secret", "mail", g_id, 8, "1700000900", 1700000000));
}

static void test_roles(void) {
    char big[80];

    TEST_ASSERT_TRUE(blob_api_whole_token("1", "1"));
    TEST_ASSERT_TRUE(blob_api_whole_token("1,2", "1"));
    TEST_ASSERT_TRUE(blob_api_whole_token("11,1", "1"));
    TEST_ASSERT_TRUE(blob_api_whole_token("1, 2", "2"));
    TEST_ASSERT_FALSE(blob_api_whole_token("11", "1"));
    TEST_ASSERT_FALSE(blob_api_whole_token("11,21", "1"));
    TEST_ASSERT_FALSE(blob_api_whole_token("mail-writer-extra", "mail-writer"));
    TEST_ASSERT_FALSE(blob_api_whole_token(NULL, "1"));
    TEST_ASSERT_FALSE(blob_api_whole_token("1", ""));

    TEST_ASSERT_TRUE(blob_api_role_listed("1", "1"));
    TEST_ASSERT_TRUE(blob_api_role_listed("1,2", "2"));
    TEST_ASSERT_TRUE(blob_api_role_listed("mail-writer", "0,mail-writer"));
    TEST_ASSERT_FALSE(blob_api_role_listed("1", "11"));
    TEST_ASSERT_FALSE(blob_api_role_listed("1", "11,21"));
    TEST_ASSERT_FALSE(blob_api_role_listed("", "1"));
    TEST_ASSERT_FALSE(blob_api_role_listed(NULL, "1"));
    TEST_ASSERT_FALSE(blob_api_role_listed("1", NULL));
    TEST_ASSERT_FALSE(blob_api_role_listed("1", ""));

    memset(big, 'a', 63);
    big[63] = '\0';
    TEST_ASSERT_TRUE(blob_api_role_listed(big, big));
    memset(big, 'b', 64);
    big[64] = '\0';
    TEST_ASSERT_FALSE(blob_api_role_listed(big, big));
}

static void test_parse_and_method(void) {
    char path[160];
    BlobApiRoute route;
    BlobsConfig blobs;
    size_t index = 9;
    char upper[BLOB_ID_HEX_LEN + 1];
    char store_name[] = "mail";

    memset(&route, 0, sizeof(route));
    TEST_ASSERT_TRUE(blob_api_parse("blob/mail/probe", &route));
    TEST_ASSERT_EQUAL_INT(BLOB_API_PROBE, route.kind);
    TEST_ASSERT_EQUAL_STRING("mail", route.store);
    TEST_ASSERT_TRUE(blob_api_is_probe_path("blob/mail/probe"));

    TEST_ASSERT_TRUE(blob_api_parse("blob/mail/reconcile", &route));
    TEST_ASSERT_EQUAL_INT(BLOB_API_RECONCILE, route.kind);
    TEST_ASSERT_EQUAL_STRING("mail", route.store);
    TEST_ASSERT_EQUAL_STRING("", route.id);
    TEST_ASSERT_FALSE(blob_api_is_probe_path("blob/mail/reconcile"));
    TEST_ASSERT_FALSE(blob_api_parse("blob/mail/reconcile/extra", &route));

    snprintf(path, sizeof(path), "blob/mail/%s", g_hex);
    TEST_ASSERT_TRUE(blob_api_parse(path, &route));
    TEST_ASSERT_EQUAL_INT(BLOB_API_OBJECT, route.kind);
    TEST_ASSERT_EQUAL_STRING(g_id, route.id);
    TEST_ASSERT_FALSE(blob_api_is_probe_path(path));
    snprintf(path, sizeof(path), "/api/blob/mail/%s", g_hex);
    TEST_ASSERT_TRUE(blob_api_object_put_url(path, "/api"));
    TEST_ASSERT_TRUE(blob_api_object_put_url(path, "/api/"));
    TEST_ASSERT_FALSE(blob_api_object_put_url("/api/conduit/auth_queries", "/api"));
    TEST_ASSERT_FALSE(blob_api_object_put_url("/api/blob/mail/probe", "/api"));
    TEST_ASSERT_FALSE(blob_api_object_put_url("/api/blob/upload/v1.token", "/api"));
    TEST_ASSERT_FALSE(blob_api_object_put_url(NULL, "/api"));
    TEST_ASSERT_FALSE(blob_api_object_put_url(path, NULL));
    TEST_ASSERT_FALSE(blob_api_object_put_url(path, ""));
    TEST_ASSERT_EQUAL_STRING("blob/mail/probe", blob_api_path_after_prefix("/api/blob/mail/probe", "/api"));
    TEST_ASSERT_NULL(blob_api_path_after_prefix("/other/blob/mail/probe", "/api"));
    TEST_ASSERT_NULL(blob_api_path_after_prefix(NULL, "/api"));
    TEST_ASSERT_TRUE(blob_api_signed_put_url("/api/blob/upload/v1.token", "/api"));
    TEST_ASSERT_TRUE(blob_api_signed_put_url("/api/blob/upload/v1.token", "/api/"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url(path, "/api"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url("/api/blob/mail/probe", "/api"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url("/api/blob/mail/usage", "/api"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url("/api/blob/upload/v1.token/extra", "/api"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url("/api/blob/upload/not-a-token", "/api"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url("/api/conduit/auth_queries", "/api"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url(NULL, "/api"));
    TEST_ASSERT_FALSE(blob_api_signed_put_url("/api/blob/upload/v1.token", NULL));
    TEST_ASSERT_FALSE(blob_api_signed_put_url("/api/blob/upload/v1.token", ""));

    snprintf(path, sizeof(path), "blob/mail/%s/info", g_hex);
    TEST_ASSERT_TRUE(blob_api_parse(path, &route));
    TEST_ASSERT_EQUAL_INT(BLOB_API_INFO, route.kind);
    TEST_ASSERT_EQUAL_STRING(g_id, route.id);

    memcpy(upper, g_hex, sizeof(upper));
    upper[0] = 'A';
    snprintf(path, sizeof(path), "blob/mail/%s", upper);
    TEST_ASSERT_FALSE(blob_api_parse(path, &route));
    snprintf(path, sizeof(path), "blob/mail/%s/extra", g_hex);
    TEST_ASSERT_FALSE(blob_api_parse(path, &route));
    TEST_ASSERT_FALSE(blob_api_parse("blob/mail", &route));
    TEST_ASSERT_FALSE(blob_api_parse("blob/Mail/probe", &route));
    TEST_ASSERT_FALSE(blob_api_parse("blob/mail/probe/extra", &route));
    TEST_ASSERT_FALSE(blob_api_parse(NULL, &route));
    TEST_ASSERT_FALSE(blob_api_parse("blob/mail/probe", NULL));
    TEST_ASSERT_FALSE(blob_api_is_probe_path(NULL));
    TEST_ASSERT_FALSE(blob_api_is_probe_path("blob/mail"));

    TEST_ASSERT_TRUE(blob_api_method_ok(BLOB_API_PROBE, "POST"));
    TEST_ASSERT_FALSE(blob_api_method_ok(BLOB_API_PROBE, "GET"));
    TEST_ASSERT_TRUE(blob_api_method_ok(BLOB_API_RECONCILE, "POST"));
    TEST_ASSERT_FALSE(blob_api_method_ok(BLOB_API_RECONCILE, "GET"));
    TEST_ASSERT_FALSE(blob_api_method_ok(BLOB_API_RECONCILE, "PUT"));
    TEST_ASSERT_TRUE(blob_api_method_ok(BLOB_API_OBJECT, "GET"));
    TEST_ASSERT_TRUE(blob_api_method_ok(BLOB_API_OBJECT, "PUT"));
    TEST_ASSERT_FALSE(blob_api_method_ok(BLOB_API_OBJECT, "POST"));
    TEST_ASSERT_TRUE(blob_api_method_ok(BLOB_API_INFO, "GET"));
    TEST_ASSERT_FALSE(blob_api_method_ok(BLOB_API_INFO, "PUT"));
    TEST_ASSERT_FALSE(blob_api_method_ok(BLOB_API_NONE, "GET"));
    TEST_ASSERT_FALSE(blob_api_method_ok(BLOB_API_PROBE, NULL));

    memset(&blobs, 0, sizeof(blobs));
    blobs.StoreCount = 1;
    blobs.Stores[0].Name = store_name;
    TEST_ASSERT_TRUE(blob_api_find_store(&blobs, "mail", &index));
    TEST_ASSERT_EQUAL_INT(0, (int)index);
    TEST_ASSERT_FALSE(blob_api_find_store(&blobs, "other", &index));
    TEST_ASSERT_FALSE(blob_api_find_store(NULL, "mail", &index));
    TEST_ASSERT_FALSE(blob_api_find_store(&blobs, NULL, &index));
    TEST_ASSERT_FALSE(blob_api_find_store(&blobs, "mail", NULL));

    TEST_ASSERT_TRUE(blob_api_hex64(g_hex));
    TEST_ASSERT_FALSE(blob_api_hex64(upper));
    TEST_ASSERT_FALSE(blob_api_hex64("abc"));
    TEST_ASSERT_FALSE(blob_api_hex64(NULL));
}

static void test_read_probe(void) {
    char body[128];
    char id[BLOB_ID_TEXT_LEN + 1];
    int byte_len = 0;
    const unsigned char scratch[4] = {1, 2, 3, 4};

    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":8}", g_id);
    TEST_ASSERT_TRUE(blob_api_read_probe((const unsigned char *)body, strlen(body),
                                        id, sizeof(id), &byte_len));
    TEST_ASSERT_EQUAL_STRING(g_id, id);
    TEST_ASSERT_EQUAL_INT(8, byte_len);

    snprintf(body, sizeof(body), "{\"Hash\":\"%s\",\"byte_len\":8}", g_id);
    TEST_ASSERT_FALSE(blob_api_read_probe((const unsigned char *)body, strlen(body),
                                         id, sizeof(id), &byte_len));
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":0}", g_id);
    TEST_ASSERT_FALSE(blob_api_read_probe((const unsigned char *)body, strlen(body),
                                         id, sizeof(id), &byte_len));
    snprintf(body, sizeof(body), "{\"hash\":\"sha256:nope\",\"byte_len\":8}");
    TEST_ASSERT_FALSE(blob_api_read_probe((const unsigned char *)body, strlen(body),
                                         id, sizeof(id), &byte_len));
    TEST_ASSERT_FALSE(blob_api_read_probe((const unsigned char *)"{", 1, id, sizeof(id), &byte_len));
    TEST_ASSERT_FALSE(blob_api_read_probe(NULL, 0, id, sizeof(id), &byte_len));
    TEST_ASSERT_FALSE(blob_api_read_probe(scratch, 65537, id, sizeof(id), &byte_len));
    TEST_ASSERT_FALSE(blob_api_read_probe((const unsigned char *)body, strlen(body), NULL, 8, &byte_len));
}

static void test_content_length_and_reason(void) {
    long long n = -1;

    TEST_ASSERT_TRUE(blob_api_content_length("8", &n));
    TEST_ASSERT_EQUAL_INT(8, (int)n);
    TEST_ASSERT_TRUE(blob_api_content_length("0", &n));
    TEST_ASSERT_EQUAL_INT(0, (int)n);
    TEST_ASSERT_FALSE(blob_api_content_length("-1", &n));
    TEST_ASSERT_FALSE(blob_api_content_length("12abc", &n));
    TEST_ASSERT_FALSE(blob_api_content_length("", &n));
    TEST_ASSERT_FALSE(blob_api_content_length(NULL, &n));
    TEST_ASSERT_FALSE(blob_api_content_length("1", NULL));

    TEST_ASSERT_EQUAL_STRING("bad request", blob_api_reason(MHD_HTTP_BAD_REQUEST));
    TEST_ASSERT_EQUAL_STRING("unauthorized", blob_api_reason(MHD_HTTP_UNAUTHORIZED));
    TEST_ASSERT_EQUAL_STRING("forbidden", blob_api_reason(MHD_HTTP_FORBIDDEN));
    TEST_ASSERT_EQUAL_STRING("not found", blob_api_reason(MHD_HTTP_NOT_FOUND));
    TEST_ASSERT_EQUAL_STRING("method", blob_api_reason(MHD_HTTP_METHOD_NOT_ALLOWED));
    TEST_ASSERT_EQUAL_STRING("conflict", blob_api_reason(MHD_HTTP_CONFLICT));
    TEST_ASSERT_EQUAL_STRING("too large", blob_api_reason(MHD_HTTP_CONTENT_TOO_LARGE));
    TEST_ASSERT_EQUAL_STRING("insufficient storage", blob_api_reason(MHD_HTTP_INSUFFICIENT_STORAGE));
    TEST_ASSERT_EQUAL_STRING("unavailable", blob_api_reason(MHD_HTTP_SERVICE_UNAVAILABLE));
    TEST_ASSERT_EQUAL_STRING("error", blob_api_reason(200));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_canonical_round_trip);
    RUN_TEST(test_token_rejects);
    RUN_TEST(test_roles);
    RUN_TEST(test_parse_and_method);
    RUN_TEST(test_read_probe);
    RUN_TEST(test_content_length_and_reason);
    return UNITY_END();
}
