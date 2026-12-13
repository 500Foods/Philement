/*
 * Unity Test File: blob put, probe, and get
 *
 * The seam records that the object file exists before register runs. A second put leaves one file. A get with no row does not open the file. Repository tests live in blob_core_test_repo.c.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "blob_core_test_support.h"

static const char k_pdf[] = "%PDF-1.4\nhi\n";
static const char k_text[] = "accounts\n";
static const char k_other[] = "other-file\n";
static char g_root_relative[] = "relative";
static int g_mute_seen;

static int count_regular(const char *path) {
    DIR *dir = opendir(path);
    int count = 0;

    if (!dir) {
        return 0;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        char child[PATH_MAX];
        struct stat st;

        if (!ent) {
            break;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        if (!blob_join(child, sizeof(child), path, ent->d_name)) {
            continue;
        }
        if (lstat(child, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            count += count_regular(child);
        } else if (S_ISREG(st.st_mode)) {
            count++;
        }
    }
    closedir(dir);
    return count;
}

static int count_symlinks(const char *path) {
    DIR *dir = opendir(path);
    int count = 0;

    if (!dir) {
        return 0;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        char child[PATH_MAX];
        struct stat st;

        if (!ent) {
            break;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        if (!blob_join(child, sizeof(child), path, ent->d_name)) {
            continue;
        }
        if (lstat(child, &st) == 0 && S_ISLNK(st.st_mode)) {
            count++;
        }
    }
    closedir(dir);
    return count;
}

static int tree_files(const char *rel) {
    char path[PATH_MAX];

    if (!blob_join(path, sizeof(path), g_root, rel)) {
        return -1;
    }
    return count_regular(path);
}

static BlobStatus put_mem(MemBody *mem, const char *expected) {
    BlobReader reader;

    reader.read = mem_read;
    reader.user = mem;
    return blob_put(0, &g_store, "acuranzo", expected, &reader, &g_result);
}

static BlobStatus put_data(const void *data, size_t len, size_t chunk, const char *expected) {
    MemBody mem;

    mem_set(&mem, data, len, chunk);
    return put_mem(&mem, expected);
}

static void flip_last(const char *path) {
    struct stat st;
    unsigned char *buf = NULL;
    int fd;

    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_TRUE(st.st_size > 0);
    TEST_ASSERT_TRUE(blob_read_exact(path, (size_t)st.st_size, &buf));
    buf[st.st_size - 1] ^= 0xff;
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0600));
    fd = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT((int)st.st_size, (int)write(fd, buf, (size_t)st.st_size));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0440));
    free(buf);
}

static void plant_row(const char *id_key, const char *id, const char *len_key, int byte_len, bool as_string, const char *type_key, const char *type) {
    json_t *row = json_object();

    set_rows(json_array());
    TEST_ASSERT_NOT_NULL(row);
    TEST_ASSERT_NOT_NULL(g_rows);
    json_object_set_new(row, id_key, json_string(id));
    if (as_string) {
        char digits[16];
        int n = snprintf(digits, sizeof(digits), "%d", byte_len);

        TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof(digits));
        json_object_set_new(row, len_key, json_string(digits));
    } else {
        json_object_set_new(row, len_key, json_integer(byte_len));
    }
    json_object_set_new(row, type_key, json_string(type));
    json_array_append_new(g_rows, row);
}

static bool mute_execute(const char *database, int query_ref, const char *params_json, blob_repo_callback_fn callback, void *user_data) {
    BlobRepoCapture *cap = user_data;

    g_mute_seen = (database ? 1 : 0) + query_ref + (params_json ? 1 : 0) +
                  (callback ? 1 : 0) + (cap ? 1 : 0);
    if (cap) {
        cap->called = false;
    }
    return false;
}

static void test_blob_put_publishes_before_register(void);
static void test_blob_put_duplicate_keeps_one_file(void);
static void test_blob_put_insert_failure_then_retry(void);
static void test_blob_put_duplicate_status(void);
static void test_blob_put_oversize_and_exact(void);
static void test_blob_put_empty_and_read_error(void);
static void test_blob_put_expected_id(void);
static void test_blob_put_refuses_before_io(void);
static void test_blob_put_down_store(void);
static void test_blob_put_low_space(void);
static void test_blob_put_floor_equal_and_real_space(void);
static void test_blob_put_busy(void);
static void test_blob_put_conflict_skips_register(void);
static void test_blob_get_missing_row(void);
static void test_blob_get_returns_plaintext(void);
static void test_blob_get_returns_stored_type(void);
static void test_blob_get_poison_keeps_file(void);
static void test_blob_get_bad_rows(void);
static void test_blob_probe_miss_token(void);
static void test_blob_probe_writer_registers(void);
static void test_blob_probe_reader_skips_register(void);
static void test_blob_probe_writer_needs_database(void);
static void test_blob_probe_poison_quarantines(void);
static void test_blob_probe_conflict_and_symlink(void);
static void test_blob_probe_ignores_free_space(void);
static void test_blob_probe_refuses(void);
static void test_blob_get_while_slot_held(void);
static void test_blob_load_and_register_edges(void);

void setUp(void) {
    blob_fixture_setup();
}

void tearDown(void) {
    blob_fixture_teardown();
}

static void test_blob_put_publishes_before_register(void) {
    char path[PATH_MAX];
    struct stat st;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          put_data(k_pdf, sizeof(k_pdf) - 1, 3, NULL));
    TEST_ASSERT_TRUE(g_result.created);
    TEST_ASSERT_EQUAL_STRING("application/pdf", g_result.content_type);
    TEST_ASSERT_EQUAL_STRING("mail", g_result.store);
    TEST_ASSERT_EQUAL_INT((int)(sizeof(k_pdf) - 1), g_result.byte_len);
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_calls[0].query_ref);
    TEST_ASSERT_TRUE(g_calls[0].file_existed);
    TEST_ASSERT_EQUAL_INT(1, g_calls[0].affected);
    TEST_ASSERT_EQUAL_STRING("acuranzo", g_calls[0].database);
    TEST_ASSERT_EQUAL_STRING(g_result.id, g_calls[0].id);
    TEST_ASSERT_EQUAL_STRING("application/pdf", g_calls[0].content_type);
    TEST_ASSERT_TRUE(object_of(g_result.id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(1, (int)st.st_nlink);
    TEST_ASSERT_EQUAL_INT(0440, (int)(st.st_mode & 07777));
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
    TEST_ASSERT_EQUAL_INT(0, tree_files("tmp"));
}

static void test_blob_put_duplicate_keeps_one_file(void) {
    char path[PATH_MAX];
    struct stat st;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 4, NULL));
    TEST_ASSERT_TRUE(g_result.created);
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 4, NULL));
    TEST_ASSERT_FALSE(g_result.created);
    TEST_ASSERT_EQUAL_STRING("text/plain", g_result.content_type);
    TEST_ASSERT_EQUAL_INT(2, g_call_count);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_calls[1].query_ref);
    TEST_ASSERT_TRUE(g_calls[1].file_existed);
    TEST_ASSERT_EQUAL_INT(0, g_calls[1].affected);
    TEST_ASSERT_TRUE(object_of(g_result.id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(1, (int)st.st_nlink);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
    TEST_ASSERT_EQUAL_INT(0, tree_files("tmp"));
}

static void test_blob_put_insert_failure_then_retry(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    struct stat st;

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    g_fail_left = 1;
    g_created_left = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, put_data(k_text, sizeof(k_text) - 1, 3, NULL));
    TEST_ASSERT_FALSE(g_result.created);
    TEST_ASSERT_EQUAL_STRING(id, g_result.id);
    TEST_ASSERT_EQUAL_STRING("text/plain", g_result.content_type);
    TEST_ASSERT_TRUE(object_of(id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 3, NULL));
    TEST_ASSERT_FALSE(g_result.created);
    TEST_ASSERT_EQUAL_INT(2, g_call_count);
    TEST_ASSERT_EQUAL_INT(-1, g_calls[0].affected);
    TEST_ASSERT_EQUAL_INT(0, g_calls[1].affected);
    TEST_ASSERT_TRUE(g_calls[0].file_existed);
    TEST_ASSERT_TRUE(g_calls[1].file_existed);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
}

static void test_blob_put_duplicate_status(void) {
    g_duplicate = true;
    g_created_left = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    TEST_ASSERT_FALSE(g_result.created);
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
    TEST_ASSERT_TRUE(g_calls[0].file_existed);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
}

static void test_blob_put_oversize_and_exact(void) {
    const char over[] = "abcde";
    const char exact[] = "abcd";

    g_store.MaxBytes = 4;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_TOO_LARGE, put_data(over, sizeof(over) - 1, 2, NULL));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(exact, sizeof(exact) - 1, 1, NULL));
    TEST_ASSERT_TRUE(g_result.created);
    TEST_ASSERT_EQUAL_INT(4, g_result.byte_len);
    TEST_ASSERT_EQUAL_STRING("text/plain", g_result.content_type);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
}

static void test_blob_put_empty_and_read_error(void) {
    MemBody mem;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, put_data(k_text, 0, 1, NULL));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
    mem_set(&mem, k_text, sizeof(k_text) - 1, 1);
    mem.fail_at = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, put_mem(&mem, NULL));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
}

static void test_blob_put_expected_id(void) {
    char pdf_id[BLOB_ID_TEXT_LEN + 1];
    char other_id[BLOB_ID_TEXT_LEN + 1];

    id_of(k_pdf, sizeof(k_pdf) - 1, pdf_id, sizeof(pdf_id));
    id_of(k_other, sizeof(k_other) - 1, other_id, sizeof(other_id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, put_data(k_pdf, sizeof(k_pdf) - 1, 3, other_id));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_pdf, sizeof(k_pdf) - 1, 3, pdf_id));
    TEST_ASSERT_TRUE(g_result.created);
    TEST_ASSERT_EQUAL_STRING(pdf_id, g_result.id);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
}

static void test_blob_put_refuses_before_io(void) {
    MemBody mem;
    BlobReader reader;
    char saved_root_mark;

    mem_set(&mem, k_text, sizeof(k_text) - 1, 2);
    reader.read = mem_read;
    reader.user = &mem;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, &g_store, "acuranzo", NULL, &reader, NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, NULL, "acuranzo", NULL, &reader, &g_result));
    g_store.Root = g_root_relative;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.Root = g_root;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, &g_store, "", NULL, &reader, &g_result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, &g_store, "acuranzo", NULL, NULL, &g_result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, &g_store, "acuranzo", "sha256:zz", &reader, &g_result));
    g_store.MaxBytes = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.MaxBytes = BLOBS_MAX_BYTES_CEILING + 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.MaxBytes = 1024 * 1024;
    g_store.KeySet = false;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.KeySet = true;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN, blob_put(3, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.MaxConcurrent = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.MaxConcurrent = 4;
    saved_root_mark = mem.off == 0 ? 1 : 0;
    TEST_ASSERT_EQUAL_INT(1, saved_root_mark);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
}

static void test_blob_put_down_store(void) {
    BlobsConfig config;
    MemBody mem;
    BlobReader reader;

    memset(&config, 0, sizeof(config));
    config.Enabled = false;
    config.StoreCount = 1;
    config.Stores[0] = g_store;
    blob_stores_open(&config);
    TEST_ASSERT_FALSE(blob_store_is_ready(0));
    mem_set(&mem, k_text, sizeof(k_text) - 1, 2);
    reader.read = mem_read;
    reader.user = &mem;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    TEST_ASSERT_EQUAL_INT(0, (int)mem.off);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_blob_put_low_space(void) {
    MemBody mem;

    blob_set_free_space_fn(fake_free);
    g_store.MinFreeBytes = 100;
    g_free_bytes = 50;
    mem_set(&mem, k_text, sizeof(k_text) - 1, 2);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_LOW_SPACE, put_mem(&mem, NULL));
    TEST_ASSERT_EQUAL_INT(0, (int)mem.off);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
    g_free_bytes = -1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, put_mem(&mem, NULL));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_blob_put_floor_equal_and_real_space(void) {
    blob_set_free_space_fn(fake_free);
    g_store.MinFreeBytes = 100;
    g_free_bytes = 100;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 3, NULL));
    TEST_ASSERT_TRUE(g_result.created);
    blob_result_free(&g_result);
    blob_set_free_space_fn(NULL);
    g_created_left = 1;
    g_store.MinFreeBytes = 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_other, sizeof(k_other) - 1, 3, NULL));
    TEST_ASSERT_TRUE(g_result.created);
    TEST_ASSERT_EQUAL_INT(2, tree_files("sha256"));
}

static void test_blob_put_busy(void) {
    MemBody mem;
    BlobReader reader;

    g_store.MaxConcurrent = 1;
    mem_set(&mem, k_pdf, sizeof(k_pdf) - 1, 3);
    reader.read = mem_read;
    reader.user = &mem;
    blob_set_inflight_hook(on_busy, &reader);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    TEST_ASSERT_TRUE(g_hook_ran);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, g_inner_status);
    TEST_ASSERT_TRUE(g_result.created);
    TEST_ASSERT_EQUAL_INT((int)(sizeof(k_pdf) - 1), (int)mem.off);
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
}

static void test_blob_put_conflict_skips_register(void) {
    char path[PATH_MAX];
    int fd;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    TEST_ASSERT_TRUE(object_of(g_result.id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0600));
    fd = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(2, (int)write(fd, "no", 2));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    g_call_count = 0;
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_CONFLICT, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
}

static void test_blob_get_missing_row(void) {
    char path[PATH_MAX];
    struct stat st;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 3, NULL));
    TEST_ASSERT_TRUE(object_of(g_result.id, path, sizeof(path)));
    set_rows(json_array());
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0));
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND, blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_NULL(g_result.plain);
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0440));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_GET, g_calls[1].query_ref);
}

static void test_blob_get_returns_plaintext(void) {
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_pdf, sizeof(k_pdf) - 1, 3, NULL));
    plant_row("id", g_result.id, "byte_len", g_result.byte_len, false, "content_type", "application/pdf");
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_EQUAL_STRING("application/pdf", g_result.content_type);
    TEST_ASSERT_EQUAL_INT((int)(sizeof(k_pdf) - 1), (int)g_result.plain_len);
    TEST_ASSERT_EQUAL_MEMORY(k_pdf, g_result.plain, sizeof(k_pdf) - 1);
    TEST_ASSERT_FALSE(g_result.created);
}

static void test_blob_get_returns_stored_type(void) {
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    plant_row("ID", g_result.id, "Byte_Len", g_result.byte_len, true, "Content_Type", "image/png");
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_EQUAL_STRING("image/png", g_result.content_type);
    TEST_ASSERT_EQUAL_MEMORY(k_text, g_result.plain, sizeof(k_text) - 1);
}

static void test_blob_get_poison_keeps_file(void) {
    char path[PATH_MAX];
    char quarantine[PATH_MAX];
    struct stat st;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    TEST_ASSERT_TRUE(object_of(g_result.id, path, sizeof(path)));
    flip_last(path);
    plant_row("id", g_result.id, "byte_len", (int)(sizeof(k_text) - 1), false, "content_type", "text/plain");
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_NULL(g_result.plain);
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_TRUE(blob_join(quarantine, sizeof(quarantine), g_root, "quarantine"));
    TEST_ASSERT_EQUAL_INT(0, count_regular(quarantine));
    TEST_ASSERT_EQUAL_INT(0, count_symlinks(quarantine));
}

static void test_blob_get_bad_rows(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char other[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    struct stat st;
    json_t *row;

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "acuranzo", "nope", &g_result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "", id, &g_result));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    g_get_error = true;
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "acuranzo", id, &g_result));
    g_get_error = false;
    set_rows(json_object());
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "acuranzo", id, &g_result));
    row = json_object();
    id_of(k_other, sizeof(k_other) - 1, other, sizeof(other));
    json_object_set_new(row, "id", json_string(other));
    json_object_set_new(row, "byte_len", json_integer((int)(sizeof(k_text) - 1)));
    json_object_set_new(row, "content_type", json_string("text/plain"));
    set_rows(json_array());
    json_array_append_new(g_rows, row);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "acuranzo", id, &g_result));
    plant_row("id", id, "byte_len", 1, false, "content_type", "text/plain");
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "acuranzo", id, &g_result));
    TEST_ASSERT_NULL(g_result.plain);
    TEST_ASSERT_TRUE(object_of(id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_TRUE(blob_join(path, sizeof(path), g_root, "quarantine"));
    TEST_ASSERT_EQUAL_INT(0, count_regular(path));
    g_store.MaxBytes = 1;
    plant_row("id", id, "byte_len", (int)(sizeof(k_text) - 1), false, "content_type", "text/plain");
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_get(0, &g_store, "acuranzo", id, &g_result));
}

static void test_blob_probe_miss_token(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    time_t now;
    int len = (int)(sizeof(k_text) - 1);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    g_store.ProbeMinBytes = 1000000;
    now = time(NULL);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND, blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_FALSE(g_result.has_token);
    TEST_ASSERT_EQUAL_INT(0, (int)g_result.expires_at);
    TEST_ASSERT_EQUAL_STRING(id, g_result.id);
    TEST_ASSERT_EQUAL_STRING("mail", g_result.store);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
    g_store.ProbeMinBytes = len;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND, blob_probe(0, &g_store, NULL, id, len, false, &g_result));
    TEST_ASSERT_TRUE(g_result.has_token);
    TEST_ASSERT_TRUE(g_result.expires_at >= now + BLOB_TOKEN_TTL_SEC - 5);
    TEST_ASSERT_TRUE(g_result.expires_at <= now + BLOB_TOKEN_TTL_SEC + 5);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_NULL(g_result.plain);
}

static void test_blob_probe_writer_registers(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    int len = (int)(sizeof(k_pdf) - 1);

    id_of(k_pdf, sizeof(k_pdf) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, (const unsigned char *)k_pdf, (size_t)len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_TRUE(g_result.created);
    TEST_ASSERT_EQUAL_STRING("application/pdf", g_result.content_type);
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_calls[0].query_ref);
    TEST_ASSERT_TRUE(g_calls[0].file_existed);
    TEST_ASSERT_EQUAL_INT(1, g_calls[0].affected);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
    TEST_ASSERT_NULL(g_result.plain);
}

static void test_blob_probe_reader_skips_register(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    int len = (int)(sizeof(k_text) - 1);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_probe(0, &g_store, NULL, id, len, false, &g_result));
    TEST_ASSERT_FALSE(g_result.created);
    TEST_ASSERT_EQUAL_STRING("text/plain", g_result.content_type);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(1, tree_files("sha256"));
}

static void test_blob_probe_writer_needs_database(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    struct stat st;
    int len = (int)(sizeof(k_text) - 1);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_probe(0, &g_store, "", id, len, true, &g_result));
    TEST_ASSERT_FALSE(g_result.created);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_TRUE(object_of(id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
}

static void test_blob_probe_poison_quarantines(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    char quarantine[PATH_MAX];
    struct stat st;
    int len = (int)(sizeof(k_text) - 1);
    time_t now = time(NULL);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
    TEST_ASSERT_TRUE(object_of(id, path, sizeof(path)));
    flip_last(path);
    g_store.ProbeMinBytes = 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND, blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_TRUE(g_result.has_token);
    TEST_ASSERT_EQUAL_STRING("mail", g_result.store);
    TEST_ASSERT_EQUAL_STRING(id, g_result.id);
    TEST_ASSERT_TRUE(g_result.expires_at >= now + BLOB_TOKEN_TTL_SEC - 5);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_TRUE(lstat(path, &st) != 0);
    TEST_ASSERT_TRUE(blob_join(quarantine, sizeof(quarantine), g_root, "quarantine"));
    TEST_ASSERT_TRUE(count_regular(quarantine) >= 1);
    TEST_ASSERT_NULL(g_result.plain);
}

static void test_blob_probe_conflict_and_symlink(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    char quarantine[PATH_MAX];
    struct stat st;
    int fd;
    int len = (int)(sizeof(k_text) - 1);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_TRUE(blob_mkdir_fanout(&g_store, id));
    TEST_ASSERT_TRUE(object_of(id, path, sizeof(path)));
    fd = open(path, O_CREAT | O_WRONLY | O_NOFOLLOW, 0640);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(2, (int)write(fd, "no", 2));
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_CONFLICT, blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(2, (int)st.st_size);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, unlink(path));

    TEST_ASSERT_EQUAL_INT(0, symlink("absent-name", path));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND, blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_TRUE(lstat(path, &st) != 0);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_TRUE(blob_join(quarantine, sizeof(quarantine), g_root, "quarantine"));
    TEST_ASSERT_TRUE(count_symlinks(quarantine) >= 1);
}

static void test_blob_probe_ignores_free_space(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    int len = (int)(sizeof(k_text) - 1);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    blob_set_free_space_fn(fake_free);
    g_store.MinFreeBytes = 100;
    g_free_bytes = 0;
    g_store.ProbeMinBytes = len;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND, blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_TRUE(g_result.has_token);
    TEST_ASSERT_FALSE(g_free_called);
}

static void test_blob_probe_refuses(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    int len = (int)(sizeof(k_text) - 1);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_probe(0, &g_store, "acuranzo", id, len, true, NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_probe(0, &g_store, "acuranzo", "nope", len, true, &g_result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_probe(0, &g_store, "acuranzo", id, 0, true, &g_result));
    g_store.MaxBytes = 4;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_TOO_LARGE, blob_probe(0, &g_store, "acuranzo", id, 5, true, &g_result));
    g_store.MaxBytes = INT_MAX;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_TOO_LARGE, blob_probe(0, &g_store, "acuranzo", id, BLOBS_MAX_BYTES_CEILING + 1, true, &g_result));
    g_store.MaxBytes = 1024 * 1024;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN, blob_probe(3, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
}

static void test_blob_get_while_slot_held(void) {
    MemBody mem;
    BlobReader reader;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    plant_row("id", g_result.id, "byte_len", g_result.byte_len, false, "content_type", "text/plain");
    g_store.MaxConcurrent = 1;
    TEST_ASSERT_TRUE(blob_inflight_acquire(0, g_store.MaxConcurrent));
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_NOT_NULL(g_result.plain);
    mem_set(&mem, k_other, sizeof(k_other) - 1, 2);
    reader.read = mem_read;
    reader.user = &mem;
    blob_result_free(&g_extra);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_extra));
    blob_inflight_release(0);
}

static void test_blob_load_and_register_edges(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    unsigned char *plain = NULL;
    size_t plain_len = 0;
    bool created = true;
    int len = (int)(sizeof(k_text) - 1);
    BlobResult scratch;

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED, blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_load_plain(&g_store, id, len, &plain, NULL));
    TEST_ASSERT_NULL(plain);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_load_plain(NULL, id, len, &plain, &plain_len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_load_plain(&g_store, "bad", len, &plain, &plain_len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_load_plain(&g_store, id, 0, &plain, &plain_len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_load_plain(&g_store, id, len, &plain, &plain_len));
    TEST_ASSERT_EQUAL_MEMORY(k_text, plain, (size_t)len);
    explicit_bzero(plain, plain_len);
    free(plain);

    blob_repo_set_executor(mute_execute);
    created = true;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_register_row("acuranzo", id, len, "text/plain", &created));
    TEST_ASSERT_FALSE(created);
    TEST_ASSERT_TRUE(g_mute_seen > 0);
    blob_repo_set_executor(seam_execute);

    memset(&scratch, 0, sizeof(scratch));
    scratch.plain = malloc(4);
    TEST_ASSERT_NOT_NULL(scratch.plain);
    memcpy(scratch.plain, "abcd", 4);
    scratch.plain_len = 4;
    blob_result_free(&scratch);
    TEST_ASSERT_NULL(scratch.plain);
    blob_result_free(NULL);
    blob_result_bind(NULL, &g_store, id, len, "text/plain", true);
    blob_mark_absent(NULL, &g_store, id, len);
    blob_mark_absent(&scratch, NULL, id, len);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_put_publishes_before_register);
    RUN_TEST(test_blob_put_duplicate_keeps_one_file);
    RUN_TEST(test_blob_put_insert_failure_then_retry);
    RUN_TEST(test_blob_put_duplicate_status);
    RUN_TEST(test_blob_put_oversize_and_exact);
    RUN_TEST(test_blob_put_empty_and_read_error);
    RUN_TEST(test_blob_put_expected_id);
    RUN_TEST(test_blob_put_refuses_before_io);
    RUN_TEST(test_blob_put_down_store);
    RUN_TEST(test_blob_put_low_space);
    RUN_TEST(test_blob_put_floor_equal_and_real_space);
    RUN_TEST(test_blob_put_busy);
    RUN_TEST(test_blob_put_conflict_skips_register);
    RUN_TEST(test_blob_get_missing_row);
    RUN_TEST(test_blob_get_returns_plaintext);
    RUN_TEST(test_blob_get_returns_stored_type);
    RUN_TEST(test_blob_get_poison_keeps_file);
    RUN_TEST(test_blob_get_bad_rows);
    RUN_TEST(test_blob_probe_miss_token);
    RUN_TEST(test_blob_probe_writer_registers);
    RUN_TEST(test_blob_probe_reader_skips_register);
    RUN_TEST(test_blob_probe_writer_needs_database);
    RUN_TEST(test_blob_probe_poison_quarantines);
    RUN_TEST(test_blob_probe_conflict_and_symlink);
    RUN_TEST(test_blob_probe_ignores_free_space);
    RUN_TEST(test_blob_probe_refuses);
    RUN_TEST(test_blob_get_while_slot_held);
    RUN_TEST(test_blob_load_and_register_edges);
    return UNITY_END();
}
