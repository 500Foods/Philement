/*
 * Unity Test File: blob reconcile
 *
 * QueryRef 183 rows are compared to the files in one store.
 * A missing file, a wrong length, and a bad tag are reported.
 * A healthy row is omitted. Nothing on disk is renamed or removed.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static char g_locked[PATH_MAX];
static BlobStoreConfig g_store;
static json_t *g_rows;
static int g_list_calls;
static int g_query_ref;
static bool g_saw_empty;
static bool g_skip_callback;
static BlobRepoStatus g_repo_status;

static void remove_tree(const char *path);
static void fill_store(void);
static void open_ready(void);
static void set_rows(json_t *rows);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void id_of(const void *data, size_t len, char *id, size_t id_len);
static void plant(const void *data, size_t len, char *id, size_t id_len, bool flip);
static void add_row(json_t *list, const char *id_key, const char *id,
                    const char *len_key, json_t *len_value);
static off_t file_size(const char *id);
static bool quarantine_empty(void);

static void test_list_rejects_bad_args(void);
static void test_down_and_unopened(void);
static void test_clean_store(void);
static void test_repo_error_leaves_file(void);
static void test_bad_rows(void);
static void test_four_outcomes(void);
static void test_not_a_file(void);
static void test_stat_denied(void);
static void test_read_denied(void);

void setUp(void) {
    char tmpl[] = "/tmp/hblobrecXXXXXX";
    char *made;

    g_rows = NULL;
    g_list_calls = 0;
    g_query_ref = 0;
    g_saw_empty = false;
    g_skip_callback = false;
    g_repo_status = BLOB_REPO_OK;
    g_locked[0] = '\0';
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    fill_store();
    open_ready();
    blob_repo_set_executor(seam_execute);
}

void tearDown(void) {
    if (g_locked[0] != '\0') {
        chmod(g_locked, 0755);
        g_locked[0] = '\0';
    }
    blob_repo_set_executor(NULL);
    blob_stores_open(NULL);
    json_decref(g_rows);
    g_rows = NULL;
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
    explicit_bzero(g_store.Key, sizeof(g_store.Key));
}

static void remove_tree(const char *path) {
    DIR *dir = opendir(path);

    if (!dir) {
        unlink(path);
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
        if (!blob_join(child, sizeof(child), path, ent->d_name)) {
            continue;
        }
        remove_tree(child);
    }
    closedir(dir);
    rmdir(path);
}

static void fill_store(void) {
    memset(&g_store, 0, sizeof(g_store));
    g_store.Name = g_name;
    g_store.Root = g_root;
    memset(g_store.Key, 'A', sizeof(g_store.Key));
    g_store.KeySet = true;
    g_store.MaxBytes = 1024 * 1024;
    g_store.ProbeMinBytes = 1;
    g_store.MinFreeBytes = 0;
    g_store.MaxConcurrent = 4;
    g_store.TempMaxAgeHours = 24;
    g_store.DirMode = 02775;
    g_store.FileMode = 0440;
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

static void set_rows(json_t *rows) {
    json_decref(g_rows);
    g_rows = rows;
}

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    json_error_t err;
    json_t *root;

    (void)database;
    g_list_calls++;
    g_query_ref = query_ref;
    g_saw_empty = false;
    if (!params_json || !callback) {
        return false;
    }
    root = json_loads(params_json, 0, &err);
    if (root) {
        json_t *strings = json_object_get(root, "STRING");
        json_t *integers = json_object_get(root, "INTEGER");
        json_t *booleans = json_object_get(root, "BOOLEAN");

        g_saw_empty = json_is_object(strings) && json_object_size(strings) == 0 &&
                      json_is_object(integers) && json_object_size(integers) == 0 &&
                      json_is_object(booleans) && json_object_size(booleans) == 0;
        json_decref(root);
    }
    if (g_skip_callback) {
        return true;
    }
    blob_repo_invoke(callback, user_data, g_repo_status,
                     g_repo_status == BLOB_REPO_OK ? NULL : "list failed", g_rows, 0);
    return g_repo_status == BLOB_REPO_OK;
}

static void id_of(const void *data, size_t len, char *id, size_t id_len) {
    TEST_ASSERT_TRUE(blob_plaintext_id((const unsigned char *)data, len, id, id_len));
}

static void plant(const void *data, size_t len, char *id, size_t id_len, bool flip) {
    unsigned char cipher[128];
    size_t cipher_len = 0;
    char path[PATH_MAX];

    id_of(data, len, id, id_len);
    TEST_ASSERT_TRUE(blob_encrypt(g_store.Key, (const unsigned char *)data, len,
                                 cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_TRUE(cipher_len > 0);
    if (flip) {
        cipher[cipher_len - 1] ^= 0x01;
    }
    TEST_ASSERT_TRUE(blob_mkdir_fanout(&g_store, id));
    TEST_ASSERT_TRUE(blob_object_path(g_root, id, path, sizeof(path)));
    TEST_ASSERT_TRUE(blob_write_ciphertext_file(path, cipher, cipher_len, 0440));
}

static void add_row(json_t *list, const char *id_key, const char *id,
                    const char *len_key, json_t *len_value) {
    json_t *obj = json_object();

    TEST_ASSERT_NOT_NULL(obj);
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(obj, id_key, json_string(id)));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(obj, len_key, len_value));
    TEST_ASSERT_EQUAL_INT(0, json_array_append_new(list, obj));
}

static off_t file_size(const char *id) {
    char path[PATH_MAX];
    struct stat st;

    TEST_ASSERT_TRUE(blob_object_path(g_root, id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));
    return st.st_size;
}

static bool quarantine_empty(void) {
    char path[PATH_MAX];
    DIR *dir;
    bool empty = true;

    if (!blob_join(path, sizeof(path), g_root, "quarantine")) {
        return false;
    }
    dir = opendir(path);
    if (!dir) {
        return true;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);

        if (!ent) {
            break;
        }
        if (strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0) {
            empty = false;
            break;
        }
    }
    closedir(dir);
    return empty;
}

static void test_list_rejects_bad_args(void) {
    BlobRepoCapture cap;

    memset(&cap, 0, sizeof(cap));
    TEST_ASSERT_FALSE(blob_repo_list(NULL, blob_repo_capture, &cap));
    TEST_ASSERT_TRUE(cap.called);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_INVALID_ARGS, cap.status);
    json_decref(cap.data);

    memset(&cap, 0, sizeof(cap));
    TEST_ASSERT_FALSE(blob_repo_list("", blob_repo_capture, &cap));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_INVALID_ARGS, cap.status);
    json_decref(cap.data);

    TEST_ASSERT_FALSE(blob_repo_list("demo", NULL, NULL));
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);
}

static void test_down_and_unopened(void) {
    BlobReconcileReport report;
    BlobStoreConfig bad;
    char relative[] = "relative";

    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", NULL));

    bad = g_store;
    bad.Root = relative;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &bad, "demo", &report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, report.status);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, NULL, "demo", &report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "", &report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, NULL, &report));
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);

    blob_stores_open(NULL);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN, report.status);
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);
    blob_reconcile_free(NULL);
    blob_reconcile_free(&report);
}

static void test_clean_store(void) {
    BlobReconcileReport report;
    char id[BLOB_ID_TEXT_LEN + 1];
    const char hello[] = "hello";
    json_t *list;
    char len_text[16];

    memset(&report, 0, sizeof(report));
    set_rows(json_array());
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, report.status);
    TEST_ASSERT_EQUAL_size_t(0, report.count);
    TEST_ASSERT_NULL(report.rows);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_LIST, g_query_ref);
    TEST_ASSERT_TRUE(g_saw_empty);

    set_rows(json_null());
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_size_t(0, report.count);

    plant(hello, sizeof(hello) - 1, id, sizeof(id), false);
    list = json_array();
    snprintf(len_text, sizeof(len_text), "%d", 5);
    add_row(list, "Id", id, "Byte_Len", json_string(len_text));
    set_rows(list);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_size_t(0, report.count);
    TEST_ASSERT_NULL(report.rows);
    TEST_ASSERT_EQUAL_INT(5 + BLOB_OVERHEAD, (int)file_size(id));
    TEST_ASSERT_TRUE(quarantine_empty());
}

static void test_repo_error_leaves_file(void) {
    BlobReconcileReport report;
    char id[BLOB_ID_TEXT_LEN + 1];
    const char hello[] = "hello";

    plant(hello, sizeof(hello) - 1, id, sizeof(id), false);
    g_repo_status = BLOB_REPO_QUERY_ERROR;
    set_rows(json_array());
    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(5 + BLOB_OVERHEAD, (int)file_size(id));

    g_repo_status = BLOB_REPO_OK;
    g_skip_callback = true;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(5 + BLOB_OVERHEAD, (int)file_size(id));
    TEST_ASSERT_TRUE(quarantine_empty());
}

static void test_bad_rows(void) {
    BlobReconcileReport report;
    char id[BLOB_ID_TEXT_LEN + 1];
    const char hello[] = "hello";
    json_t *list;

    plant(hello, sizeof(hello) - 1, id, sizeof(id), false);
    memset(&report, 0, sizeof(report));
    set_rows(json_object());
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));

    list = json_array();
    add_row(list, "id", "not-an-id", "byte_len", json_integer(4));
    set_rows(list);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));

    list = json_array();
    add_row(list, "id", id, "byte_len", json_integer(0));
    set_rows(list);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));

    list = json_array();
    add_row(list, "id", id, "byte_len", json_integer((json_int_t)BLOBS_MAX_BYTES_CEILING + 1));
    set_rows(list);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(5 + BLOB_OVERHEAD, (int)file_size(id));
    TEST_ASSERT_TRUE(quarantine_empty());
}

static void test_four_outcomes(void) {
    BlobReconcileReport report;
    char missing_id[BLOB_ID_TEXT_LEN + 1];
    char short_id[BLOB_ID_TEXT_LEN + 1];
    char healthy_id[BLOB_ID_TEXT_LEN + 1];
    char tag_id[BLOB_ID_TEXT_LEN + 1];
    const char gone[] = "gone";
    const char wide[] = "wide";
    const char hello[] = "hello";
    const char tagged[] = "tag!";
    json_t *list;
    size_t i;

    id_of(gone, sizeof(gone) - 1, missing_id, sizeof(missing_id));
    plant(wide, sizeof(wide) - 1, short_id, sizeof(short_id), false);
    plant(hello, sizeof(hello) - 1, healthy_id, sizeof(healthy_id), false);
    plant(tagged, sizeof(tagged) - 1, tag_id, sizeof(tag_id), true);

    list = json_array();
    add_row(list, "id", missing_id, "byte_len", json_integer(4));
    add_row(list, "id", short_id, "byte_len", json_integer(3));
    add_row(list, "id", healthy_id, "byte_len", json_integer(5));
    add_row(list, "id", tag_id, "byte_len", json_integer(4));
    set_rows(list);

    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, report.status);
    TEST_ASSERT_EQUAL_size_t(3, report.count);
    TEST_ASSERT_NOT_NULL(report.rows);
    TEST_ASSERT_EQUAL_STRING(missing_id, report.rows[0].id);
    TEST_ASSERT_EQUAL_INT(4, report.rows[0].byte_len);
    TEST_ASSERT_EQUAL_STRING(BLOB_PROBLEM_MISSING, report.rows[0].problem);
    TEST_ASSERT_EQUAL_STRING(short_id, report.rows[1].id);
    TEST_ASSERT_EQUAL_INT(3, report.rows[1].byte_len);
    TEST_ASSERT_EQUAL_STRING(BLOB_PROBLEM_LENGTH, report.rows[1].problem);
    TEST_ASSERT_EQUAL_STRING(tag_id, report.rows[2].id);
    TEST_ASSERT_EQUAL_INT(4, report.rows[2].byte_len);
    TEST_ASSERT_EQUAL_STRING(BLOB_PROBLEM_TAG, report.rows[2].problem);
    for (i = 0; i < report.count; i++) {
        TEST_ASSERT_FALSE(strcmp(report.rows[i].id, healthy_id) == 0);
    }
    TEST_ASSERT_EQUAL_INT(4 + BLOB_OVERHEAD, (int)file_size(short_id));
    TEST_ASSERT_EQUAL_INT(5 + BLOB_OVERHEAD, (int)file_size(healthy_id));
    TEST_ASSERT_EQUAL_INT(4 + BLOB_OVERHEAD, (int)file_size(tag_id));
    TEST_ASSERT_TRUE(quarantine_empty());
    blob_reconcile_free(&report);
    TEST_ASSERT_NULL(report.rows);
    TEST_ASSERT_EQUAL_size_t(0, report.count);
}

static void test_not_a_file(void) {
    BlobReconcileReport report;
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    struct stat st;
    json_t *list;
    const char hello[] = "hello";

    id_of(hello, sizeof(hello) - 1, id, sizeof(id));
    TEST_ASSERT_TRUE(blob_mkdir_fanout(&g_store, id));
    TEST_ASSERT_TRUE(blob_object_path(g_root, id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, mkdir(path, 0755));
    list = json_array();
    add_row(list, "id", id, "byte_len", json_integer(5));
    set_rows(list);
    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));
    TEST_ASSERT_TRUE(quarantine_empty());
}

static void test_stat_denied(void) {
    BlobReconcileReport report;
    char id[BLOB_ID_TEXT_LEN + 1];
    char locked[PATH_MAX];
    json_t *list;
    const char hello[] = "hello";

    plant(hello, sizeof(hello) - 1, id, sizeof(id), false);
    TEST_ASSERT_TRUE(blob_join(locked, sizeof(locked), g_root, "sha256"));
    TEST_ASSERT_TRUE(blob_copy_text(g_locked, sizeof(g_locked), locked));
    TEST_ASSERT_EQUAL_INT(0, chmod(locked, 0));
    list = json_array();
    add_row(list, "id", id, "byte_len", json_integer(5));
    set_rows(list);
    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(0, chmod(locked, 0755));
    g_locked[0] = '\0';
    TEST_ASSERT_EQUAL_INT(5 + BLOB_OVERHEAD, (int)file_size(id));
    TEST_ASSERT_TRUE(quarantine_empty());
}

static void test_read_denied(void) {
    BlobReconcileReport report;
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[PATH_MAX];
    json_t *list;
    const char hello[] = "hello";

    plant(hello, sizeof(hello) - 1, id, sizeof(id), false);
    TEST_ASSERT_TRUE(blob_object_path(g_root, id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0));
    list = json_array();
    add_row(list, "id", id, "byte_len", json_integer(5));
    set_rows(list);
    memset(&report, 0, sizeof(report));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_reconcile(0, &g_store, "demo", &report));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0440));
    TEST_ASSERT_EQUAL_INT(5 + BLOB_OVERHEAD, (int)file_size(id));
    TEST_ASSERT_TRUE(quarantine_empty());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_list_rejects_bad_args);
    RUN_TEST(test_down_and_unopened);
    RUN_TEST(test_clean_store);
    RUN_TEST(test_repo_error_leaves_file);
    RUN_TEST(test_bad_rows);
    RUN_TEST(test_four_outcomes);
    RUN_TEST(test_not_a_file);
    RUN_TEST(test_stat_denied);
    RUN_TEST(test_read_denied);
    return UNITY_END();
}
