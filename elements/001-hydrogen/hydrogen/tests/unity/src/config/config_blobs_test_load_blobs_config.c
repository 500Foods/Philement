/*
 * Unity Test File: load_blobs_config
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/config/config_blobs.h>

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "mock_logging.h"

static const char BLOBS_TEST_KEY_B64[] =
    "QUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUE=";

static bool load_raw(AppConfig *config, const char *raw);
static void assert_key_is_as(const unsigned char *key);
static void expect_lock_ok(const char *raw, int lease, int wait_ms);
static void expect_lock_bad(const char *raw, const char *message);

void test_load_blobs_config_null_config(void);
void test_load_blobs_config_null_root(void);
void test_load_blobs_config_missing_section(void);
void test_load_blobs_config_full_store(void);
void test_load_blobs_config_name_and_root_defaults(void);
void test_load_blobs_config_shared_root(void);
void test_load_blobs_config_bad_key(void);
void test_load_blobs_config_bad_name(void);
void test_load_blobs_config_relative_root(void);
void test_load_blobs_config_max_bytes_too_big(void);
void test_load_blobs_config_probe_above_max(void);
void test_load_blobs_config_bad_mode(void);
void test_load_blobs_config_env_key_redacted(void);
void test_load_blobs_config_duplicate_name(void);
void test_load_blobs_config_store_count_bounds(void);
void test_load_blobs_config_disabled_still_validates(void);
void test_load_blobs_config_malformed(void);
void test_load_blobs_config_root_slash(void);
void test_load_blobs_config_ceiling(void);
void test_blobs_validators(void);
void test_blobs_guards(void);
void test_cleanup_blobs_config_null(void);
void test_dump_blobs_config_null(void);
void test_blobs_config_apply_defaults_null(void);
void test_load_blobs_config_cell_lock(void);

void setUp(void) {
    mock_logging_reset_all();
}

void tearDown(void) {
    unsetenv("BLOB_TEST_KEY");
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

static void assert_key_is_as(const unsigned char *key) {
    unsigned char expected[BLOBS_KEY_LEN];

    memset(expected, 'A', sizeof(expected));
    TEST_ASSERT_EQUAL_MEMORY(expected, key, BLOBS_KEY_LEN);
}

static void expect_lock_ok(const char *raw, int lease, int wait_ms) {
    AppConfig config;

    TEST_ASSERT_TRUE(load_raw(&config, raw));
    TEST_ASSERT_EQUAL_INT(lease, config.blobs.CellLockLeaseSeconds);
    TEST_ASSERT_EQUAL_INT(wait_ms, config.blobs.CellLockWaitMs);
    TEST_ASSERT_TRUE(config.blobs.CellLockTimingsSet);
    cleanup_blobs_config(&config.blobs);
}

static void expect_lock_bad(const char *raw, const char *message) {
    AppConfig config;

    mock_logging_reset_all();
    TEST_ASSERT_FALSE(load_raw(&config, raw));
    TEST_ASSERT_TRUE(mock_logging_message_contains(message));
    TEST_ASSERT_FALSE(config.blobs.CellLockTimingsSet);
    TEST_ASSERT_EQUAL_INT(0, config.blobs.CellLockLeaseSeconds);
    TEST_ASSERT_EQUAL_INT(0, config.blobs.CellLockWaitMs);
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_null_config(void) {
    json_t *root = json_object();

    TEST_ASSERT_FALSE(load_blobs_config(root, NULL));
    json_decref(root);
}

void test_load_blobs_config_null_root(void) {
    AppConfig config = {0};

    TEST_ASSERT_TRUE(load_blobs_config(NULL, &config));
    TEST_ASSERT_FALSE(config.blobs.Enabled);
    TEST_ASSERT_EQUAL_INT(0, (int)config.blobs.StoreCount);
    dump_blobs_config(&config.blobs);
    TEST_ASSERT_TRUE(mock_logging_message_contains("Enabled: false"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("StoreCount: 0"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("*****"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_missing_section(void) {
    AppConfig config;

    TEST_ASSERT_TRUE(load_raw(&config, "{\"Server\":{\"ServerName\":\"h\"}}"));
    TEST_ASSERT_FALSE(config.blobs.Enabled);
    TEST_ASSERT_EQUAL_INT(0, (int)config.blobs.StoreCount);
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_full_store(void) {
    AppConfig config;
    char raw[1024];
    const BlobStoreConfig *store;

    snprintf(raw, sizeof(raw),
             "{\"Blobs\":{\"Enabled\":true,\"Stores\":[{"
             "\"Name\":\"mail\","
             "\"Root\":\"/srv/blob-archive\","
             "\"Key\":\"%s\","
             "\"MaxBytes\":1048576,"
             "\"ProbeMinBytes\":1048576,"
             "\"MinFreeBytes\":4096,"
             "\"MaxConcurrent\":2,"
             "\"TempMaxAgeHours\":12,"
             "\"DirMode\":\"2750\","
             "\"FileMode\":\"0640\","
             "\"WriteRoles\":\"mail-writer\","
             "\"AdminRoles\":\"mail-admin\""
             "}]}}",
             BLOBS_TEST_KEY_B64);
    TEST_ASSERT_TRUE(load_raw(&config, raw));
    TEST_ASSERT_TRUE(config.blobs.Enabled);
    TEST_ASSERT_EQUAL_INT(1, (int)config.blobs.StoreCount);
    store = &config.blobs.Stores[0];
    TEST_ASSERT_EQUAL_STRING("mail", store->Name);
    TEST_ASSERT_EQUAL_STRING("/srv/blob-archive", store->Root);
    TEST_ASSERT_TRUE(store->KeySet);
    assert_key_is_as(store->Key);
    TEST_ASSERT_EQUAL_INT(1048576, store->MaxBytes);
    TEST_ASSERT_EQUAL_INT(1048576, store->ProbeMinBytes);
    TEST_ASSERT_EQUAL_INT(4096, store->MinFreeBytes);
    TEST_ASSERT_EQUAL_INT(2, store->MaxConcurrent);
    TEST_ASSERT_EQUAL_INT(12, store->TempMaxAgeHours);
    TEST_ASSERT_EQUAL_INT(02750, (int)store->DirMode);
    TEST_ASSERT_EQUAL_INT(0640, (int)store->FileMode);
    TEST_ASSERT_EQUAL_STRING("mail-writer", store->WriteRoles);
    TEST_ASSERT_EQUAL_STRING("mail-admin", store->AdminRoles);

    dump_blobs_config(&config.blobs);
    TEST_ASSERT_EQUAL_STRING(SR_CONFIG_CURRENT, mock_logging_get_last_subsystem());
    TEST_ASSERT_TRUE(mock_logging_message_contains("Key: *****"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("DirMode: 2750"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("FileMode: 640"));
    TEST_ASSERT_FALSE(mock_logging_message_contains(BLOBS_TEST_KEY_B64));
    TEST_ASSERT_FALSE(mock_logging_message_contains("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_name_and_root_defaults(void) {
    AppConfig config;
    const BlobStoreConfig *store;

    TEST_ASSERT_TRUE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\","
        "\"Root\":\"/srv/blob-archive\","
        "\"WriteRoles\":\"\","
        "\"AdminRoles\":\"\""
        "}]}}"));
    TEST_ASSERT_FALSE(config.blobs.Enabled);
    TEST_ASSERT_EQUAL_INT(1, (int)config.blobs.StoreCount);
    store = &config.blobs.Stores[0];
    TEST_ASSERT_FALSE(store->KeySet);
    TEST_ASSERT_EQUAL_INT(BLOBS_DEFAULT_MAX_BYTES, store->MaxBytes);
    TEST_ASSERT_EQUAL_INT(BLOBS_DEFAULT_PROBE_MIN, store->ProbeMinBytes);
    TEST_ASSERT_EQUAL_INT(BLOBS_DEFAULT_MIN_FREE, store->MinFreeBytes);
    TEST_ASSERT_EQUAL_INT(BLOBS_DEFAULT_MAX_CONCURRENT, store->MaxConcurrent);
    TEST_ASSERT_EQUAL_INT(BLOBS_DEFAULT_TEMP_MAX_AGE_HOURS, store->TempMaxAgeHours);
    TEST_ASSERT_EQUAL_INT(02775, (int)store->DirMode);
    TEST_ASSERT_EQUAL_INT(0440, (int)store->FileMode);
    TEST_ASSERT_NULL(store->WriteRoles);
    TEST_ASSERT_NULL(store->AdminRoles);
    dump_blobs_config(&config.blobs);
    TEST_ASSERT_TRUE(mock_logging_message_contains("Key: (not set)"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("DirMode: 2775"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("FileMode: 440"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("*****"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_shared_root(void) {
    AppConfig config;

    TEST_ASSERT_TRUE(load_raw(&config,
        "{\"Blobs\":{\"Enabled\":true,\"Stores\":["
        "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\"},"
        "{\"Name\":\"argent\",\"Root\":\"/srv/blob-archive\"}"
        "]}}"));
    TEST_ASSERT_EQUAL_INT(2, (int)config.blobs.StoreCount);
    TEST_ASSERT_EQUAL_STRING("mail", config.blobs.Stores[0].Name);
    TEST_ASSERT_EQUAL_STRING("argent", config.blobs.Stores[1].Name);
    TEST_ASSERT_EQUAL_STRING("/srv/blob-archive", config.blobs.Stores[0].Root);
    TEST_ASSERT_EQUAL_STRING(config.blobs.Stores[0].Root, config.blobs.Stores[1].Root);
    TEST_ASSERT_FALSE(mock_logging_message_contains("mail and argent"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("share"));
    dump_blobs_config(&config.blobs);
    TEST_ASSERT_FALSE(mock_logging_message_contains("mail and argent"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("share"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_bad_key(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"QQ==\""
        "}]}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("Key must decode to 32 bytes"));

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":\"\""
        "}]}}"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"Key\":1"
        "}]}}"));
    unsetenv("BLOB_MISSING_KEY");
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\","
        "\"Key\":\"${env.BLOB_MISSING_KEY}\""
        "}]}}"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_bad_name(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{\"Name\":\"Mail\",\"Root\":\"/srv/blob-archive\"}]}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("name is invalid"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{\"Name\":\"\",\"Root\":\"/srv/blob-archive\"}]}}"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{\"Root\":\"/srv/blob-archive\"}]}}"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_relative_root(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{\"Name\":\"mail\",\"Root\":\"var/blobs\"}]}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("root must be an absolute path"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{\"Name\":\"mail\"}]}}"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_max_bytes_too_big(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"MaxBytes\":104857601"
        "}]}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("outside the allowed range"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"MaxBytes\":0"
        "}]}}"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_probe_above_max(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\","
        "\"MaxBytes\":1000,\"ProbeMinBytes\":1001"
        "}]}}"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_bad_mode(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"DirMode\":\"2778\""
        "}]}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("DirMode must be an octal mode"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"FileMode\":\"0888\""
        "}]}}"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\",\"DirMode\":2775"
        "}]}}"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_env_key_redacted(void) {
    AppConfig config;
    const char *raw =
        "{\"Blobs\":{\"Enabled\":true,\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\","
        "\"Key\":\"${env.BLOB_TEST_KEY}\""
        "}]}}";

    setenv("BLOB_TEST_KEY", BLOBS_TEST_KEY_B64, 1);
    TEST_ASSERT_TRUE(load_raw(&config, raw));
    TEST_ASSERT_TRUE(config.blobs.Stores[0].KeySet);
    assert_key_is_as(config.blobs.Stores[0].Key);
    TEST_ASSERT_FALSE(mock_logging_message_contains(BLOBS_TEST_KEY_B64));
    TEST_ASSERT_FALSE(mock_logging_message_contains("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"));

    dump_blobs_config(&config.blobs);
    TEST_ASSERT_EQUAL_STRING(SR_CONFIG_CURRENT, mock_logging_get_last_subsystem());
    TEST_ASSERT_TRUE(mock_logging_message_contains("*****"));
    TEST_ASSERT_FALSE(mock_logging_message_contains(BLOBS_TEST_KEY_B64));
    TEST_ASSERT_FALSE(mock_logging_message_contains("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"));
    cleanup_blobs_config(&config.blobs);
    unsetenv("BLOB_TEST_KEY");
}

void test_load_blobs_config_duplicate_name(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":["
        "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\"},"
        "{\"Name\":\"mail\",\"Root\":\"/srv/blob-archive-b\"}"
        "]}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("listed more than once"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("\"mail\""));
    TEST_ASSERT_FALSE(mock_logging_message_contains("argent"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_store_count_bounds(void) {
    AppConfig config;
    int count;

    for (count = BLOBS_MAX_STORES; count <= BLOBS_MAX_STORES + 1; count++) {
        json_t *root = json_object();
        json_t *blobs = json_object();
        json_t *stores = json_array();

        TEST_ASSERT_NOT_NULL(root);
        TEST_ASSERT_NOT_NULL(blobs);
        TEST_ASSERT_NOT_NULL(stores);
        for (int i = 0; i < count; i++) {
            json_t *store = json_object();
            char name[8];

            snprintf(name, sizeof(name), "s%d", i);
            TEST_ASSERT_NOT_NULL(store);
            json_object_set_new(store, "Name", json_string(name));
            json_object_set_new(store, "Root", json_string("/srv/blob-archive"));
            json_array_append_new(stores, store);
        }
        json_object_set_new(blobs, "Enabled", json_false());
        json_object_set_new(blobs, "Stores", stores);
        json_object_set_new(root, "Blobs", blobs);
        memset(&config, 0, sizeof(config));
        if (count == BLOBS_MAX_STORES) {
            TEST_ASSERT_TRUE(load_blobs_config(root, &config));
            TEST_ASSERT_EQUAL_INT(BLOBS_MAX_STORES, (int)config.blobs.StoreCount);
            TEST_ASSERT_FALSE(config.blobs.Enabled);
        } else {
            TEST_ASSERT_FALSE(load_blobs_config(root, &config));
            TEST_ASSERT_TRUE(mock_logging_message_contains("the maximum is"));
        }
        json_decref(root);
        cleanup_blobs_config(&config.blobs);
    }
}

void test_load_blobs_config_disabled_still_validates(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Enabled\":false,\"Stores\":["
        "{\"Name\":\"Mail\",\"Root\":\"/srv/blob-archive\"}"
        "]}}"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_malformed(void) {
    AppConfig config;

    TEST_ASSERT_FALSE(load_raw(&config, "{\"Blobs\":[]}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("Blobs section must be an object"));
    TEST_ASSERT_FALSE(load_raw(&config, "{\"Blobs\":{\"Stores\":{}}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("Blobs.Stores must be an array"));
    TEST_ASSERT_FALSE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[\"mail\"]}}"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("Stores[0] must be an object"));
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_root_slash(void) {
    AppConfig config;

    TEST_ASSERT_TRUE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{\"Name\":\"mail\",\"Root\":\"/\"}]}}"));
    TEST_ASSERT_EQUAL_STRING("/", config.blobs.Stores[0].Root);
    cleanup_blobs_config(&config.blobs);
}

void test_load_blobs_config_ceiling(void) {
    AppConfig config;

    TEST_ASSERT_TRUE(load_raw(&config,
        "{\"Blobs\":{\"Stores\":[{"
        "\"Name\":\"mail\",\"Root\":\"/srv/blob-archive\","
        "\"MaxBytes\":104857600,\"ProbeMinBytes\":104857600,"
        "\"MinFreeBytes\":0,\"MaxConcurrent\":64,\"TempMaxAgeHours\":168"
        "}]}}"));
    TEST_ASSERT_EQUAL_INT(BLOBS_MAX_BYTES_CEILING, config.blobs.Stores[0].MaxBytes);
    TEST_ASSERT_EQUAL_INT(BLOBS_MAX_BYTES_CEILING, config.blobs.Stores[0].ProbeMinBytes);
    TEST_ASSERT_EQUAL_INT(0, config.blobs.Stores[0].MinFreeBytes);
    TEST_ASSERT_EQUAL_INT(64, config.blobs.Stores[0].MaxConcurrent);
    TEST_ASSERT_EQUAL_INT(168, config.blobs.Stores[0].TempMaxAgeHours);
    cleanup_blobs_config(&config.blobs);
}

void test_blobs_validators(void) {
    BlobStoreConfig store;
    mode_t mode = 0;
    unsigned char key[BLOBS_KEY_LEN];
    char long_name[BLOBS_NAME_MAX + 2];

    TEST_ASSERT_FALSE(blobs_store_name_ok(NULL));
    TEST_ASSERT_FALSE(blobs_store_name_ok(""));
    TEST_ASSERT_FALSE(blobs_store_name_ok("Mail"));
    TEST_ASSERT_FALSE(blobs_store_name_ok("has space"));
    TEST_ASSERT_TRUE(blobs_store_name_ok("a"));
    TEST_ASSERT_TRUE(blobs_store_name_ok("argent_2026-pack"));
    memset(long_name, 'a', BLOBS_NAME_MAX);
    long_name[BLOBS_NAME_MAX] = '\0';
    TEST_ASSERT_TRUE(blobs_store_name_ok(long_name));
    long_name[BLOBS_NAME_MAX] = 'b';
    long_name[BLOBS_NAME_MAX + 1] = '\0';
    TEST_ASSERT_FALSE(blobs_store_name_ok(long_name));

    TEST_ASSERT_FALSE(blobs_store_root_ok(NULL));
    TEST_ASSERT_FALSE(blobs_store_root_ok(""));
    TEST_ASSERT_FALSE(blobs_store_root_ok("srv/blob"));
    TEST_ASSERT_TRUE(blobs_store_root_ok("/"));
    TEST_ASSERT_TRUE(blobs_store_root_ok("/srv/blob-archive"));

    TEST_ASSERT_FALSE(blobs_parse_mode(NULL, &mode));
    TEST_ASSERT_FALSE(blobs_parse_mode("2775", NULL));
    TEST_ASSERT_FALSE(blobs_parse_mode("", &mode));
    TEST_ASSERT_FALSE(blobs_parse_mode("2778", &mode));
    TEST_ASSERT_FALSE(blobs_parse_mode("10000", &mode));
    TEST_ASSERT_TRUE(blobs_parse_mode("2775", &mode));
    TEST_ASSERT_EQUAL_INT(02775, (int)mode);
    TEST_ASSERT_TRUE(blobs_parse_mode("0440", &mode));
    TEST_ASSERT_EQUAL_INT(0440, (int)mode);
    TEST_ASSERT_TRUE(blobs_parse_mode("0", &mode));
    TEST_ASSERT_EQUAL_INT(0, (int)mode);

    TEST_ASSERT_FALSE(blobs_decode_key(NULL, key, sizeof(key)));
    TEST_ASSERT_FALSE(blobs_decode_key(BLOBS_TEST_KEY_B64, NULL, sizeof(key)));
    TEST_ASSERT_FALSE(blobs_decode_key(BLOBS_TEST_KEY_B64, key, 16));
    TEST_ASSERT_FALSE(blobs_decode_key("", key, sizeof(key)));
    TEST_ASSERT_FALSE(blobs_decode_key("QQ==", key, sizeof(key)));
    TEST_ASSERT_TRUE(blobs_decode_key(BLOBS_TEST_KEY_B64, key, sizeof(key)));
    assert_key_is_as(key);

    TEST_ASSERT_FALSE(blobs_store_limits_ok(NULL));
    memset(&store, 0, sizeof(store));
    store.MaxBytes = BLOBS_DEFAULT_MAX_BYTES;
    store.ProbeMinBytes = BLOBS_DEFAULT_PROBE_MIN;
    store.MinFreeBytes = BLOBS_DEFAULT_MIN_FREE;
    store.MaxConcurrent = BLOBS_DEFAULT_MAX_CONCURRENT;
    store.TempMaxAgeHours = BLOBS_DEFAULT_TEMP_MAX_AGE_HOURS;
    TEST_ASSERT_TRUE(blobs_store_limits_ok(&store));
    store.MaxBytes = 0;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.MaxBytes = BLOBS_MAX_BYTES_CEILING + 1;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.MaxBytes = BLOBS_DEFAULT_MAX_BYTES;
    store.ProbeMinBytes = -1;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.ProbeMinBytes = store.MaxBytes + 1;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.ProbeMinBytes = store.MaxBytes;
    TEST_ASSERT_TRUE(blobs_store_limits_ok(&store));
    store.ProbeMinBytes = BLOBS_DEFAULT_PROBE_MIN;
    store.MinFreeBytes = -1;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.MinFreeBytes = 0;
    TEST_ASSERT_TRUE(blobs_store_limits_ok(&store));
    store.MaxConcurrent = 0;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.MaxConcurrent = BLOBS_MAX_CONCURRENT + 1;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.MaxConcurrent = 1;
    store.TempMaxAgeHours = 0;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.TempMaxAgeHours = BLOBS_MAX_TEMP_AGE_HOURS + 1;
    TEST_ASSERT_FALSE(blobs_store_limits_ok(&store));
    store.TempMaxAgeHours = 1;
    TEST_ASSERT_TRUE(blobs_store_limits_ok(&store));
}

void test_blobs_guards(void) {
    BlobsConfig blobs = {0};
    json_t *element = json_object();
    BlobStoreConfig store = {0};

    TEST_ASSERT_NOT_NULL(element);
    blobs_config_apply_defaults(&blobs);
    TEST_ASSERT_FALSE(blobs_load_one(NULL, NULL, 0));
    TEST_ASSERT_FALSE(blobs_load_one(element, &blobs, BLOBS_MAX_STORES));
    TEST_ASSERT_FALSE(blobs_take_mode(NULL, NULL, NULL, NULL, NULL));
    TEST_ASSERT_FALSE(blobs_take_key(NULL, NULL, NULL));
    json_object_set_new(element, "Key", json_string("QQ=="));
    TEST_ASSERT_FALSE(blobs_take_key(element, "QQ==", &store));
    blobs_blank_role(NULL);
    blobs_blank_role(&store.Name);
    TEST_ASSERT_TRUE(blobs_release_scratch(NULL, NULL, NULL, true));
    cleanup_blobs_config(&blobs);
    json_decref(element);
}

void test_cleanup_blobs_config_null(void) {
    cleanup_blobs_config(NULL);
}

void test_dump_blobs_config_null(void) {
    dump_blobs_config(NULL);
}

void test_blobs_config_apply_defaults_null(void) {
    blobs_config_apply_defaults(NULL);
}

void test_load_blobs_config_cell_lock(void) {
    AppConfig config;
    const char *lease_err =
        "Blobs.CellLockLeaseSeconds must be an integer from 5 to 3600";
    const char *wait_err =
        "Blobs.CellLockWaitMs must be an integer from 0 to 60000";

    memset(&config, 0, sizeof(config));
    TEST_ASSERT_TRUE(load_blobs_config(NULL, &config));
    TEST_ASSERT_EQUAL_INT(BLOB_CONFIG_CELL_LEASE_DEFAULT, config.blobs.CellLockLeaseSeconds);
    TEST_ASSERT_EQUAL_INT(BLOB_CONFIG_CELL_WAIT_DEFAULT_MS, config.blobs.CellLockWaitMs);
    TEST_ASSERT_TRUE(config.blobs.CellLockTimingsSet);
    TEST_ASSERT_TRUE(mock_logging_message_contains(
        "Blobs cell lock: lease 30 s, wait 2000 ms"));
    mock_logging_reset_all();
    dump_blobs_config(&config.blobs);
    TEST_ASSERT_TRUE(mock_logging_message_contains("CellLockLeaseSeconds: 30"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("CellLockWaitMs: 2000"));
    cleanup_blobs_config(&config.blobs);

    expect_lock_ok("{}", 30, 2000);
    expect_lock_ok("{\"Blobs\":{}}", 30, 2000);
    expect_lock_ok(
        "{\"Blobs\":{\"Enabled\":false,\"CellLockLeaseSeconds\":60,\"CellLockWaitMs\":250}}",
        60, 250);
    expect_lock_ok("{\"Blobs\":{\"CellLockLeaseSeconds\":5,\"CellLockWaitMs\":0}}", 5, 0);
    expect_lock_ok(
        "{\"Blobs\":{\"CellLockLeaseSeconds\":3600,\"CellLockWaitMs\":60000}}", 3600, 60000);

    expect_lock_bad("{\"Blobs\":{\"CellLockLeaseSeconds\":4}}", lease_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockLeaseSeconds\":3601}}", lease_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockLeaseSeconds\":-1}}", lease_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockLeaseSeconds\":\"30\"}}", lease_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockLeaseSeconds\":30.5}}", lease_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockLeaseSeconds\":false}}", lease_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockLeaseSeconds\":null}}", lease_err);

    expect_lock_bad("{\"Blobs\":{\"CellLockWaitMs\":-1}}", wait_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockWaitMs\":60001}}", wait_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockWaitMs\":4294967296}}", wait_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockWaitMs\":\"2000\"}}", wait_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockWaitMs\":1.5}}", wait_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockWaitMs\":true}}", wait_err);
    expect_lock_bad("{\"Blobs\":{\"CellLockWaitMs\":null}}", wait_err);

    expect_lock_ok("{}", 30, 2000);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_load_blobs_config_null_config);
    RUN_TEST(test_load_blobs_config_null_root);
    RUN_TEST(test_load_blobs_config_missing_section);
    RUN_TEST(test_load_blobs_config_full_store);
    RUN_TEST(test_load_blobs_config_name_and_root_defaults);
    RUN_TEST(test_load_blobs_config_shared_root);
    RUN_TEST(test_load_blobs_config_bad_key);
    RUN_TEST(test_load_blobs_config_bad_name);
    RUN_TEST(test_load_blobs_config_relative_root);
    RUN_TEST(test_load_blobs_config_max_bytes_too_big);
    RUN_TEST(test_load_blobs_config_probe_above_max);
    RUN_TEST(test_load_blobs_config_bad_mode);
    RUN_TEST(test_load_blobs_config_env_key_redacted);
    RUN_TEST(test_load_blobs_config_duplicate_name);
    RUN_TEST(test_load_blobs_config_store_count_bounds);
    RUN_TEST(test_load_blobs_config_disabled_still_validates);
    RUN_TEST(test_load_blobs_config_malformed);
    RUN_TEST(test_load_blobs_config_root_slash);
    RUN_TEST(test_load_blobs_config_ceiling);
    RUN_TEST(test_blobs_validators);
    RUN_TEST(test_blobs_guards);
    RUN_TEST(test_cleanup_blobs_config_null);
    RUN_TEST(test_dump_blobs_config_null);
    RUN_TEST(test_blobs_config_apply_defaults_null);
    RUN_TEST(test_load_blobs_config_cell_lock);
    return UNITY_END();
}
