/*
 * Unity Test File: blob cell isolation
 *
 * Two cells keep photos, documents, and audio apart. The same sha in
 * another cell is a new file. Legacy cell 0 stays on the flat layout.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <jansson.h>

#include <unity/mocks/mock_logging.h>

#define ROW_MAX 16

typedef struct MemBody {
    const unsigned char *data;
    size_t len;
    size_t off;
} MemBody;

typedef struct CellRow {
    bool used;
    int32_t cell;
    int byte_len;
    char id[BLOB_ID_TEXT_LEN + 1];
    char type[80];
} CellRow;

static const unsigned char k_png[] = {
    0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 'c', 'e', 'l', 'l'
};
static const unsigned char k_pdf[] = {
    '%', 'P', 'D', 'F', '-', '1', '.', '4', '\n', 'c', 'e', 'l', 'l'
};
static const unsigned char k_wav[] = {
    'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '
};
static const unsigned char k_legacy[] = { 'l', 'e', 'g', 'a', 'c', 'y' };

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static char g_seen_root[PATH_MAX];
static BlobStoreConfig g_store;
static CellRow g_rows[ROW_MAX];
static int g_bad_ref;
static int g_last_ref;
static char g_lock_owner[UUID_STR_LEN];
static int g_listed_n;
static char g_listed[8][BLOB_ID_TEXT_LEN + 1];
static char g_png_id[BLOB_ID_TEXT_LEN + 1];
static char g_pdf_id[BLOB_ID_TEXT_LEN + 1];
static char g_wav_id[BLOB_ID_TEXT_LEN + 1];

static void test_two_cells_are_isolated(void);
static void test_symlink_cell_is_refused(void);
static void test_free_space_uses_store_root(void);

static void remove_tree(const char *path) {
    struct stat st;
    DIR *dir;

    if (lstat(path, &st) != 0) {
        return;
    }
    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
        unlink(path);
        return;
    }
    dir = opendir(path);
    if (!dir) {
        rmdir(path);
        return;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        char child[PATH_MAX];

        if (!ent) {
            break;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        remove_tree(child);
    }
    closedir(dir);
    rmdir(path);
}

static ssize_t mem_read(void *user, void *buf, size_t len) {
    MemBody *body = user;
    size_t n;

    if (!body || !buf || body->off >= body->len || len == 0) {
        return body && buf ? 0 : -1;
    }
    n = body->len - body->off;
    if (n > len) {
        n = len;
    }
    memcpy(buf, body->data + body->off, n);
    body->off += n;
    return (ssize_t)n;
}

static CellRow *find_row(int32_t cell, const char *id) {
    int i;

    for (i = 0; i < ROW_MAX; i++) {
        if (g_rows[i].used && g_rows[i].cell == cell && strcmp(g_rows[i].id, id) == 0) {
            return &g_rows[i];
        }
    }
    return NULL;
}

static bool seam_lock(int query_ref, const json_t *strings, blob_repo_callback_fn callback,
                      void *user_data) {
    const json_t *value;
    const char *owner = NULL;
    json_t *rows;
    json_t *row;

    if (query_ref < BLOB_QREF_CELL_LOCK_ENSURE || query_ref > BLOB_QREF_CELL_LOCK_READ) {
        return false;
    }
    value = json_is_object(strings) ? json_object_get(strings, "OWNER") : NULL;
    if (json_is_string(value)) {
        owner = json_string_value(value);
    }
    if (query_ref == BLOB_QREF_CELL_LOCK_ACQUIRE && owner) {
        blob_copy_text(g_lock_owner, sizeof(g_lock_owner), owner);
    }
    if (query_ref != BLOB_QREF_CELL_LOCK_READ) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 1);
        return true;
    }
    rows = json_array();
    row = json_object();
    if (!rows || !row) {
        json_decref(row);
        json_decref(rows);
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "lock", NULL, 0);
        return true;
    }
    json_object_set_new(row, "owner", json_string(g_lock_owner));
    json_object_set_new(row, "expires_unix", json_integer(0));
    json_array_append_new(rows, row);
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
    json_decref(rows);
    return true;
}

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    json_error_t err;
    json_t *root;
    json_t *strings;
    json_t *integers;
    char id[BLOB_ID_TEXT_LEN + 1];
    char type_text[80];
    int byte_len = 0;
    int32_t cell = 0;

    if (query_ref < BLOB_QREF_CELL_LOCK_ENSURE || query_ref > BLOB_QREF_CELL_LOCK_READ) {
        g_last_ref = query_ref;
    }
    id[0] = '\0';
    type_text[0] = '\0';
    if (!database || !params_json || !callback) {
        return false;
    }
    if (query_ref < BLOB_QREF_REGISTER || query_ref > BLOB_QREF_CELL_LOCK_READ ||
        (query_ref > BLOB_QREF_LIST && query_ref < BLOB_QREF_CELL_REGISTER)) {
        g_bad_ref = query_ref;
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "unexpected", NULL, 0);
        return false;
    }
    root = json_loads(params_json, 0, &err);
    if (!root) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_PARSE_ERROR, "bad params", NULL, 0);
        return false;
    }
    strings = json_object_get(root, "STRING");
    integers = json_object_get(root, "INTEGER");
    if (json_is_object(strings)) {
        json_t *id_value = json_object_get(strings, "ID");
        json_t *type_value = json_object_get(strings, "CONTENT_TYPE");
        const char *text = json_is_string(id_value) ? json_string_value(id_value) : NULL;

        if (text) {
            blob_copy_text(id, sizeof(id), text);
        }
        text = json_is_string(type_value) ? json_string_value(type_value) : NULL;
        if (text) {
            blob_copy_text(type_text, sizeof(type_text), text);
        }
    }
    if (json_is_object(integers)) {
        json_t *len_value = json_object_get(integers, "BYTE_LEN");
        json_t *cell_value = json_object_get(integers, "CELL_ID");

        if (json_is_integer(len_value)) {
            byte_len = (int)json_integer_value(len_value);
        }
        if (json_is_integer(cell_value)) {
            cell = (int32_t)json_integer_value(cell_value);
        }
    }
    if (seam_lock(query_ref, strings, callback, user_data)) {
        json_decref(root);
        return true;
    }
    json_decref(root);
    if (query_ref <= BLOB_QREF_LIST) {
        cell = 0;
    }
    if (query_ref == BLOB_QREF_GET || query_ref == BLOB_QREF_CELL_GET) {
        json_t *rows = json_array();
        CellRow *found = id[0] != '\0' ? find_row(cell, id) : NULL;

        if (rows && found) {
            json_t *row = json_object();

            if (row) {
                json_object_set_new(row, "id", json_string(found->id));
                json_object_set_new(row, "byte_len", json_integer(found->byte_len));
                json_object_set_new(row, "content_type", json_string(found->type));
                json_object_set_new(row, "created_at", json_string("2026-12-29T00:00:00Z"));
                json_array_append_new(rows, row);
            }
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
        json_decref(rows);
        return true;
    }
    if (query_ref == BLOB_QREF_LIST || query_ref == BLOB_QREF_CELL_LIST) {
        json_t *rows = json_array();
        int i;

        g_listed_n = 0;
        for (i = 0; i < ROW_MAX; i++) {
            json_t *row;

            if (!g_rows[i].used || g_rows[i].cell != cell) {
                continue;
            }
            if (g_listed_n < 8) {
                blob_copy_text(g_listed[g_listed_n], sizeof(g_listed[0]), g_rows[i].id);
                g_listed_n++;
            }
            row = json_object();
            if (!rows || !row) {
                json_decref(row);
                json_decref(rows);
                blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "rows", NULL, 0);
                return false;
            }
            json_object_set_new(row, "id", json_string(g_rows[i].id));
            json_object_set_new(row, "byte_len", json_integer(g_rows[i].byte_len));
            json_array_append_new(rows, row);
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
        json_decref(rows);
        return true;
    }

    {
        CellRow *found = find_row(cell, id);
        int affected = 0;

        if (!found) {
            int i;

            for (i = 0; i < ROW_MAX; i++) {
                if (!g_rows[i].used) {
                    found = &g_rows[i];
                    break;
                }
            }
            if (!found || !blob_copy_text(found->id, sizeof(found->id), id) ||
                !blob_copy_text(found->type, sizeof(found->type), type_text)) {
                blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "full", NULL, 0);
                return false;
            }
            found->used = true;
            found->cell = cell;
            found->byte_len = byte_len;
            affected = 1;
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, affected);
        return true;
    }
}

static int64_t see_root(const char *root) {
    g_seen_root[0] = '\0';
    if (root) {
        snprintf(g_seen_root, sizeof(g_seen_root), "%s", root);
    }
    return 100000000;
}

static void open_ready(void) {
    BlobsConfig config;

    memset(&config, 0, sizeof(config));
    config.Enabled = true;
    config.StoreCount = 1;
    config.Stores[0] = g_store;
    blob_stores_open(&config);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
}

void setUp(void) {
    char tmpl[] = "/tmp/hblobcXXXXXX";
    char *made = mkdtemp(tmpl);
    size_t i;

    memset(&g_store, 0, sizeof(g_store));
    memset(g_rows, 0, sizeof(g_rows));
    memset(g_listed, 0, sizeof(g_listed));
    g_root[0] = '\0';
    g_seen_root[0] = '\0';
    g_bad_ref = 0;
    g_last_ref = 0;
    g_lock_owner[0] = '\0';
    g_listed_n = 0;
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    g_store.Name = g_name;
    g_store.Root = g_root;
    memset(g_store.Key, 'A', sizeof(g_store.Key));
    g_store.KeySet = true;
    g_store.MaxBytes = 1024 * 1024;
    g_store.ProbeMinBytes = 1;
    g_store.MinFreeBytes = 0;
    g_store.MaxConcurrent = 4;
    g_store.DirMode = 02775;
    g_store.FileMode = 0440;
    g_store.TempMaxAgeHours = 24;
    open_ready();
    blob_repo_set_executor(seam_execute);
    blob_set_free_space_fn(NULL);
    mock_logging_reset_all();
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
}

void tearDown(void) {
    size_t i;

    blob_set_free_space_fn(NULL);
    blob_repo_set_executor(NULL);
    blob_stores_open(NULL);
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
    explicit_bzero(g_store.Key, sizeof(g_store.Key));
}

static BlobStatus put_bytes(int32_t cell, const unsigned char *data, size_t n,
                            BlobResult *out) {
    MemBody mem;
    BlobReader reader;

    memset(&mem, 0, sizeof(mem));
    mem.data = data;
    mem.len = n;
    reader.read = mem_read;
    reader.user = &mem;
    memset(out, 0, sizeof(*out));
    return blob_put_in(0, &g_store, "acuranzo", NULL, &reader, out, cell);
}

static bool missing_path(const char *path) {
    struct stat st;

    return lstat(path, &st) != 0 && errno == ENOENT;
}

static bool regular_file(const char *path) {
    struct stat st;

    return lstat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool listed(const char *id) {
    int i;

    for (i = 0; i < g_listed_n; i++) {
        if (strcmp(g_listed[i], id) == 0) {
            return true;
        }
    }
    return false;
}

static void test_two_cells_are_isolated(void) {
    BlobResult result;
    BlobReconcileReport report;
    char cell_dir[PATH_MAX];
    char path_a[PATH_MAX];
    char path_b[PATH_MAX];
    char legacy_id[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_bytes(1, k_png, sizeof(k_png), &result));
    TEST_ASSERT_TRUE(result.created);
    TEST_ASSERT_EQUAL_STRING("image/png", result.content_type);
    TEST_ASSERT_TRUE(blob_copy_text(g_png_id, sizeof(g_png_id), result.id));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(blob_join(cell_dir, sizeof(cell_dir), g_root, "2"));
    TEST_ASSERT_TRUE(missing_path(cell_dir));

    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_probe_in(0, &g_store, "acuranzo", g_png_id, (int)sizeof(k_png),
                                        false, &result, 2));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(missing_path(cell_dir));
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_get_in(0, &g_store, "acuranzo", g_png_id, &result, 2));
    blob_result_free(&result);

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_bytes(2, k_pdf, sizeof(k_pdf), &result));
    TEST_ASSERT_TRUE(result.created);
    TEST_ASSERT_EQUAL_STRING("application/pdf", result.content_type);
    TEST_ASSERT_TRUE(blob_copy_text(g_pdf_id, sizeof(g_pdf_id), result.id));
    blob_result_free(&result);
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_get_in(0, &g_store, "acuranzo", g_pdf_id, &result, 1));
    blob_result_free(&result);

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_bytes(1, k_wav, sizeof(k_wav), &result));
    TEST_ASSERT_TRUE(result.created);
    TEST_ASSERT_EQUAL_STRING("application/octet-stream", result.content_type);
    TEST_ASSERT_TRUE(blob_copy_text(g_wav_id, sizeof(g_wav_id), result.id));
    blob_result_free(&result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_bytes(1, k_wav, sizeof(k_wav), &result));
    TEST_ASSERT_FALSE(result.created);
    blob_result_free(&result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_bytes(2, k_wav, sizeof(k_wav), &result));
    TEST_ASSERT_TRUE(result.created);
    blob_result_free(&result);

    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_get_in(0, &g_store, "acuranzo", g_wav_id, &result, 1));
    TEST_ASSERT_EQUAL_UINT(sizeof(k_wav), result.plain_len);
    TEST_ASSERT_EQUAL_MEMORY(k_wav, result.plain, sizeof(k_wav));
    blob_result_free(&result);
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_get_in(0, &g_store, "acuranzo", g_wav_id, &result, 2));
    TEST_ASSERT_EQUAL_UINT(sizeof(k_wav), result.plain_len);
    blob_result_free(&result);
    TEST_ASSERT_TRUE(blob_cell_object_path(g_root, 1, g_wav_id, path_a, sizeof(path_a)));
    TEST_ASSERT_TRUE(blob_cell_object_path(g_root, 2, g_wav_id, path_b, sizeof(path_b)));
    TEST_ASSERT_TRUE(strcmp(path_a, path_b) != 0);
    TEST_ASSERT_TRUE(regular_file(path_a));
    TEST_ASSERT_TRUE(regular_file(path_b));

    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_reconcile_in(0, &g_store, "acuranzo", &report, 1));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_LIST, g_last_ref);
    TEST_ASSERT_TRUE(listed(g_png_id));
    TEST_ASSERT_TRUE(listed(g_wav_id));
    TEST_ASSERT_FALSE(listed(g_pdf_id));
    blob_reconcile_free(&report);

    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_reconcile_in(0, &g_store, "acuranzo", &report, 2));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_LIST, g_last_ref);
    TEST_ASSERT_TRUE(listed(g_pdf_id));
    TEST_ASSERT_TRUE(listed(g_wav_id));
    TEST_ASSERT_FALSE(listed(g_png_id));
    blob_reconcile_free(&report);

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_bytes(0, k_legacy, sizeof(k_legacy), &result));
    TEST_ASSERT_TRUE(result.created);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_last_ref);
    TEST_ASSERT_TRUE(blob_copy_text(legacy_id, sizeof(legacy_id), result.id));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(blob_object_path(g_root, legacy_id, path_a, sizeof(path_a)));
    TEST_ASSERT_TRUE(regular_file(path_a));
    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_reconcile(0, &g_store, "acuranzo", &report));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_LIST, g_last_ref);
    TEST_ASSERT_TRUE(listed(legacy_id));
    TEST_ASSERT_FALSE(listed(g_png_id));
    blob_reconcile_free(&report);

    TEST_ASSERT_TRUE(blob_cell_object_path(g_root, 1, g_png_id, path_a, sizeof(path_a)));
    TEST_ASSERT_EQUAL_INT(0, unlink(path_a));
    mock_logging_reset_all();
    memset(&result, 0, sizeof(result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_get_in(0, &g_store, "acuranzo", g_png_id, &result, 1));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(mock_logging_message_contains("registry row has no file"));
    TEST_ASSERT_TRUE(mock_logging_message_contains("mail"));
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static void test_symlink_cell_is_refused(void) {
    BlobResult result;
    char elsewhere[PATH_MAX];
    char linkpath[PATH_MAX];
    char slot[PATH_MAX];
    struct stat st;

    TEST_ASSERT_TRUE(blob_join(elsewhere, sizeof(elsewhere), g_root, "elsewhere"));
    TEST_ASSERT_EQUAL_INT(0, mkdir(elsewhere, 0755));
    TEST_ASSERT_TRUE(blob_join(linkpath, sizeof(linkpath), g_root, "9"));
    TEST_ASSERT_EQUAL_INT(0, symlink(elsewhere, linkpath));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, put_bytes(9, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(blob_join(slot, sizeof(slot), elsewhere, "sha256"));
    TEST_ASSERT_TRUE(missing_path(slot));
    TEST_ASSERT_EQUAL_INT(0, lstat(linkpath, &st));
    TEST_ASSERT_TRUE(S_ISLNK(st.st_mode));
}

static void test_free_space_uses_store_root(void) {
    BlobResult result;
    char cell_dir[PATH_MAX];

    g_store.MinFreeBytes = 4096;
    blob_set_free_space_fn(see_root);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_bytes(4, k_legacy, sizeof(k_legacy), &result));
    blob_result_free(&result);
    TEST_ASSERT_EQUAL_STRING(g_root, g_seen_root);
    TEST_ASSERT_TRUE(blob_join(cell_dir, sizeof(cell_dir), g_root, "4"));
    TEST_ASSERT_FALSE(missing_path(cell_dir));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_two_cells_are_isolated);
    RUN_TEST(test_symlink_cell_is_refused);
    RUN_TEST(test_free_space_uses_store_root);
    return UNITY_END();
}
