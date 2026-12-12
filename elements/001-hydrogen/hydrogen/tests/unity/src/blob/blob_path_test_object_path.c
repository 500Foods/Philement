/*
 * Unity Test File: blob_object_path
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <string.h>

static void fill_id(char *id, char h0, char h1, char h2, char h3, char rest);
static void test_blob_object_path_layout(void);
static void test_blob_id_ok_rejects_bad_text(void);
static void test_blob_temp_quarantine_unlock_paths(void);
static void test_blob_plaintext_id_matches_bytes(void);

void setUp(void) {
}

void tearDown(void) {
}

static void fill_id(char *id, char h0, char h1, char h2, char h3, char rest) {
    memcpy(id, "sha256:", 7);
    id[7] = h0;
    id[8] = h1;
    id[9] = h2;
    id[10] = h3;
    for (int i = 0; i < 60; i++) {
        id[11 + i] = rest;
    }
    id[BLOB_ID_TEXT_LEN] = '\0';
}

static void test_blob_object_path_layout(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    const char *file;

    fill_id(id, 'a', 'a', 'b', 'b', 'c');
    TEST_ASSERT_TRUE(blob_id_ok(id));
    TEST_ASSERT_TRUE(blob_object_path("/srv/blob-archive/", id, path, sizeof(path)));
    {
        char expect[PATH_MAX];
        int prefix;

        prefix = snprintf(expect, sizeof(expect), "/srv/blob-archive/sha256/aa/bb/");
        TEST_ASSERT_TRUE(prefix > 0);
        memset(expect + prefix, 'c', 60);
        expect[prefix + 60] = '\0';
        TEST_ASSERT_EQUAL_STRING(expect, path);
    }
    file = strrchr(path, '/');
    TEST_ASSERT_NOT_NULL(file);
    TEST_ASSERT_EQUAL_INT(60, (int)strlen(file + 1));
    TEST_ASSERT_TRUE(strncmp(file + 1, "aa", 2) != 0);
    TEST_ASSERT_TRUE(blob_object_path("/", id, path, sizeof(path)));
    {
        char expect[PATH_MAX];
        int prefix;

        prefix = snprintf(expect, sizeof(expect), "/sha256/aa/bb/");
        TEST_ASSERT_TRUE(prefix > 0);
        memset(expect + prefix, 'c', 60);
        expect[prefix + 60] = '\0';
        TEST_ASSERT_EQUAL_STRING(expect, path);
    }
    TEST_ASSERT_FALSE(blob_object_path("/tmp", id, path, 8));
    TEST_ASSERT_FALSE(blob_object_path("relative", id, path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_object_path(NULL, id, path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_join(NULL, 8, "/tmp", "sha256"));
    TEST_ASSERT_FALSE(blob_join(path, sizeof(path), "/tmp", "/sha256"));
    TEST_ASSERT_FALSE(blob_join(path, sizeof(path), "/tmp", ""));
}

static void test_blob_id_ok_rejects_bad_text(void) {
    char id[BLOB_ID_TEXT_LEN + 1];

    fill_id(id, 'a', 'a', 'b', 'b', 'c');
    id[20] = 'G';
    TEST_ASSERT_FALSE(blob_id_ok(id));
    TEST_ASSERT_FALSE(blob_object_path("/tmp", id, id, sizeof(id)));
    fill_id(id, 'A', 'a', 'b', 'b', 'c');
    TEST_ASSERT_FALSE(blob_id_ok(id));
    TEST_ASSERT_FALSE(blob_id_ok("sha256:abcd"));
    TEST_ASSERT_FALSE(blob_id_ok(NULL));
    TEST_ASSERT_FALSE(blob_id_ok(""));
}

static void test_blob_temp_quarantine_unlock_paths(void) {
    char path[PATH_MAX];

    TEST_ASSERT_TRUE(blob_uuid_ok("abcdef01-2345-6789-abcd-ef0123456789"));
    TEST_ASSERT_FALSE(blob_uuid_ok("../etc"));
    TEST_ASSERT_FALSE(blob_uuid_ok("a/b"));
    TEST_ASSERT_FALSE(blob_uuid_ok(""));
    TEST_ASSERT_FALSE(blob_uuid_ok(NULL));
    TEST_ASSERT_TRUE(blob_temp_path("/srv/blob/", "abcdef", path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("/srv/blob/tmp/abcdef.part", path);
    TEST_ASSERT_TRUE(blob_quarantine_path("/srv/blob", "abcdef", path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("/srv/blob/quarantine/abcdef", path);
    TEST_ASSERT_TRUE(blob_unlock_path("/srv/blob", path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("/srv/blob/.blob-unlock", path);
    TEST_ASSERT_FALSE(blob_temp_path("/srv/blob", "../x", path, sizeof(path)));
    TEST_ASSERT_FALSE(blob_unlock_path("srv", path, sizeof(path)));
}

static void test_blob_plaintext_id_matches_bytes(void) {
    const unsigned char plain[] = "accounts";
    char id[BLOB_ID_TEXT_LEN + 1];
    char again[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_TRUE(blob_plaintext_id(plain, sizeof(plain) - 1, id, sizeof(id)));
    TEST_ASSERT_TRUE(blob_id_ok(id));
    TEST_ASSERT_TRUE(blob_plaintext_id(plain, sizeof(plain) - 1, again, sizeof(again)));
    TEST_ASSERT_EQUAL_STRING(id, again);
    TEST_ASSERT_TRUE(blob_plaintext_id(NULL, 0, id, sizeof(id)));
    TEST_ASSERT_FALSE(blob_plaintext_id(NULL, 1, id, sizeof(id)));
    TEST_ASSERT_FALSE(blob_plaintext_id(plain, sizeof(plain) - 1, id, 8));
    TEST_ASSERT_FALSE(blob_plaintext_id(plain, (size_t)BLOBS_MAX_BYTES_CEILING + 1, id, sizeof(id)));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_object_path_layout);
    RUN_TEST(test_blob_id_ok_rejects_bad_text);
    RUN_TEST(test_blob_temp_quarantine_unlock_paths);
    RUN_TEST(test_blob_plaintext_id_matches_bytes);
    return UNITY_END();
}
