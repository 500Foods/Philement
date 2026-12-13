/*
 * Shared fixture for the blob core Unity tests.
 *
 * blob_core_test_put.c and blob_core_test_repo.c both use this fixture.
 * The Unity glob builds every *_test*.c as its own binary, so the
 * fixture stays in a header. Each binary is one translation unit.
 * Every helper here is called from both of those files. A helper that
 * only one file calls stays in that file, because -Wunused-function
 * fails the build on a static function the file does not call.
 *
 * Each test file includes hydrogen.h and unity.h before this header.
 */

#ifndef BLOB_CORE_TEST_SUPPORT_H
#define BLOB_CORE_TEST_SUPPORT_H

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <dirent.h>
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

static void remove_tree(const char *path);
static bool object_of(const char *id, char *path, size_t path_len);
static ssize_t mem_read(void *user, void *buf, size_t len);
static void mem_set(MemBody *mem, const void *data, size_t len, size_t chunk);
static void id_of(const void *data, size_t len, char *id, size_t id_len);
static void set_rows(json_t *rows);
static void open_ready(void);
static bool seam_execute(const char *database, int query_ref, const char *params_json, blob_repo_callback_fn callback, void *user_data);
static void on_busy(size_t index, void *user);
static int64_t fake_free(const char *root);
static void blob_fixture_setup(void);
static void blob_fixture_teardown(void);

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

static bool object_of(const char *id, char *path, size_t path_len) {
    return blob_object_path(g_root, id, path, path_len);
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

static void id_of(const void *data, size_t len, char *id, size_t id_len) {
    TEST_ASSERT_TRUE(blob_plaintext_id(data, len, id, id_len));
}

static void set_rows(json_t *rows) {
    json_decref(g_rows);
    g_rows = rows;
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

static bool seam_execute(const char *database, int query_ref, const char *params_json, blob_repo_callback_fn callback, void *user_data) {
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

static void blob_fixture_setup(void) {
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

static void blob_fixture_teardown(void) {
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

#endif /* BLOB_CORE_TEST_SUPPORT_H */
