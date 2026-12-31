/*
 * Unity Test File: Blobs.Stores[].SignedUploads
 *
 * Omitted SignedUploads stays off. A bad key, an enabled store with no
 * key, and a database replay ref of 0 fail the load.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/config/config_blobs.h>

#include <stdio.h>
#include <string.h>

#include "mock_logging.h"

static const char k_key[] = "QUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUE=";

static bool load_raw(AppConfig *config, const char *raw);
static bool load_store(AppConfig *config, const char *body);

static void test_signed_defaults(void);
static void test_signed_bad_key(void);
static void test_signed_enabled_without_key(void);
static void test_signed_database_ref_required(void);
static void test_signed_allow_list_rejected(void);
static void test_signed_good_config(void);
static void test_signed_max_bytes_cap(void);
static void test_signed_mime_helpers(void);

void setUp(void) {
    mock_logging_reset_all();
}

void tearDown(void) {
}

static bool load_raw(AppConfig *config, const char *raw) {
    json_t *root;
    bool ok;

    memset(config, 0, sizeof(*config));
    root = json_loads(raw, 0, NULL);
    TEST_ASSERT_NOT_NULL(root);
    ok = load_blobs_config(root, config);
    json_decref(root);
    return ok;
}

static bool load_store(AppConfig *config, const char *body) {
    char raw[8192];

    TEST_ASSERT_TRUE(snprintf(raw, sizeof(raw),
                              "{\"Blobs\":{\"Enabled\":true,\"Stores\":[%s]}}",
                              body) > 0);
    return load_raw(config, raw);
}

static void test_signed_defaults(void) {
    AppConfig config;
    char body[256];
    const BlobSignedUploadsConfig *su;

    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\"}", k_key);
    TEST_ASSERT_TRUE(load_store(&config, body));
    su = &config.blobs.Stores[0].SignedUploads;
    TEST_ASSERT_FALSE(su->Enabled);
    TEST_ASSERT_FALSE(su->SigningKeySet);
    TEST_ASSERT_EQUAL_INT(300, su->DefaultTTLSeconds);
    TEST_ASSERT_EQUAL_INT(900, su->MaxTTLSeconds);
    TEST_ASSERT_EQUAL_INT(0, su->MaxBytes);
    TEST_ASSERT_TRUE(su->SingleUse);
    TEST_ASSERT_EQUAL_INT(0, (int)su->AllowedContentTypeCount);
    TEST_ASSERT_EQUAL_STRING("memory", su->ReplayStore);
    TEST_ASSERT_EQUAL_INT(0, su->ReplayQueryRefClaim);
    TEST_ASSERT_EQUAL_INT(60, su->RateLimitPerMinute);
    blobs_dump_signed(&config.blobs.Stores[0]);
    cleanup_blobs_config(&config.blobs);
}

static void test_signed_bad_key(void) {
    AppConfig config;
    char body[320];

    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\","
             "\"SignedUploads\":{\"SigningKey\":\"nope\"}}",
             k_key);
    TEST_ASSERT_FALSE(load_store(&config, body));
}

static void test_signed_enabled_without_key(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_store(&config,
                                 "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\","
                                 "\"SignedUploads\":{\"Enabled\":true}}"));
}

static void test_signed_database_ref_required(void) {
    AppConfig config;
    char body[320];

    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\","
             "\"SignedUploads\":{\"ReplayStore\":\"database\"}}",
             k_key);
    TEST_ASSERT_FALSE(load_store(&config, body));
}

static void test_signed_allow_list_rejected(void) {
    AppConfig config;
    char types[2048];
    char body[4096];
    size_t used = 0;
    int i;

    types[0] = '\0';
    for (i = 0; i < 17; i++) {
        int wrote = snprintf(types + used, sizeof(types) - used, "%s\"image/x%02d\"",
                             i == 0 ? "" : ",", i);

        TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(types) - used);
        used += (size_t)wrote;
    }
    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\","
             "\"SignedUploads\":{\"AllowedContentTypes\":[%s]}}",
             k_key, types);
    TEST_ASSERT_FALSE(load_store(&config, body));

    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\","
             "\"SignedUploads\":{\"AllowedContentTypes\":[\"not a type\"]}}",
             k_key);
    TEST_ASSERT_FALSE(load_store(&config, body));
}

static void test_signed_good_config(void) {
    AppConfig config;
    char body[1024];
    const BlobSignedUploadsConfig *su;

    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\","
             "\"MaxBytes\":4096,\"ProbeMinBytes\":8,"
             "\"SignedUploads\":{\"Enabled\":true,\"SigningKey\":\"%s\","
             "\"DefaultTTLSeconds\":60,\"MaxTTLSeconds\":120,\"MaxBytes\":1024,"
             "\"SingleUse\":false,\"ReplayStore\":\"database\","
             "\"ReplayQueryRefClaim\":209,\"RateLimitPerMinute\":0,"
             "\"AllowedContentTypes\":[\"image/jpeg\",\"application/pdf\"]}}",
             k_key, k_key);
    TEST_ASSERT_TRUE(load_store(&config, body));
    su = &config.blobs.Stores[0].SignedUploads;
    TEST_ASSERT_TRUE(su->Enabled);
    TEST_ASSERT_TRUE(su->SigningKeySet);
    TEST_ASSERT_EQUAL_INT(60, su->DefaultTTLSeconds);
    TEST_ASSERT_EQUAL_INT(120, su->MaxTTLSeconds);
    TEST_ASSERT_EQUAL_INT(1024, su->MaxBytes);
    TEST_ASSERT_FALSE(su->SingleUse);
    TEST_ASSERT_EQUAL_STRING("database", su->ReplayStore);
    TEST_ASSERT_EQUAL_INT(209, su->ReplayQueryRefClaim);
    TEST_ASSERT_EQUAL_INT(0, su->RateLimitPerMinute);
    TEST_ASSERT_EQUAL_INT(2, (int)su->AllowedContentTypeCount);
    TEST_ASSERT_EQUAL_STRING("image/jpeg", su->AllowedContentTypes[0]);
    TEST_ASSERT_EQUAL_STRING("application/pdf", su->AllowedContentTypes[1]);
    TEST_ASSERT_TRUE(blobs_signed_type_allowed(su, "image/jpeg"));
    TEST_ASSERT_FALSE(blobs_signed_type_allowed(su, "text/html"));
    cleanup_blobs_config(&config.blobs);
}

static void test_signed_max_bytes_cap(void) {
    AppConfig config;
    char body[512];

    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\","
             "\"MaxBytes\":100,\"ProbeMinBytes\":8,"
             "\"SignedUploads\":{\"MaxBytes\":200}}",
             k_key);
    TEST_ASSERT_FALSE(load_store(&config, body));
    snprintf(body, sizeof(body),
             "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"%s\","
             "\"SignedUploads\":{\"RateLimitPerMinute\":-1}}",
             k_key);
    TEST_ASSERT_FALSE(load_store(&config, body));
}

static void test_signed_mime_helpers(void) {
    TEST_ASSERT_TRUE(blobs_signed_mime_ok("image/jpeg"));
    TEST_ASSERT_TRUE(blobs_signed_mime_ok("application/pdf"));
    TEST_ASSERT_FALSE(blobs_signed_mime_ok("Image/JPEG"));
    TEST_ASSERT_FALSE(blobs_signed_mime_ok("noslash"));
    TEST_ASSERT_FALSE(blobs_signed_mime_ok(""));
    TEST_ASSERT_FALSE(blobs_signed_mime_ok(NULL));
    TEST_ASSERT_TRUE(blobs_signed_type_allowed(NULL, "image/jpeg"));
    blobs_signed_cleanup(NULL);
    blobs_dump_signed(NULL);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_signed_defaults);
    RUN_TEST(test_signed_bad_key);
    RUN_TEST(test_signed_enabled_without_key);
    RUN_TEST(test_signed_database_ref_required);
    RUN_TEST(test_signed_allow_list_rejected);
    RUN_TEST(test_signed_good_config);
    RUN_TEST(test_signed_max_bytes_cap);
    RUN_TEST(test_signed_mime_helpers);
    return UNITY_END();
}
