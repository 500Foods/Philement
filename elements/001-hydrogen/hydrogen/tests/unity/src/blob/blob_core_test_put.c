/*
 * Unity Test File: blob put, probe, and get
 *
 * The seam records that the object file exists before register runs.
 * A second put leaves one file. A get with no row does not open the file.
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

#define SEAM_MAX 16

typedef struct MemBody {
    const unsigned char *data;
    size_t len;
    size_t off;
    size_t chunk;
    int fail_at;
} MemBody;

typedef struct SeamCall {
    int query_ref;
    int byte_len;
    int affected;
    bool file_existed;
    bool saw_groups;
    char database[64];
    char id[BLOB_ID_TEXT_LEN + 1];
    char content_type[BLOB_CONTENT_TYPE_MAX + 1];
} SeamCall;

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static BlobStoreConfig g_store;
static BlobResult g_result;
static BlobResult g_extra;
static SeamCall g_calls[SEAM_MAX];
static int g_call_count;
static int g_created_left;
static int g_fail_left;
static bool g_duplicate;
static bool g_get_error;
static json_t *g_rows;
static bool g_hook_ran;
static BlobStatus g_inner_status;
static int64_t g_free_bytes;
static bool g_free_called;
static int g_mute_seen;

static DatabaseQueue g_queue;
static QueryTableCache g_cache_obj;
static QueryCacheEntry g_entry;
static QueryResult g_query_result;
static BlobRepoHooks g_hooks;
static bool g_return_queue;
static bool g_return_entry;
static bool g_make_id;
static bool g_submit_ok;
static bool g_result_null;
static int g_wait_rc;
static int g_wait_calls;
static int g_submit_calls;
static int g_seen_timeout;
static int g_seen_hint;
static int g_seen_submit_timeout;
static int g_id_seq;

static const char k_pdf[] = "%PDF-1.4\nhi\n";
static const char k_text[] = "accounts\n";
static const char k_other[] = "other-file\n";
static char g_sql_select[] = "select 1";
static char g_queue_medium[] = "medium";
static char g_queue_slow[] = "slow";
static char g_json_rows[] = "[]";
static char g_json_empty[] = "";
static char g_json_bad[] = "{not-json";
static char g_err_duplicate[] = "duplicate key value violates unique constraint 23505";
static char g_err_syntax[] = "syntax error near select";
static char g_root_relative[] = "relative";

static void remove_tree(const char *path);
static int count_regular(const char *path);
static int count_symlinks(const char *path);
static int tree_files(const char *rel);
static ssize_t mem_read(void *user, void *buf, size_t len);
static void mem_set(MemBody *mem, const void *data, size_t len, size_t chunk);
static BlobStatus put_mem(MemBody *mem, const char *expected);
static BlobStatus put_data(const void *data, size_t len, size_t chunk, const char *expected);
static void id_of(const void *data, size_t len, char *id, size_t id_len);
static bool object_of(const char *id, char *path, size_t path_len);
static void flip_last(const char *path);
static void set_rows(json_t *rows);
static void plant_row(const char *id_key, const char *id, const char *len_key,
                      int byte_len, bool as_string, const char *type_key, const char *type);
static void open_ready(void);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void on_busy(size_t index, void *user);
static int64_t fake_free(const char *root);
static bool mute_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static DatabaseQueue *hook_get_database(const DatabaseQueueManager *manager, const char *name);
static QueryCacheEntry *hook_lookup(const QueryTableCache *cache, int query_ref, const char *label);
static char *hook_query_id(void);
static bool hook_submit(const DatabaseQueue *queue, const DatabaseQuery *query);
static int hook_wait(const PendingQueryResult *pending, const char *label);
static QueryResult *hook_result(const PendingQueryResult *pending);
static void arm_hooks(void);
static bool run_default(BlobRepoCapture *cap, const char *params);
static void expect_register_invalid(const char *database, const char *id, int byte_len,
                                    const char *type);

static void test_blob_sniff_known_types(void);
static void test_blob_id_format_rejects(void);
static void test_blob_accept_body_limits(void);
static void test_blob_copy_and_json_helpers(void);
static void test_blob_take_row_shapes(void);
static void test_blob_free_space_paths(void);
static void test_blob_check_space(void);
static void test_blob_inflight_counter(void);
static void test_blob_repo_duplicate_marks(void);
static void test_blob_repo_capture_and_raw(void);
static void test_blob_repo_register_rejects(void);
static void test_blob_repo_fetch_failures(void);
static void test_blob_repo_fetch_results(void);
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
    char tmpl[] = "/tmp/hblobXXXXXX";
    char *made = mkdtemp(tmpl);

    memset(&g_store, 0, sizeof(g_store));
    memset(&g_result, 0, sizeof(g_result));
    memset(&g_extra, 0, sizeof(g_extra));
    g_root[0] = '\0';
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
    g_call_count = 0;
    g_created_left = 1;
    g_fail_left = 0;
    g_duplicate = false;
    g_get_error = false;
    g_hook_ran = false;
    g_inner_status = BLOB_STATUS_ERROR;
    g_free_called = false;
    blob_set_free_space_fn(NULL);
    blob_set_inflight_hook(NULL, NULL);
    blob_repo_set_hooks(NULL);
    blob_repo_set_executor(seam_execute);
}

void tearDown(void) {
    size_t i;

    blob_result_free(&g_result);
    blob_result_free(&g_extra);
    blob_set_free_space_fn(NULL);
    blob_set_inflight_hook(NULL, NULL);
    blob_repo_set_executor(NULL);
    blob_repo_set_hooks(NULL);
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
    json_decref(g_rows);
    g_rows = NULL;
    if (g_root[0] != '\0') {
        remove_tree(g_root);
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

static ssize_t mem_read(void *user, void *buf, size_t len) {
    MemBody *body = user;
    size_t n;

    if (!body || !buf) {
        return -1;
    }
    if (body->fail_at >= 0 && body->off >= (size_t)body->fail_at) {
        return -1;
    }
    if (body->off >= body->len || len == 0) {
        return 0;
    }
    n = body->len - body->off;
    if (n > len) {
        n = len;
    }
    if (body->chunk > 0 && n > body->chunk) {
        n = body->chunk;
    }
    memcpy(buf, body->data + body->off, n);
    body->off += n;
    return (ssize_t)n;
}

static void mem_set(MemBody *mem, const void *data, size_t len, size_t chunk) {
    memset(mem, 0, sizeof(*mem));
    mem->data = data;
    mem->len = len;
    mem->chunk = chunk;
    mem->fail_at = -1;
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

static void id_of(const void *data, size_t len, char *id, size_t id_len) {
    TEST_ASSERT_TRUE(blob_plaintext_id(data, len, id, id_len));
}

static bool object_of(const char *id, char *path, size_t path_len) {
    return blob_object_path(g_root, id, path, path_len);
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

static void set_rows(json_t *rows) {
    json_decref(g_rows);
    g_rows = rows;
}

static void plant_row(const char *id_key, const char *id, const char *len_key,
                      int byte_len, bool as_string, const char *type_key, const char *type) {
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

static void open_ready(void) {
    BlobsConfig config;

    memset(&config, 0, sizeof(config));
    config.Enabled = true;
    config.StoreCount = 1;
    config.Stores[0] = g_store;
    blob_stores_open(&config);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
}

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    json_error_t err;
    json_t *root;
    json_t *strings;
    json_t *integers;
    json_t *id_value;
    json_t *type_value;
    json_t *len_value;
    const char *id = NULL;
    const char *type_text = "";
    int byte_len = 0;

    if (!database || !params_json || !callback) {
        return false;
    }
    root = json_loads(params_json, 0, &err);
    if (!root) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_PARSE_ERROR, "bad params", NULL, 0);
        return false;
    }
    strings = json_object_get(root, "STRING");
    integers = json_object_get(root, "INTEGER");
    id_value = strings ? json_object_get(strings, "ID") : NULL;
    type_value = strings ? json_object_get(strings, "CONTENT_TYPE") : NULL;
    len_value = integers ? json_object_get(integers, "BYTE_LEN") : NULL;
    if (json_is_string(id_value)) {
        id = json_string_value(id_value);
    }
    if (json_is_string(type_value)) {
        type_text = json_string_value(type_value);
    }
    if (json_is_integer(len_value)) {
        byte_len = (int)json_integer_value(len_value);
    }
    if (g_call_count < SEAM_MAX) {
        SeamCall *call = &g_calls[g_call_count];
        char path[PATH_MAX];
        struct stat st;

        memset(call, 0, sizeof(*call));
        call->query_ref = query_ref;
        call->byte_len = byte_len;
        call->affected = -1;
        call->saw_groups = json_is_object(strings) && json_is_object(integers) &&
                           json_is_object(json_object_get(root, "BOOLEAN"));
        blob_copy_text(call->database, sizeof(call->database), database);
        blob_copy_text(call->id, sizeof(call->id), id);
        blob_copy_text(call->content_type, sizeof(call->content_type), type_text);
        if (id && object_of(id, path, sizeof(path)) &&
            lstat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            call->file_existed = true;
        }
        g_call_count++;
    }
    json_decref(root);

    if (query_ref == BLOB_QREF_GET) {
        json_t *rows = g_rows;
        bool owned = false;

        if (g_get_error) {
            blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "get failed", NULL, 0);
            return false;
        }
        if (!rows) {
            rows = json_array();
            owned = true;
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
        if (owned) {
            json_decref(rows);
        }
        return true;
    }
    if (g_fail_left > 0) {
        g_fail_left--;
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "insert failed", NULL, 0);
        return false;
    }
    if (g_duplicate) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_DUPLICATE, "duplicate key", NULL, 0);
        return true;
    }
    if (g_created_left > 0) {
        g_created_left--;
        if (g_call_count > 0) {
            g_calls[g_call_count - 1].affected = 1;
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 1);
        return true;
    }
    if (g_call_count > 0) {
        g_calls[g_call_count - 1].affected = 0;
    }
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 0);
    return true;
}

static void on_busy(size_t index, void *user) {
    BlobReader *reader = user;

    g_hook_ran = true;
    if (!reader || index >= BLOBS_MAX_STORES) {
        g_inner_status = BLOB_STATUS_ERROR;
        return;
    }
    g_inner_status = blob_put(index, &g_store, "acuranzo", NULL, reader, &g_extra);
}

static int64_t fake_free(const char *root) {
    g_free_called = true;
    if (!root || root[0] != '/') {
        return -1;
    }
    return g_free_bytes;
}

static bool mute_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    BlobRepoCapture *cap = user_data;

    g_mute_seen = (database ? 1 : 0) + query_ref + (params_json ? 1 : 0) +
                  (callback ? 1 : 0) + (cap ? 1 : 0);
    if (cap) {
        cap->called = false;
    }
    return false;
}

static DatabaseQueue *hook_get_database(const DatabaseQueueManager *manager, const char *name) {
    if (!name || name[0] == '\0') {
        return NULL;
    }
    if (manager != NULL && manager != global_queue_manager) {
        return NULL;
    }
    if (!g_return_queue) {
        return NULL;
    }
    return &g_queue;
}

static QueryCacheEntry *hook_lookup(const QueryTableCache *cache, int query_ref, const char *label) {
    if (!g_return_entry || !cache || query_ref <= 0 || !label || label[0] == '\0') {
        return NULL;
    }
    return &g_entry;
}

static char *hook_query_id(void) {
    char buf[32];
    int n;

    if (!g_make_id) {
        return NULL;
    }
    g_id_seq++;
    n = snprintf(buf, sizeof(buf), "blob-%d", g_id_seq);
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        return NULL;
    }
    return strdup(buf);
}

static bool hook_submit(const DatabaseQueue *queue, const DatabaseQuery *query) {
    g_submit_calls++;
    if (!queue || !query || !query->query_id || !query->query_template) {
        return false;
    }
    g_seen_hint = query->queue_type_hint;
    g_seen_submit_timeout = query->timeout_seconds;
    return g_submit_ok;
}

static int hook_wait(const PendingQueryResult *pending, const char *label) {
    g_wait_calls++;
    if (!pending || !label || label[0] == '\0') {
        return -1;
    }
    g_seen_timeout = pending->timeout_seconds;
    return g_wait_rc;
}

static QueryResult *hook_result(const PendingQueryResult *pending) {
    if (!pending || g_result_null) {
        return NULL;
    }
    return &g_query_result;
}

static void arm_hooks(void) {
    memset(&g_queue, 0, sizeof(g_queue));
    memset(&g_entry, 0, sizeof(g_entry));
    memset(&g_query_result, 0, sizeof(g_query_result));
    memset(&g_hooks, 0, sizeof(g_hooks));
    g_queue.query_cache = &g_cache_obj;
    g_entry.sql_template = g_sql_select;
    g_entry.queue_type = g_queue_medium;
    g_entry.timeout_seconds = 0;
    g_entry.query_ref = BLOB_QREF_REGISTER;
    g_return_queue = true;
    g_return_entry = true;
    g_make_id = true;
    g_submit_ok = true;
    g_result_null = true;
    g_wait_rc = 0;
    g_wait_calls = 0;
    g_submit_calls = 0;
    g_seen_timeout = -1;
    g_seen_hint = -1;
    g_seen_submit_timeout = -1;
    g_hooks.get_database = hook_get_database;
    g_hooks.lookup = hook_lookup;
    g_hooks.query_id = hook_query_id;
    g_hooks.submit = hook_submit;
    g_hooks.wait = hook_wait;
    g_hooks.result = hook_result;
    blob_repo_set_executor(NULL);
    blob_repo_set_hooks(&g_hooks);
}

static bool run_default(BlobRepoCapture *cap, const char *params) {
    memset(cap, 0, sizeof(*cap));
    return blob_repo_default_execute("acuranzo", BLOB_QREF_GET, params, blob_repo_capture, cap);
}

static void expect_register_invalid(const char *database, const char *id, int byte_len,
                                    const char *type) {
    BlobRepoCapture cap;

    memset(&cap, 0, sizeof(cap));
    g_call_count = 0;
    TEST_ASSERT_FALSE(blob_repo_register(database, id, byte_len, type, blob_repo_capture, &cap));
    TEST_ASSERT_TRUE(cap.called);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_INVALID_ARGS, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    json_decref(cap.data);
}

static void test_blob_sniff_known_types(void) {
    const unsigned char pdf[] = "%PDF-1.4";
    const unsigned char png[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    const unsigned char jpeg[] = { 0xFF, 0xD8, 0xFF, 0x00 };
    const unsigned char gif87[] = "GIF87a!!";
    const unsigned char gif89[] = "GIF89a!!";
    const unsigned char zip[] = { 'P', 'K', 0x03, 0x04 };
    const unsigned char text[] = "hello\t\n\r";
    const unsigned char bin[] = { 'h', 'i', 0x01 };

    TEST_ASSERT_EQUAL_STRING("application/pdf", blob_sniff_content_type(pdf, sizeof(pdf) - 1));
    TEST_ASSERT_EQUAL_STRING("image/png", blob_sniff_content_type(png, sizeof(png)));
    TEST_ASSERT_EQUAL_STRING("image/jpeg", blob_sniff_content_type(jpeg, sizeof(jpeg)));
    TEST_ASSERT_EQUAL_STRING("image/gif", blob_sniff_content_type(gif87, sizeof(gif87) - 1));
    TEST_ASSERT_EQUAL_STRING("image/gif", blob_sniff_content_type(gif89, sizeof(gif89) - 1));
    TEST_ASSERT_EQUAL_STRING("application/zip", blob_sniff_content_type(zip, sizeof(zip)));
    TEST_ASSERT_EQUAL_STRING("text/plain", blob_sniff_content_type(text, sizeof(text) - 1));
    TEST_ASSERT_EQUAL_STRING("application/octet-stream", blob_sniff_content_type(bin, sizeof(bin)));
    TEST_ASSERT_EQUAL_STRING("application/octet-stream", blob_sniff_content_type(NULL, 4));
    TEST_ASSERT_EQUAL_STRING("application/octet-stream", blob_sniff_content_type(pdf, 0));
    TEST_ASSERT_EQUAL_STRING("text/plain", blob_sniff_content_type((const unsigned char *)"%PDF", 4));
}

static void test_blob_id_format_rejects(void) {
    unsigned char digest[32];
    char id[BLOB_ID_TEXT_LEN + 1];
    char short_id[8];

    memset(digest, 0xab, sizeof(digest));
    TEST_ASSERT_FALSE(blob_id_format(NULL, id, sizeof(id)));
    TEST_ASSERT_FALSE(blob_id_format(digest, NULL, sizeof(id)));
    TEST_ASSERT_FALSE(blob_id_format(digest, short_id, sizeof(short_id)));
    TEST_ASSERT_FALSE(blob_id_format(digest, id, BLOB_ID_TEXT_LEN));
    TEST_ASSERT_TRUE(blob_id_format(digest, id, sizeof(id)));
    TEST_ASSERT_TRUE(blob_id_ok(id));
    TEST_ASSERT_EQUAL_INT(0, strncmp(id, "sha256:", 7));
}

static void test_blob_accept_body_limits(void) {
    MemBody mem;
    BlobReader reader;
    unsigned char *out = NULL;
    size_t out_len = 0;
    char id[BLOB_ID_TEXT_LEN + 1];
    char expect[BLOB_ID_TEXT_LEN + 1];
    const char exact[] = "abcd";
    const char over[] = "abcde";

    reader.read = mem_read;
    reader.user = &mem;
    id[0] = 'x';
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(NULL, 4, &out, &out_len, id));
    mem_set(&mem, exact, 0, 1);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(&reader, 4, &out, &out_len, id));
    mem_set(&mem, exact, 4, 1);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_accept_body(&reader, 4, &out, &out_len, id));
    TEST_ASSERT_EQUAL_INT(4, (int)out_len);
    id_of(exact, 4, expect, sizeof(expect));
    TEST_ASSERT_EQUAL_STRING(expect, id);
    explicit_bzero(out, out_len);
    free(out);
    out = NULL;
    mem_set(&mem, over, 5, 2);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_TOO_LARGE, blob_accept_body(&reader, 4, &out, &out_len, id));
    TEST_ASSERT_NULL(out);
    TEST_ASSERT_EQUAL_INT(0, id[0]);
    mem_set(&mem, over, 5, 1);
    mem.fail_at = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(&reader, 4, &out, &out_len, id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_accept_body(&reader, 0, &out, &out_len, id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_accept_body(&reader, BLOBS_MAX_BYTES_CEILING + 1, &out, &out_len, id));
}

static void test_blob_copy_and_json_helpers(void) {
    char dst[8];
    json_t *obj = json_object();
    json_t *num = json_integer(3);
    json_t *neg = json_integer(-1);
    json_t *text = json_string("9");
    json_t *bad = json_string("12x");
    json_t *blank = json_string("");
    json_t *spaced = json_string(" 3");
    json_t *huge = json_string("999999999999");
    int n = -1;

    TEST_ASSERT_FALSE(blob_copy_text(NULL, 4, "a"));
    TEST_ASSERT_FALSE(blob_copy_text(dst, 0, "a"));
    TEST_ASSERT_FALSE(blob_copy_text(dst, sizeof(dst), NULL));
    TEST_ASSERT_EQUAL_INT(0, dst[0]);
    TEST_ASSERT_FALSE(blob_copy_text(dst, 4, "hello"));
    TEST_ASSERT_EQUAL_INT(0, dst[0]);
    TEST_ASSERT_TRUE(blob_copy_text(dst, sizeof(dst), "mail"));
    TEST_ASSERT_EQUAL_STRING("mail", dst);

    json_object_set_new(obj, "Byte_Len", json_integer(7));
    TEST_ASSERT_NULL(blob_json_field(NULL, "byte_len"));
    TEST_ASSERT_NULL(blob_json_field(obj, NULL));
    TEST_ASSERT_EQUAL_INT(7, (int)json_integer_value(blob_json_field(obj, "byte_len")));
    TEST_ASSERT_NULL(blob_json_field(obj, "missing"));
    TEST_ASSERT_FALSE(blob_json_int(NULL, &n));
    TEST_ASSERT_FALSE(blob_json_int(num, NULL));
    TEST_ASSERT_TRUE(blob_json_int(num, &n));
    TEST_ASSERT_EQUAL_INT(3, n);
    TEST_ASSERT_FALSE(blob_json_int(neg, &n));
    TEST_ASSERT_TRUE(blob_json_int(text, &n));
    TEST_ASSERT_EQUAL_INT(9, n);
    TEST_ASSERT_FALSE(blob_json_int(bad, &n));
    TEST_ASSERT_FALSE(blob_json_int(blank, &n));
    TEST_ASSERT_FALSE(blob_json_int(spaced, &n));
    TEST_ASSERT_FALSE(blob_json_int(huge, &n));
    TEST_ASSERT_FALSE(blob_json_int(json_true(), &n));
    json_decref(obj);
    json_decref(num);
    json_decref(neg);
    json_decref(text);
    json_decref(bad);
    json_decref(blank);
    json_decref(spaced);
    json_decref(huge);
}

static void test_blob_take_row_shapes(void) {
    char good[BLOB_ID_TEXT_LEN + 1];
    char id[BLOB_ID_TEXT_LEN + 1];
    char type[BLOB_CONTENT_TYPE_MAX + 1];
    char tiny_id[4];
    char tiny_type[2];
    int n = 0;
    json_t *empty = json_array();
    json_t *bad_array = json_array();
    json_t *row;
    json_t *data;

    id_of(k_text, sizeof(k_text) - 1, good, sizeof(good));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_NONE, blob_take_row(NULL, id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_NONE, blob_take_row(json_null(), id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_NONE, blob_take_row(empty, id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(json_object(), id, sizeof(id), &n, type, sizeof(type)));
    json_array_append_new(bad_array, json_integer(1));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(bad_array, id, sizeof(id), &n, type, sizeof(type)));

    data = json_array();
    row = json_object();
    json_object_set_new(row, "id", json_string("not-an-id"));
    json_object_set_new(row, "byte_len", json_integer(1));
    json_object_set_new(row, "content_type", json_string("text/plain"));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    json_decref(data);

    data = json_array();
    row = json_object();
    json_object_set_new(row, "ID", json_string(good));
    json_object_set_new(row, "BYTE_LEN", json_string("0"));
    json_object_set_new(row, "CONTENT_TYPE", json_string("text/plain"));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    json_decref(data);

    data = json_array();
    row = json_object();
    json_object_set_new(row, "id", json_string(good));
    json_object_set_new(row, "byte_len", json_string("4"));
    json_object_set_new(row, "content_type", json_string(""));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    json_decref(data);

    data = json_array();
    row = json_object();
    json_object_set_new(row, "id", json_string(good));
    json_object_set_new(row, "byte_len", json_string("4"));
    json_object_set_new(row, "content_type", json_string("text/plain"));
    json_array_append_new(data, row);
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD,
                          blob_take_row(data, tiny_id, sizeof(tiny_id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_BAD,
                          blob_take_row(data, id, sizeof(id), &n, tiny_type, sizeof(tiny_type)));
    TEST_ASSERT_EQUAL_INT(BLOB_ROW_OK, blob_take_row(data, id, sizeof(id), &n, type, sizeof(type)));
    TEST_ASSERT_EQUAL_STRING(good, id);
    TEST_ASSERT_EQUAL_INT(4, n);
    TEST_ASSERT_EQUAL_STRING("text/plain", type);
    json_decref(data);
    json_decref(empty);
    json_decref(bad_array);
}

static void test_blob_free_space_paths(void) {
    char missing[PATH_MAX];

    TEST_ASSERT_TRUE(blob_free_space(g_root) >= 0);
    TEST_ASSERT_TRUE(blob_free_space(NULL) < 0);
    TEST_ASSERT_TRUE(blob_free_space("") < 0);
    TEST_ASSERT_TRUE(blob_join(missing, sizeof(missing), g_root, "no-such-dir"));
    TEST_ASSERT_TRUE(blob_free_space(missing) < 0);
}

static void test_blob_check_space(void) {
    g_store.MinFreeBytes = 0;
    g_free_called = false;
    blob_set_free_space_fn(fake_free);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_check_space(NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_check_space(&g_store));
    TEST_ASSERT_FALSE(g_free_called);
    g_store.MinFreeBytes = 100;
    g_free_bytes = -1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, blob_check_space(&g_store));
    g_free_bytes = 99;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_LOW_SPACE, blob_check_space(&g_store));
    g_free_bytes = 100;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, blob_check_space(&g_store));
    TEST_ASSERT_TRUE(g_free_called);
}

static void test_blob_inflight_counter(void) {
    TEST_ASSERT_FALSE(blob_inflight_acquire(BLOBS_MAX_STORES, 1));
    TEST_ASSERT_FALSE(blob_inflight_acquire(0, 0));
    blob_inflight_release(BLOBS_MAX_STORES);
    TEST_ASSERT_TRUE(blob_inflight_acquire(0, 1));
    TEST_ASSERT_FALSE(blob_inflight_acquire(0, 1));
    blob_inflight_release(0);
    blob_inflight_release(0);
    g_hook_ran = false;
    blob_set_inflight_hook(on_busy, NULL);
    blob_inflight_note(0);
    TEST_ASSERT_TRUE(g_hook_ran);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR, g_inner_status);
    blob_set_inflight_hook(NULL, NULL);
    g_hook_ran = false;
    blob_inflight_note(0);
    TEST_ASSERT_FALSE(g_hook_ran);
}

static void test_blob_repo_duplicate_marks(void) {
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate(NULL));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate(""));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate("primary"));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate("unique"));
    TEST_ASSERT_FALSE(blob_repo_error_is_duplicate("syntax error"));
    TEST_ASSERT_FALSE(blob_repo_has_text(NULL, "a"));
    TEST_ASSERT_FALSE(blob_repo_has_text("abc", NULL));
    TEST_ASSERT_FALSE(blob_repo_has_text("abc", ""));
    TEST_ASSERT_TRUE(blob_repo_has_text("Duplicate Key", "duplicate key"));
    TEST_ASSERT_FALSE(blob_repo_has_text("abc", "abcd"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("23505"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("SQL Server 2627"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("error 2601"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("SQL0803N"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("Duplicate Key value"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("Duplicate entry 'x' for key"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("UNIQUE CONSTRAINT blobs"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("unique key violation"));
    TEST_ASSERT_TRUE(blob_repo_error_is_duplicate("Violation of PRIMARY KEY constraint"));
}

static void test_blob_repo_capture_and_raw(void) {
    BlobRepoCapture cap;
    BlobRepoResult result;
    BlobRepoRaw raw;
    json_t *first = json_array();
    json_t *second = json_array();
    json_t *params;

    memset(&cap, 0, sizeof(cap));
    memset(&result, 0, sizeof(result));
    result.status = BLOB_REPO_OK;
    result.data = first;
    result.affected_rows = 1;
    blob_repo_capture(NULL, &cap);
    blob_repo_capture(&result, NULL);
    TEST_ASSERT_FALSE(cap.called);
    blob_repo_capture(&result, &cap);
    TEST_ASSERT_TRUE(cap.called);
    TEST_ASSERT_EQUAL_INT(1, cap.affected_rows);
    result.data = second;
    blob_repo_invoke(blob_repo_capture, &cap, BLOB_REPO_TIMEOUT, "late", second, 4);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_TIMEOUT, cap.status);
    TEST_ASSERT_EQUAL_INT(4, cap.affected_rows);
    blob_repo_invoke(NULL, NULL, BLOB_REPO_OK, NULL, NULL, 0);
    json_decref(cap.data);
    json_decref(first);
    json_decref(second);

    raw.error_message = strdup("e");
    raw.data_json = strdup("{}");
    TEST_ASSERT_NOT_NULL(raw.error_message);
    TEST_ASSERT_NOT_NULL(raw.data_json);
    raw.status = BLOB_REPO_QUERY_ERROR;
    raw.affected_rows = 3;
    blob_repo_raw_clear(&raw);
    TEST_ASSERT_NULL(raw.error_message);
    TEST_ASSERT_NULL(raw.data_json);
    TEST_ASSERT_EQUAL_INT(0, raw.affected_rows);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, raw.status);
    blob_repo_raw_clear(NULL);
    blob_repo_raw_clear(&raw);

    params = blob_repo_params();
    TEST_ASSERT_TRUE(json_is_object(json_object_get(params, "STRING")));
    TEST_ASSERT_TRUE(json_is_object(json_object_get(params, "INTEGER")));
    TEST_ASSERT_TRUE(json_is_object(json_object_get(params, "BOOLEAN")));
    json_decref(params);
    memset(&cap, 0, sizeof(cap));
    TEST_ASSERT_FALSE(blob_repo_execute_json("acuranzo", BLOB_QREF_REGISTER, NULL, blob_repo_capture, &cap));
    TEST_ASSERT_TRUE(cap.called);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_INVALID_ARGS, cap.status);
    TEST_ASSERT_TRUE(blob_repo_get_executor() == seam_execute);
    blob_repo_set_executor(NULL);
    TEST_ASSERT_TRUE(blob_repo_get_executor() == blob_repo_default_execute);
    blob_repo_set_executor(seam_execute);
}

static void test_blob_repo_register_rejects(void) {
    BlobRepoCapture cap;
    char id[BLOB_ID_TEXT_LEN + 1];
    char big[BLOB_CONTENT_TYPE_MAX + 2];

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    expect_register_invalid("", id, 1, "text/plain");
    expect_register_invalid(NULL, id, 1, "text/plain");
    expect_register_invalid("acuranzo", "sha256:nope", 1, "text/plain");
    expect_register_invalid("acuranzo", id, 0, "text/plain");
    expect_register_invalid("acuranzo", id, BLOBS_MAX_BYTES_CEILING + 1, "text/plain");
    expect_register_invalid("acuranzo", id, 1, "");
    expect_register_invalid("acuranzo", id, 1, NULL);
    memset(big, 'b', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    expect_register_invalid("acuranzo", id, 1, big);
    TEST_ASSERT_FALSE(blob_repo_register("acuranzo", id, 1, "text/plain", NULL, NULL));
    TEST_ASSERT_FALSE(blob_repo_get("", id, blob_repo_capture, &cap));

    memset(&cap, 0, sizeof(cap));
    g_call_count = 0;
    g_created_left = 1;
    TEST_ASSERT_TRUE(blob_repo_register("acuranzo", id, 12, "text/plain", blob_repo_capture, &cap));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_EQUAL_INT(1, cap.affected_rows);
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_calls[0].query_ref);
    TEST_ASSERT_EQUAL_STRING("acuranzo", g_calls[0].database);
    TEST_ASSERT_EQUAL_STRING(id, g_calls[0].id);
    TEST_ASSERT_EQUAL_STRING("text/plain", g_calls[0].content_type);
    TEST_ASSERT_EQUAL_INT(12, g_calls[0].byte_len);
    TEST_ASSERT_TRUE(g_calls[0].saw_groups);
    json_decref(cap.data);

    set_rows(json_array());
    memset(&cap, 0, sizeof(cap));
    g_call_count = 0;
    TEST_ASSERT_TRUE(blob_repo_get("acuranzo", id, blob_repo_capture, &cap));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_GET, g_calls[0].query_ref);
    TEST_ASSERT_EQUAL_INT(0, g_calls[0].byte_len);
    TEST_ASSERT_EQUAL_STRING("", g_calls[0].content_type);
    TEST_ASSERT_TRUE(g_calls[0].saw_groups);
    TEST_ASSERT_TRUE(json_is_array(cap.data));
    json_decref(cap.data);
}

static void test_blob_repo_fetch_failures(void) {
    BlobRepoCapture cap;
    BlobRepoRaw raw;
    bool ok;

    memset(&cap, 0, sizeof(cap));
    TEST_ASSERT_FALSE(blob_repo_default_execute("", BLOB_QREF_GET, "{}", blob_repo_capture, &cap));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, cap.status);
    TEST_ASSERT_FALSE(blob_repo_default_execute(NULL, BLOB_QREF_GET, "{}", blob_repo_capture, &cap));
    TEST_ASSERT_FALSE(blob_repo_fetch_live("acuranzo", BLOB_QREF_GET, "{}", 30, NULL));
    memset(&raw, 0, sizeof(raw));
    TEST_ASSERT_FALSE(blob_repo_fetch_live("", BLOB_QREF_GET, "{}", 30, &raw));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, raw.status);

    blob_repo_set_hooks(NULL);
    blob_repo_set_executor(NULL);
    memset(&cap, 0, sizeof(cap));
    ok = blob_repo_default_execute("no-such-database", BLOB_QREF_GET, "{}", blob_repo_capture, &cap);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, cap.status);

    arm_hooks();
    g_return_queue = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_NO_DATABASE, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_submit_calls);
    json_decref(cap.data);

    arm_hooks();
    g_queue.query_cache = NULL;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_NOT_FOUND, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_return_entry = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_NOT_FOUND, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_entry.sql_template = NULL;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_NOT_FOUND, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_make_id = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_SUBMIT_FAILED, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_submit_calls);
    json_decref(cap.data);

    arm_hooks();
    g_hooks.query_id = NULL;
    blob_repo_set_hooks(&g_hooks);
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_SUBMIT_FAILED, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_wait_calls);
    json_decref(cap.data);

    arm_hooks();
    g_submit_ok = false;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_SUBMIT_FAILED, cap.status);
    TEST_ASSERT_EQUAL_INT(0, g_wait_calls);
    json_decref(cap.data);

    arm_hooks();
    g_wait_rc = -1;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_TIMEOUT, cap.status);
    TEST_ASSERT_EQUAL_INT(1, g_wait_calls);
    json_decref(cap.data);
}

static void test_blob_repo_fetch_results(void) {
    BlobRepoCapture cap;

    arm_hooks();
    g_result_null = false;
    g_query_result.data_json = g_json_rows;
    g_query_result.affected_rows = 1;
    TEST_ASSERT_TRUE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_EQUAL_INT(1, cap.affected_rows);
    TEST_ASSERT_TRUE(json_is_array(cap.data));
    TEST_ASSERT_EQUAL_INT(30, g_seen_timeout);
    TEST_ASSERT_EQUAL_INT(DB_QUEUE_MEDIUM, g_seen_hint);
    json_decref(cap.data);

    arm_hooks();
    g_entry.timeout_seconds = 12;
    g_entry.queue_type = NULL;
    g_result_null = false;
    g_query_result.data_json = g_json_empty;
    g_query_result.affected_rows = 0;
    TEST_ASSERT_TRUE(run_default(&cap, NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_NULL(cap.data);
    TEST_ASSERT_EQUAL_INT(12, g_seen_timeout);
    TEST_ASSERT_EQUAL_INT(DB_QUEUE_MEDIUM, g_seen_hint);
    TEST_ASSERT_EQUAL_INT(12, g_seen_submit_timeout);
    json_decref(cap.data);

    arm_hooks();
    g_entry.queue_type = g_queue_slow;
    g_result_null = false;
    g_query_result.error_message = g_err_duplicate;
    TEST_ASSERT_TRUE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_DUPLICATE, cap.status);
    TEST_ASSERT_EQUAL_INT(DB_QUEUE_SLOW, g_seen_hint);
    json_decref(cap.data);

    arm_hooks();
    g_result_null = false;
    g_query_result.error_message = g_err_syntax;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_QUERY_ERROR, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_result_null = false;
    g_query_result.data_json = g_json_bad;
    TEST_ASSERT_FALSE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_PARSE_ERROR, cap.status);
    json_decref(cap.data);

    arm_hooks();
    g_hooks.result = NULL;
    blob_repo_set_hooks(&g_hooks);
    TEST_ASSERT_TRUE(run_default(&cap, "{}"));
    TEST_ASSERT_EQUAL_INT(BLOB_REPO_OK, cap.status);
    TEST_ASSERT_EQUAL_INT(0, cap.affected_rows);
    TEST_ASSERT_NULL(cap.data);
    json_decref(cap.data);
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, NULL, "acuranzo", NULL, &reader, &g_result));
    g_store.Root = g_root_relative;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.Root = g_root;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, &g_store, "", NULL, &reader, &g_result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, &g_store, "acuranzo", NULL, NULL, &g_result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, &g_store, "acuranzo", "sha256:zz", &reader, &g_result));
    g_store.MaxBytes = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.MaxBytes = BLOBS_MAX_BYTES_CEILING + 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.MaxBytes = 1024 * 1024;
    g_store.KeySet = false;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.KeySet = true;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN,
                          blob_put(3, &g_store, "acuranzo", NULL, &reader, &g_result));
    g_store.MaxConcurrent = 0;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_NULL(g_result.plain);
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(0, chmod(path, 0440));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_GET, g_calls[1].query_ref);
}

static void test_blob_get_returns_plaintext(void) {
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_pdf, sizeof(k_pdf) - 1, 3, NULL));
    plant_row("id", g_result.id, "byte_len", g_result.byte_len, false,
              "content_type", "application/pdf");
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_EQUAL_STRING("application/pdf", g_result.content_type);
    TEST_ASSERT_EQUAL_INT((int)(sizeof(k_pdf) - 1), (int)g_result.plain_len);
    TEST_ASSERT_EQUAL_MEMORY(k_pdf, g_result.plain, sizeof(k_pdf) - 1);
    TEST_ASSERT_FALSE(g_result.created);
}

static void test_blob_get_returns_stored_type(void) {
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    plant_row("ID", g_result.id, "Byte_Len", g_result.byte_len, true,
              "Content_Type", "image/png");
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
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
    plant_row("id", g_result.id, "byte_len", (int)(sizeof(k_text) - 1), false,
              "content_type", "text/plain");
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_FALSE(g_result.has_token);
    TEST_ASSERT_EQUAL_INT(0, (int)g_result.expires_at);
    TEST_ASSERT_EQUAL_STRING(id, g_result.id);
    TEST_ASSERT_EQUAL_STRING("mail", g_result.store);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
    g_store.ProbeMinBytes = len;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_probe(0, &g_store, NULL, id, len, false, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED,
                          blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_probe(0, &g_store, NULL, id, len, false, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED,
                          blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_probe(0, &g_store, "", id, len, true, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED,
                          blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
    TEST_ASSERT_TRUE(object_of(id, path, sizeof(path)));
    flip_last(path);
    g_store.ProbeMinBytes = 1;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_CONFLICT,
                          blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_EQUAL_INT(2, (int)st.st_size);
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, unlink(path));

    TEST_ASSERT_EQUAL_INT(0, symlink("absent-name", path));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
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
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_NOT_FOUND,
                          blob_probe(0, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_TRUE(g_result.has_token);
    TEST_ASSERT_FALSE(g_free_called);
}

static void test_blob_probe_refuses(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    int len = (int)(sizeof(k_text) - 1);

    id_of(k_text, sizeof(k_text) - 1, id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_probe(0, &g_store, "acuranzo", id, len, true, NULL));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_probe(0, &g_store, "acuranzo", "nope", len, true, &g_result));
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_ERROR,
                          blob_probe(0, &g_store, "acuranzo", id, 0, true, &g_result));
    g_store.MaxBytes = 4;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_TOO_LARGE,
                          blob_probe(0, &g_store, "acuranzo", id, 5, true, &g_result));
    g_store.MaxBytes = INT_MAX;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_TOO_LARGE,
                          blob_probe(0, &g_store, "acuranzo", id, BLOBS_MAX_BYTES_CEILING + 1, true, &g_result));
    g_store.MaxBytes = 1024 * 1024;
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_DOWN,
                          blob_probe(3, &g_store, "acuranzo", id, len, true, &g_result));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_EQUAL_INT(0, tree_files("sha256"));
}

static void test_blob_get_while_slot_held(void) {
    MemBody mem;
    BlobReader reader;

    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK, put_data(k_text, sizeof(k_text) - 1, 2, NULL));
    plant_row("id", g_result.id, "byte_len", g_result.byte_len, false,
              "content_type", "text/plain");
    g_store.MaxConcurrent = 1;
    TEST_ASSERT_TRUE(blob_inflight_acquire(0, g_store.MaxConcurrent));
    blob_result_free(&g_result);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_OK,
                          blob_get(0, &g_store, "acuranzo", g_calls[0].id, &g_result));
    TEST_ASSERT_NOT_NULL(g_result.plain);
    mem_set(&mem, k_other, sizeof(k_other) - 1, 2);
    reader.read = mem_read;
    reader.user = &mem;
    blob_result_free(&g_extra);
    TEST_ASSERT_EQUAL_INT(BLOB_STATUS_BUSY,
                          blob_put(0, &g_store, "acuranzo", NULL, &reader, &g_extra));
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
    TEST_ASSERT_EQUAL_INT(BLOB_PUBLISH_STORED,
                          blob_publish(&g_store, id, (const unsigned char *)k_text, (size_t)len));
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
    RUN_TEST(test_blob_sniff_known_types);
    RUN_TEST(test_blob_id_format_rejects);
    RUN_TEST(test_blob_accept_body_limits);
    RUN_TEST(test_blob_copy_and_json_helpers);
    RUN_TEST(test_blob_take_row_shapes);
    RUN_TEST(test_blob_free_space_paths);
    RUN_TEST(test_blob_check_space);
    RUN_TEST(test_blob_inflight_counter);
    RUN_TEST(test_blob_repo_duplicate_marks);
    RUN_TEST(test_blob_repo_capture_and_raw);
    RUN_TEST(test_blob_repo_register_rejects);
    RUN_TEST(test_blob_repo_fetch_failures);
    RUN_TEST(test_blob_repo_fetch_results);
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
