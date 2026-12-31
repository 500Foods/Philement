/*
 * Unity Test File: blob usage and quotas
 *
 * Binary MB/GB labels, the cell lease, and the quota query.
 * The query binds CELL_ID and returns one quota_bytes integer.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/blob/blob_api.h>
#include <src/blob/blob.h>
#include <src/config/config_databases.h>
#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_blob.h>
#include <src/scripting/scripting_session.h>

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <jansson.h>
#include <lua.h>
#include <lauxlib.h>

#define ROW_MAX 8
#define QUOTA_REF 200

typedef struct MemBody {
    const unsigned char *data;
    size_t len;
    size_t off;
} MemBody;

typedef struct QuotaRow {
    bool used;
    int32_t cell;
    char id[BLOB_ID_TEXT_LEN + 1];
} QuotaRow;

static const unsigned char k_png[] = {
    0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 'c', 'e', 'l', 'l'
};
static const unsigned char k_short[] = { '1', '2', '3', '4', '5', '6', '7', '8' };

static const char *k_mail_opt = "{\"blob\":{\"stores\":[\"mail\"]}}";
static const char *k_db = "{\"_hydrogen\":{\"database\":\"Acuranzo\"}}";
static const char *k_other = "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb";
static const char k_cell_id[] =
    "sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

static AppConfig *g_saved_config;
static AppConfig g_config;
static time_t g_saved_wait;
static char g_root[PATH_MAX];
static char g_root_b[PATH_MAX];
static char g_name[] = "mail";
static char g_share[] = "share";
static char g_db_name[] = "Acuranzo";
static char g_claim[] = "tree_id";
static BlobStoreConfig g_store;
static BlobStoreConfig g_store_b;
static QuotaRow g_rows[ROW_MAX];
static char g_lock_owner[UUID_STR_LEN];
static int g_bad_ref;
static int g_acquire_rows;
static int g_acquire_calls;
static json_int_t g_now_unix;
static json_int_t g_expires_unix;
static long long g_fake_ms;
static int g_sleep_count;
static int g_sleep_log[4];
static int g_sleep_arm;
static int g_steal;
static int g_quota_mode;
static int64_t g_quota_bytes;
static lua_State *g_L;

static void test_binary_labels(void);
static void test_usage_reports_label(void);
static void test_exact_and_over_and_zero(void);
static void test_duplicate_is_allowed_over_quota(void);
static void test_query_failure_writes_nothing(void);
static void test_above_two_gib(void);
static void test_busy_and_extend_and_stolen(void);
static void test_stores_sum_once_per_root(void);
static void test_lua_usage_and_quota(void);
static void test_cell_lock_lease_configured(void);
static void test_cell_lock_wait_configured(void);
static void test_cell_lock_wait_then_success(void);
static void test_cell_lock_test_override(void);
static void test_cell_lock_zero_cell(void);

static void remove_tree(const char *path);
static ssize_t mem_read(void *user, void *buf, size_t len);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void open_stores(void);
static void set_quota(int64_t bytes, int mode);
static BlobStatus put_store(const BlobStoreConfig *store, size_t index, int32_t cell,
                            const unsigned char *data, size_t n, BlobResult *out);
static bool cell_missing(const char *root, const char *name);
static bool object_exists(const char *root, int32_t cell, const char *id);
static long long fake_now_ms(void);
static void fake_sleep_ms(int ms);
static void install_clock(void);
static void arm_busy(int wait_ms);
static BlobStatus take_cell(void);

void setUp(void) {
    char tmpl[] = "/tmp/hblobqXXXXXX";
    char *made;
    DatabaseConnection *conn;
    size_t i;

    g_saved_config = app_config;
    g_saved_wait = blob_cell_lock_wait_sec;
    blob_cell_lock_wait_sec = 0;
    memset(&g_config, 0, sizeof(g_config));
    memset(&g_store, 0, sizeof(g_store));
    memset(&g_store_b, 0, sizeof(g_store_b));
    memset(g_rows, 0, sizeof(g_rows));
    g_root[0] = '\0';
    g_root_b[0] = '\0';
    g_lock_owner[0] = '\0';
    g_bad_ref = 0;
    g_acquire_rows = 1;
    g_acquire_calls = 0;
    g_now_unix = 0;
    g_expires_unix = 0;
    g_fake_ms = 0;
    g_sleep_count = 0;
    g_sleep_arm = 0;
    memset(g_sleep_log, 0, sizeof(g_sleep_log));
    g_steal = 0;
    blob_cell_lock_test_now_ms = NULL;
    blob_cell_lock_test_sleep_ms = NULL;
    g_quota_mode = 0;
    g_quota_bytes = 0;
    g_L = NULL;
    made = mkdtemp(tmpl);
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
    g_store_b = g_store;
    g_store_b.Name = g_share;
    conn = &g_config.databases.connections[0];
    conn->name = g_db_name;
    conn->connection_name = g_db_name;
    conn->enabled = true;
    conn->blob_cell_quota_query_ref = 0;
    g_config.databases.connection_count = 1;
    app_config = &g_config;
    open_stores();
    blob_repo_set_executor(seam_execute);
    blob_set_free_space_fn(NULL);
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
}

void tearDown(void) {
    size_t i;

    if (g_L) {
        scripting_session_clear(g_L);
        H_lua_destroy_context(g_L);
        g_L = NULL;
        scripting_session_shutdown();
    }
    blob_cell_lock_wait_sec = g_saved_wait;
    blob_cell_lock_test_now_ms = NULL;
    blob_cell_lock_test_sleep_ms = NULL;
    app_config = g_saved_config;
    blob_repo_set_executor(NULL);
    blob_set_free_space_fn(NULL);
    blob_stores_open(NULL);
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
    if (g_root_b[0] != '\0') {
        remove_tree(g_root_b);
        g_root_b[0] = '\0';
    }
}

static void remove_tree(const char *path) {
    DIR *dir;
    struct dirent *ent;
    struct stat st;

    if (!path || lstat(path, &st) != 0) {
        return;
    }
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
        unlink(path);
        return;
    }
    dir = opendir(path);
    if (!dir) {
        return;
    }
    while ((ent = readdir(dir)) != NULL) {
        char child[PATH_MAX];

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        if (snprintf(child, sizeof(child), "%s/%s", path, ent->d_name) < (int)sizeof(child)) {
            remove_tree(child);
        }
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

static bool seam_lock(int query_ref, const json_t *strings, blob_repo_callback_fn callback,
                      void *user_data) {
    const json_t *value;
    const char *owner = NULL;
    const char *shown;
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
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, g_acquire_rows);
        return true;
    }
    if (query_ref != BLOB_QREF_CELL_LOCK_READ) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 1);
        return true;
    }
    shown = g_steal ? k_other : g_lock_owner;
    rows = json_array();
    row = json_object();
    if (!rows || !row) {
        json_decref(row);
        json_decref(rows);
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "lock", NULL, 0);
        return true;
    }
    json_object_set_new(row, "owner", json_string(shown));
    json_object_set_new(row, "expires_unix", json_integer(0));
    json_array_append_new(rows, row);
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
    json_decref(rows);
    return true;
}

static bool seam_quota(blob_repo_callback_fn callback, void *user_data) {
    json_t *rows = json_array();
    json_t *row = json_object();

    if (g_quota_mode == 1) {
        json_decref(rows);
        json_decref(row);
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "quota", NULL, 0);
        return true;
    }
    if (!rows || (g_quota_mode != 2 && !row)) {
        json_decref(row);
        json_decref(rows);
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "quota", NULL, 0);
        return true;
    }
    if (g_quota_mode == 2) {
        json_decref(row);
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
        json_decref(rows);
        return true;
    }
    if (g_quota_mode == 5) {
        json_object_set_new(row, "quota_bytes", json_string("500"));
    } else if (g_quota_mode == 6) {
        json_object_set_new(row, "quota_bytes", json_integer(-1));
    } else if (g_quota_mode != 4) {
        json_object_set_new(row, "quota_bytes", json_integer((json_int_t)g_quota_bytes));
    }
    json_array_append_new(rows, row);
    if (g_quota_mode == 3) {
        json_t *extra = json_object();

        if (extra) {
            json_object_set_new(extra, "quota_bytes", json_integer((json_int_t)g_quota_bytes));
            json_array_append_new(rows, extra);
        }
    }
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
    json_decref(rows);
    return true;
}

static QuotaRow *find_row(int32_t cell, const char *id) {
    int i;

    for (i = 0; i < ROW_MAX; i++) {
        if (g_rows[i].used && g_rows[i].cell == cell && strcmp(g_rows[i].id, id) == 0) {
            return &g_rows[i];
        }
    }
    return NULL;
}

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    json_error_t err;
    json_t *root;
    json_t *strings;
    json_t *integers;
    char id[BLOB_ID_TEXT_LEN + 1];
    int32_t cell = 0;

    id[0] = '\0';
    if (!database || !params_json || !callback) {
        return false;
    }
    if (query_ref == QUOTA_REF) {
        return seam_quota(callback, user_data);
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
        const char *text = json_is_string(id_value) ? json_string_value(id_value) : NULL;

        if (text) {
            blob_copy_text(id, sizeof(id), text);
        }
    }
    if (json_is_object(integers)) {
        json_t *cell_value = json_object_get(integers, "CELL_ID");

        if (json_is_integer(cell_value)) {
            cell = (int32_t)json_integer_value(cell_value);
        }
    }
    if (query_ref == BLOB_QREF_CELL_LOCK_ACQUIRE) {
        json_t *now_value = json_is_object(integers) ? json_object_get(integers, "NOW_UNIX") : NULL;
        json_t *exp_value = json_is_object(integers) ?
            json_object_get(integers, "EXPIRES_UNIX") : NULL;

        g_acquire_calls++;
        if (json_is_integer(now_value)) {
            g_now_unix = json_integer_value(now_value);
        }
        if (json_is_integer(exp_value)) {
            g_expires_unix = json_integer_value(exp_value);
        }
    }
    if (seam_lock(query_ref, strings, callback, user_data)) {
        json_decref(root);
        return true;
    }
    json_decref(root);
    if (query_ref == BLOB_QREF_CELL_REGISTER || query_ref == BLOB_QREF_REGISTER) {
        QuotaRow *found = find_row(cell, id);
        int affected = 0;

        if (!found) {
            int i;

            for (i = 0; i < ROW_MAX; i++) {
                if (!g_rows[i].used) {
                    found = &g_rows[i];
                    break;
                }
            }
            if (!found || !blob_copy_text(found->id, sizeof(found->id), id)) {
                blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "full", NULL, 0);
                return false;
            }
            found->used = true;
            found->cell = cell;
            affected = 1;
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, affected);
        return true;
    }
    {
        json_t *rows = json_array();

        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
        json_decref(rows);
    }
    return true;
}

static void open_stores(void) {
    g_config.blobs.Enabled = true;
    g_config.blobs.StoreCount = 1;
    g_config.blobs.Stores[0] = g_store;
    blob_stores_open(&g_config.blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
}

static void set_quota(int64_t bytes, int mode) {
    g_config.databases.connections[0].blob_cell_quota_query_ref = QUOTA_REF;
    g_quota_bytes = bytes;
    g_quota_mode = mode;
}

static BlobStatus put_store(const BlobStoreConfig *store, size_t index, int32_t cell,
                            const unsigned char *data, size_t n, BlobResult *out) {
    MemBody mem;
    BlobReader reader;

    memset(&mem, 0, sizeof(mem));
    mem.data = data;
    mem.len = n;
    reader.read = mem_read;
    reader.user = &mem;
    memset(out, 0, sizeof(*out));
    return blob_put_in(index, store, g_db_name, NULL, &reader, out, cell);
}

static bool cell_missing(const char *root, const char *name) {
    char path[PATH_MAX];
    struct stat st;

    return blob_join(path, sizeof(path), root, name) && lstat(path, &st) != 0 && errno == ENOENT;
}

static bool object_exists(const char *root, int32_t cell, const char *id) {
    char path[PATH_MAX];
    struct stat st;

    return blob_cell_object_path(root, cell, id, path, sizeof(path)) &&
           lstat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void test_binary_labels(void) {
    char label[BLOB_QUOTA_LABEL_MAX];

    TEST_ASSERT_TRUE(blob_format_binary_units(0, label, sizeof(label)));
    TEST_ASSERT_EQUAL_STRING("0 MB", label);
    TEST_ASSERT_TRUE(blob_format_binary_units(524288000LL, label, sizeof(label)));
    TEST_ASSERT_EQUAL_STRING("500 MB", label);
    TEST_ASSERT_TRUE(blob_format_binary_units(5368709120LL, label, sizeof(label)));
    TEST_ASSERT_EQUAL_STRING("5 GB", label);
    TEST_ASSERT_TRUE(blob_format_binary_units(1073741824LL, label, sizeof(label)));
    TEST_ASSERT_EQUAL_STRING("1 GB", label);
    TEST_ASSERT_TRUE(blob_format_binary_units(1048576LL, label, sizeof(label)));
    TEST_ASSERT_EQUAL_STRING("1 MB", label);
    TEST_ASSERT_FALSE(blob_format_binary_units(1, label, sizeof(label)));
    TEST_ASSERT_FALSE(blob_format_binary_units(-1, label, sizeof(label)));
}

static void test_usage_reports_label(void) {
    BlobResult result;
    BlobUsage usage;
    BlobApiCall call;
    BlobApiResponse response;
    json_t *quota;
    json_t *bytes;

    set_quota(524288000LL, 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    TEST_ASSERT_TRUE(result.created);
    blob_result_free(&result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_cell_report(0, &g_store, g_db_name, 1, &usage));
    TEST_ASSERT_EQUAL_INT64(1, usage.files);
    TEST_ASSERT_EQUAL_INT64((int64_t)sizeof(k_png), usage.bytes);
    TEST_ASSERT_EQUAL_INT64((int64_t)sizeof(k_png) + BLOB_OVERHEAD, usage.stored_bytes);
    TEST_ASSERT_TRUE(usage.has_quota);
    TEST_ASSERT_EQUAL_INT64(524288000LL, usage.quota_bytes);
    TEST_ASSERT_EQUAL_STRING("500 MB", usage.quota);

    memset(&call, 0, sizeof(call));
    memset(&response, 0, sizeof(response));
    call.method = "GET";
    call.path = "blob/mail/usage";
    call.database = g_db_name;
    call.cell = 1;
    blob_api_serve(&g_config.blobs, &call, &response);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, response.status);
    TEST_ASSERT_TRUE(response.private_cache);
    TEST_ASSERT_NOT_NULL(response.json);
    quota = json_object_get(response.json, "quota");
    bytes = json_object_get(response.json, "quota_bytes");
    TEST_ASSERT_TRUE(json_is_string(quota));
    TEST_ASSERT_EQUAL_STRING("500 MB", json_string_value(quota));
    TEST_ASSERT_TRUE(json_is_integer(bytes));
    TEST_ASSERT_EQUAL_INT64(524288000LL, (int64_t)json_integer_value(bytes));
    blob_api_response_free(&response);

    memset(&response, 0, sizeof(response));
    call.method = "POST";
    blob_api_serve(&g_config.blobs, &call, &response);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, response.status);
    blob_api_response_free(&response);
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static void test_exact_and_over_and_zero(void) {
    BlobResult result;
    BlobApiResponse response;

    set_quota((int64_t)sizeof(k_png), 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    TEST_ASSERT_TRUE(result.created);
    TEST_ASSERT_TRUE(object_exists(g_root, 1, result.id));
    blob_result_free(&result);

    memset(g_rows, 0, sizeof(g_rows));
    remove_tree(g_root);
    TEST_ASSERT_EQUAL_INT(0, mkdir(g_root, 0755));
    set_quota((int64_t)sizeof(k_png) - 1, 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_QUOTA,
                          put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(cell_missing(g_root, "1"));
    memset(&response, 0, sizeof(response));
    blob_api_from_status(&response, BLOB_STATUS_QUOTA);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INSUFFICIENT_STORAGE, response.status);
    TEST_ASSERT_EQUAL_STRING(BLOB_QUOTA_ERROR, json_string_value(json_object_get(response.json, "error")));
    TEST_ASSERT_EQUAL_STRING(BLOB_QUOTA_CODE, json_string_value(json_object_get(response.json, "code")));
    blob_api_response_free(&response);

    set_quota(0, 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_QUOTA,
                          put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(cell_missing(g_root, "1"));
}

static void test_duplicate_is_allowed_over_quota(void) {
    BlobResult result;
    char id[BLOB_ID_TEXT_LEN + 1];

    set_quota((int64_t)sizeof(k_png), 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    TEST_ASSERT_TRUE(blob_copy_text(id, sizeof(id), result.id));
    blob_result_free(&result);
    set_quota(0, 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    TEST_ASSERT_FALSE(result.created);
    TEST_ASSERT_EQUAL_STRING(id, result.id);
    blob_result_free(&result);
    TEST_ASSERT_TRUE(object_exists(g_root, 1, id));

    memset(g_rows, 0, sizeof(g_rows));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    TEST_ASSERT_TRUE(result.created);
    blob_result_free(&result);
}

static void test_query_failure_writes_nothing(void) {
    BlobResult result;
    int mode;

    for (mode = 1; mode <= 6; mode++) {
        set_quota(5368709120LL, mode);
        TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                              put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
        blob_result_free(&result);
        TEST_ASSERT_TRUE(cell_missing(g_root, "1"));
    }
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static void test_above_two_gib(void) {
    BlobResult result;
    BlobUsage usage;

    set_quota(5368709120LL, 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_cell_report(0, &g_store, g_db_name, 1, &usage));
    TEST_ASSERT_EQUAL_INT64(5368709120LL, usage.quota_bytes);
    TEST_ASSERT_EQUAL_STRING("5 GB", usage.quota);
}

static void test_busy_and_extend_and_stolen(void) {
    BlobResult result;

    set_quota(5368709120LL, 0);
    g_acquire_rows = 0;
    g_steal = 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY,
                          put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(cell_missing(g_root, "1"));

    g_steal = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    TEST_ASSERT_TRUE(result.created);
    blob_result_free(&result);

    remove_tree(g_root);
    TEST_ASSERT_EQUAL_INT(0, mkdir(g_root, 0755));
    memset(g_rows, 0, sizeof(g_rows));
    g_acquire_rows = 1;
    g_steal = 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY,
                          put_store(&g_store, 0, 1, k_short, sizeof(k_short), &result));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(cell_missing(g_root, "1"));
}

static void test_stores_sum_once_per_root(void) {
    BlobResult result;
    char tmpl[] = "/tmp/hblobqbXXXXXX";
    char *made;

    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root_b, sizeof(g_root_b), made));
    g_store_b.Root = g_root_b;
    g_config.blobs.StoreCount = 2;
    g_config.blobs.Stores[0] = g_store;
    g_config.blobs.Stores[1] = g_store_b;
    blob_stores_open(&g_config.blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(1));
    set_quota(20, 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          put_store(&g_store_b, 1, 1, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_QUOTA,
                          put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_TRUE(cell_missing(g_root, "1"));

    g_store_b.Root = g_root;
    g_config.blobs.Stores[1] = g_store_b;
    blob_stores_open(&g_config.blobs);
    set_quota((int64_t)sizeof(k_png) + (int64_t)sizeof(k_short), 0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_store(&g_store, 0, 1, k_png, sizeof(k_png), &result));
    blob_result_free(&result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          put_store(&g_store_b, 1, 1, k_short, sizeof(k_short), &result));
    TEST_ASSERT_TRUE(result.created);
    blob_result_free(&result);
}

static void test_lua_usage_and_quota(void) {
    BlobUsage usage;

    g_config.databases.connections[0].blob_cell = g_claim;
    set_quota(0, 0);
    g_L = H_lua_create_context_ex(k_mail_opt);
    TEST_ASSERT_NOT_NULL(g_L);
    H_lua_inject_job_params(g_L, k_db);
    TEST_ASSERT_TRUE(scripting_session_bind(g_L, 7, g_db_name,
                                            json_pack("{s:i}", "tree_id", 1)));
    lua_settop(g_L, 0);
    lua_getglobal(g_L, "H");
    lua_getfield(g_L, -1, "blob");
    lua_getfield(g_L, -1, "put");
    lua_pushstring(g_L, "mail");
    lua_pushlstring(g_L, (const char *)k_png, sizeof(k_png));
    TEST_ASSERT_EQUAL_INT(LUA_OK, lua_pcall(g_L, 2, 2, 0));
    TEST_ASSERT_TRUE(lua_isnil(g_L, -2));
    TEST_ASSERT_EQUAL_STRING(BLOB_QUOTA_ERROR, lua_tostring(g_L, -1));
    TEST_ASSERT_TRUE(cell_missing(g_root, "1"));

    set_quota(524288000LL, 0);
    lua_settop(g_L, 0);
    lua_getglobal(g_L, "H");
    lua_getfield(g_L, -1, "blob");
    lua_getfield(g_L, -1, "usage");
    lua_pushstring(g_L, "mail");
    TEST_ASSERT_EQUAL_INT(LUA_OK, lua_pcall(g_L, 1, 1, 0));
    TEST_ASSERT_TRUE(lua_istable(g_L, -1));
    lua_getfield(g_L, -1, "quota");
    TEST_ASSERT_EQUAL_STRING("500 MB", lua_tostring(g_L, -1));
    lua_pop(g_L, 1);
    lua_getfield(g_L, -1, "quota_bytes");
    TEST_ASSERT_EQUAL_INT64(524288000LL, (int64_t)lua_tointeger(g_L, -1));
    lua_pop(g_L, 1);
    lua_getfield(g_L, -1, "files");
    TEST_ASSERT_EQUAL_INT64(0, (int64_t)lua_tointeger(g_L, -1));
    lua_settop(g_L, 0);

    lua_getglobal(g_L, "H");
    lua_getfield(g_L, -1, "blob");
    lua_getfield(g_L, -1, "put");
    lua_pushstring(g_L, "mail");
    lua_pushlstring(g_L, (const char *)k_png, sizeof(k_png));
    TEST_ASSERT_EQUAL_INT(LUA_OK, lua_pcall(g_L, 2, 1, 0));
    TEST_ASSERT_TRUE(lua_istable(g_L, -1));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_cell_report(0, &g_store, g_db_name, 1, &usage));
    TEST_ASSERT_EQUAL_INT64((int64_t)sizeof(k_png), usage.bytes);
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static long long fake_now_ms(void) {
    return g_fake_ms;
}

static void fake_sleep_ms(int ms) {
    if (g_sleep_arm == 1 && g_sleep_count == 0) {
        g_acquire_rows = 1;
    }
    if (g_sleep_count < (int)(sizeof(g_sleep_log) / sizeof(g_sleep_log[0]))) {
        g_sleep_log[g_sleep_count] = ms;
    }
    g_sleep_count++;
    g_fake_ms += ms;
}

static void install_clock(void) {
    g_fake_ms = 0;
    g_sleep_count = 0;
    g_sleep_arm = 0;
    memset(g_sleep_log, 0, sizeof(g_sleep_log));
    blob_cell_lock_test_now_ms = fake_now_ms;
    blob_cell_lock_test_sleep_ms = fake_sleep_ms;
}

static void arm_busy(int wait_ms) {
    g_fake_ms = 0;
    g_sleep_count = 0;
    g_acquire_calls = 0;
    g_acquire_rows = 0;
    g_steal = 1;
    g_sleep_arm = 0;
    memset(g_sleep_log, 0, sizeof(g_sleep_log));
    g_config.blobs.CellLockTimingsSet = true;
    g_config.blobs.CellLockWaitMs = wait_ms;
}

static BlobStatus take_cell(void) {
    char owner[UUID_STR_LEN];

    return blob_cell_lock_take(g_db_name, 1, owner, sizeof(owner));
}

static void test_cell_lock_lease_configured(void) {
    char owner[UUID_STR_LEN];
    const int leases[] = {5, 30, 60, 3600};
    size_t i;

    blob_cell_lock_wait_sec = -1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_cell_lock_take(g_db_name, 1, owner, sizeof(owner)));
    TEST_ASSERT_EQUAL_INT(30, (int)(g_expires_unix - g_now_unix));
    TEST_ASSERT_TRUE(blob_cell_lock_release(g_db_name, 1, owner));

    blobs_config_apply_defaults(&g_config.blobs);
    for (i = 0; i < sizeof(leases) / sizeof(leases[0]); i++) {
        g_config.blobs.CellLockLeaseSeconds = leases[i];
        TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                              blob_cell_lock_take(g_db_name, 1, owner, sizeof(owner)));
        TEST_ASSERT_EQUAL_INT(leases[i], (int)(g_expires_unix - g_now_unix));
        TEST_ASSERT_TRUE(blob_cell_lock_release(g_db_name, 1, owner));
    }
    cleanup_blobs_config(&g_config.blobs);
}

static void test_cell_lock_wait_configured(void) {
    blob_cell_lock_wait_sec = -1;
    install_clock();

    arm_busy(0);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, take_cell());
    TEST_ASSERT_EQUAL_INT(1, g_acquire_calls);
    TEST_ASSERT_EQUAL_INT(0, g_sleep_count);

    arm_busy(120);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, take_cell());
    TEST_ASSERT_EQUAL_INT(120, (int)g_fake_ms);
    TEST_ASSERT_EQUAL_INT(3, g_sleep_count);
    TEST_ASSERT_EQUAL_INT(50, g_sleep_log[0]);
    TEST_ASSERT_EQUAL_INT(50, g_sleep_log[1]);
    TEST_ASSERT_EQUAL_INT(20, g_sleep_log[2]);

    arm_busy(2000);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, take_cell());
    TEST_ASSERT_EQUAL_INT(2000, (int)g_fake_ms);

    arm_busy(60000);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, take_cell());
    TEST_ASSERT_EQUAL_INT(60000, (int)g_fake_ms);
}

static void test_cell_lock_wait_then_success(void) {
    blob_cell_lock_wait_sec = -1;
    install_clock();
    arm_busy(2000);
    g_sleep_arm = 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, take_cell());
    TEST_ASSERT_EQUAL_INT(1, g_sleep_count);
    TEST_ASSERT_EQUAL_INT(50, g_sleep_log[0]);
}

static void test_cell_lock_test_override(void) {
    blob_cell_lock_wait_sec = -1;
    install_clock();
    arm_busy(60000);
    blob_cell_lock_wait_sec = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY, take_cell());
    TEST_ASSERT_EQUAL_INT(1, g_acquire_calls);
    TEST_ASSERT_EQUAL_INT(0, g_sleep_count);
}

static void test_cell_lock_zero_cell(void) {
    bool created = false;

    blob_cell_lock_wait_sec = -1;
    install_clock();
    g_config.blobs.CellLockTimingsSet = true;
    g_config.blobs.CellLockLeaseSeconds = 3600;
    g_config.blobs.CellLockWaitMs = 60000;
    g_acquire_calls = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_cell_register_writer(g_db_name, g_name, 0, k_cell_id,
                                                    8, "image/png", &created));
    TEST_ASSERT_TRUE(created);
    TEST_ASSERT_EQUAL_INT(0, g_acquire_calls);
    TEST_ASSERT_EQUAL_INT(0, g_sleep_count);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_binary_labels);
    RUN_TEST(test_usage_reports_label);
    RUN_TEST(test_exact_and_over_and_zero);
    RUN_TEST(test_duplicate_is_allowed_over_quota);
    RUN_TEST(test_query_failure_writes_nothing);
    RUN_TEST(test_above_two_gib);
    RUN_TEST(test_busy_and_extend_and_stolen);
    RUN_TEST(test_stores_sum_once_per_root);
    RUN_TEST(test_lua_usage_and_quota);
    RUN_TEST(test_cell_lock_lease_configured);
    RUN_TEST(test_cell_lock_wait_configured);
    RUN_TEST(test_cell_lock_wait_then_success);
    RUN_TEST(test_cell_lock_test_override);
    RUN_TEST(test_cell_lock_zero_cell);
    return UNITY_END();
}
