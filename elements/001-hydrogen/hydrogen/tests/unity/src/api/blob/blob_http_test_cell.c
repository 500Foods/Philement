/*
 * Unity Test File: blob HTTP cells
 *
 * Another cell's object and a missing object share one 404 body.
 * A token signed for one cell is refused by the other. Cache-Control
 * is private only when the call carries a positive cell.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/blob/blob_api.h>

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <jansson.h>

#include <unity/mocks/mock_libmicrohttpd.h>

#define ROW_MAX 8

typedef struct HttpRow {
    bool used;
    int32_t cell;
    int byte_len;
    char id[BLOB_ID_TEXT_LEN + 1];
    char type[80];
} HttpRow;

static const unsigned char k_png[] = {
    0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 'c', 'e', 'l', 'l'
};
static const unsigned char k_text[] = {
    'h', 'e', 'l', 'l', 'o', '-', 'c', 'e', 'l', 'l'
};
static const unsigned char k_other[] = { 'o', 't', 'h', 'e', 'r' };

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static char g_roles[] = "1";
static char g_secret[] = "blob-test-secret";
static char g_database[] = "Acuranzo";
static AppConfig *g_saved_config;
static AppConfig g_app;
static BlobsConfig g_blobs;
static BlobApiResponse g_response;
static HttpRow g_rows[ROW_MAX];
static int g_bad_ref;
static int g_last_ref;
static char g_lock_owner[UUID_STR_LEN];
static char g_seen_db[64];
static int g_conn_slot;

static void test_cells_hide_each_other(void);
static void test_put_token_is_cell_bound(void);
static void remove_tree(const char *path);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void fill_store(void);
static void serve(const char *method, const char *path, int32_t cell,
                  const char *token, const unsigned char *body, size_t len, time_t now);
static void object_url(const char *id, char *out, size_t out_len);
static void info_url(const char *id, char *out, size_t out_len);
static void copy_dump(char *dst, size_t dst_len);
static void assert_missing(bool private_cache);
static bool name_missing(const char *name);
static bool cell_file(int32_t cell, const char *id);
static void queue_cache(bool expect_private);

void setUp(void) {
    char tmpl[] = "/tmp/hblobhttpXXXXXX";
    char *made;
    int i;

    g_saved_config = app_config;
    memset(&g_app, 0, sizeof(g_app));
    app_config = &g_app;
    memset(&g_response, 0, sizeof(g_response));
    memset(g_rows, 0, sizeof(g_rows));
    memset(g_seen_db, 0, sizeof(g_seen_db));
    g_bad_ref = 0;
    g_last_ref = 0;
    g_lock_owner[0] = '\0';
    g_root[0] = '\0';
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    fill_store();
    blob_stores_open(&g_blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    blob_set_free_space_fn(NULL);
    blob_repo_set_executor(seam_execute);
    mock_mhd_reset_all();
    for (i = 0; i < 8; i++) {
        blob_inflight_release(0);
    }
}

void tearDown(void) {
    int i;

    app_config = g_saved_config;
    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    blob_repo_set_executor(NULL);
    blob_set_free_space_fn(NULL);
    for (i = 0; i < 8; i++) {
        blob_inflight_release(0);
    }
    blob_stores_open(NULL);
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
    explicit_bzero(g_blobs.Stores[0].Key, sizeof(g_blobs.Stores[0].Key));
    mock_mhd_reset_all();
}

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

static HttpRow *find_row(int32_t cell, const char *id) {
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
    blob_copy_text(g_seen_db, sizeof(g_seen_db), database);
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
        HttpRow *found = id[0] != '\0' ? find_row(cell, id) : NULL;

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
    if (query_ref == BLOB_QREF_REGISTER || query_ref == BLOB_QREF_CELL_REGISTER) {
        HttpRow *found = find_row(cell, id);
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

    {
        json_t *rows = json_array();

        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
        json_decref(rows);
    }
    return true;
}

static void fill_store(void) {
    BlobStoreConfig *store;

    memset(&g_blobs, 0, sizeof(g_blobs));
    g_blobs.Enabled = true;
    g_blobs.StoreCount = 1;
    store = &g_blobs.Stores[0];
    store->Name = g_name;
    store->Root = g_root;
    memset(store->Key, 'A', sizeof(store->Key));
    store->KeySet = true;
    store->MaxBytes = 1024 * 1024;
    store->ProbeMinBytes = 1048576;
    store->MinFreeBytes = 0;
    store->MaxConcurrent = 4;
    store->TempMaxAgeHours = 24;
    store->DirMode = 02775;
    store->FileMode = 0440;
    store->WriteRoles = g_roles;
}

static void serve(const char *method, const char *path, int32_t cell,
                  const char *token, const unsigned char *body, size_t len, time_t now) {
    BlobApiCall call;

    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    memset(&call, 0, sizeof(call));
    call.method = method;
    call.path = path;
    call.database = g_database;
    call.roles = g_roles;
    call.secret = g_secret;
    call.blob_token = token;
    call.body = body;
    call.body_len = len;
    call.now = now;
    call.cell = cell;
    blob_api_serve(&g_blobs, &call, &g_response);
}

static void object_url(const char *id, char *out, size_t out_len) {
    int wrote = snprintf(out, out_len, "blob/mail/%s", id + strlen(BLOB_ID_PREFIX));

    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < out_len);
}

static void info_url(const char *id, char *out, size_t out_len) {
    int wrote = snprintf(out, out_len, "blob/mail/%s/info", id + strlen(BLOB_ID_PREFIX));

    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < out_len);
}

static void copy_dump(char *dst, size_t dst_len) {
    char *text = json_dumps(g_response.json, JSON_COMPACT);

    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_TRUE(strlen(text) < dst_len);
    memcpy(dst, text, strlen(text) + 1);
    free(text);
}

static void assert_missing(bool private_cache) {
    char dump[80];

    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, g_response.status);
    copy_dump(dump, sizeof(dump));
    TEST_ASSERT_EQUAL_STRING("{\"error\":\"not found\"}", dump);
    if (private_cache) {
        TEST_ASSERT_TRUE(g_response.private_cache);
    } else {
        TEST_ASSERT_FALSE(g_response.private_cache);
    }
}

static bool name_missing(const char *name) {
    char path[PATH_MAX];
    struct stat st;

    if (!blob_join(path, sizeof(path), g_root, name)) {
        return false;
    }
    return lstat(path, &st) != 0 && errno == ENOENT;
}

static bool cell_file(int32_t cell, const char *id) {
    char path[PATH_MAX];
    struct stat st;
    bool ok;

    if (cell == 0) {
        ok = blob_object_path(g_root, id, path, sizeof(path));
    } else {
        ok = blob_cell_object_path(g_root, cell, id, path, sizeof(path));
    }
    return ok && lstat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void queue_cache(bool expect_private) {
    struct MHD_Connection *conn = (struct MHD_Connection *)&g_conn_slot;

    mock_mhd_reset_all();
    TEST_ASSERT_EQUAL_INT((int)MHD_YES, (int)blob_api_queue(conn, &g_response));
    if (expect_private) {
        TEST_ASSERT_TRUE(mock_mhd_header_was_added("Cache-Control", "private, no-store"));
    } else {
        TEST_ASSERT_FALSE(mock_mhd_header_was_added("Cache-Control", "private, no-store"));
    }
}

static void test_cells_hide_each_other(void) {
    char png_id[BLOB_ID_TEXT_LEN + 1];
    char other_id[BLOB_ID_TEXT_LEN + 1];
    char legacy_id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char info[180];
    char body[180];
    char first[160];
    char second[160];
    const char *got;
    json_t *created;

    TEST_ASSERT_TRUE(blob_plaintext_id(k_png, sizeof(k_png), png_id, sizeof(png_id)));
    TEST_ASSERT_TRUE(blob_plaintext_id(k_other, sizeof(k_other), other_id, sizeof(other_id)));
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":%d}", png_id, (int)sizeof(k_png));
    serve("POST", "blob/mail/probe", 2, NULL, (const unsigned char *)body, strlen(body), 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, g_response.status);
    TEST_ASSERT_TRUE(g_response.private_cache);
    copy_dump(first, sizeof(first));
    TEST_ASSERT_NULL(strstr(first, "token"));
    TEST_ASSERT_TRUE(name_missing("2"));

    object_url(png_id, path, sizeof(path));
    serve("PUT", path, 1, NULL, k_png, sizeof(k_png), 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    created = json_object_get(g_response.json, "created");
    TEST_ASSERT_TRUE(json_is_true(created));
    TEST_ASSERT_EQUAL_STRING("image/png",
                             json_string_value(json_object_get(g_response.json, "content_type")));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_REGISTER, g_last_ref);
    TEST_ASSERT_EQUAL_STRING(g_database, g_seen_db);
    TEST_ASSERT_TRUE(cell_file(1, png_id));
    TEST_ASSERT_TRUE(name_missing("2"));

    serve("POST", "blob/mail/probe", 2, NULL, (const unsigned char *)body, strlen(body), 0);
    copy_dump(second, sizeof(second));
    TEST_ASSERT_EQUAL_STRING(first, second);
    TEST_ASSERT_TRUE(g_response.private_cache);
    TEST_ASSERT_TRUE(name_missing("2"));

    serve("GET", path, 2, NULL, NULL, 0, 0);
    assert_missing(true);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_GET, g_last_ref);
    object_url(other_id, path, sizeof(path));
    serve("GET", path, 2, NULL, NULL, 0, 0);
    assert_missing(true);
    info_url(png_id, info, sizeof(info));
    serve("GET", info, 2, NULL, NULL, 0, 0);
    assert_missing(true);
    info_url(other_id, info, sizeof(info));
    serve("GET", info, 2, NULL, NULL, 0, 0);
    assert_missing(true);

    object_url(png_id, path, sizeof(path));
    serve("GET", path, 1, NULL, NULL, 0, 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_EQUAL_UINT(sizeof(k_png), g_response.nbytes);
    TEST_ASSERT_EQUAL_MEMORY(k_png, g_response.bytes, sizeof(k_png));
    TEST_ASSERT_EQUAL_STRING("image/png", g_response.content_type);
    TEST_ASSERT_TRUE(g_response.private_cache);
    queue_cache(true);

    serve("GET", path, 0, NULL, NULL, 0, 0);
    assert_missing(false);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_GET, g_last_ref);

    TEST_ASSERT_TRUE(blob_plaintext_id(k_text, sizeof(k_text), legacy_id, sizeof(legacy_id)));
    object_url(legacy_id, path, sizeof(path));
    serve("PUT", path, 0, NULL, k_text, sizeof(k_text), 0);
    got = json_string_value(json_object_get(g_response.json, "id"));
    TEST_ASSERT_EQUAL_STRING(legacy_id, got);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_last_ref);
    TEST_ASSERT_TRUE(cell_file(0, legacy_id));
    serve("GET", path, 0, NULL, NULL, 0, 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_FALSE(g_response.private_cache);
    TEST_ASSERT_EQUAL_MEMORY(k_text, g_response.bytes, sizeof(k_text));
    queue_cache(false);
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static void test_put_token_is_cell_bound(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char good[BLOB_API_TOKEN_MAX];
    char bad[BLOB_API_TOKEN_MAX];
    time_t exp = 1700000900;
    time_t now = exp - 10;
    json_t *error;

    g_blobs.Stores[0].ProbeMinBytes = 1;
    TEST_ASSERT_TRUE(blob_plaintext_id(k_text, sizeof(k_text), id, sizeof(id)));
    object_url(id, path, sizeof(path));
    TEST_ASSERT_TRUE(blob_api_token_sign_for(g_database, 2, g_secret, g_name, id,
                                             (int)sizeof(k_text), exp, bad, sizeof(bad)));
    serve("PUT", path, 1, bad, k_text, sizeof(k_text), now);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_FORBIDDEN, g_response.status);
    error = json_object_get(g_response.json, "error");
    TEST_ASSERT_EQUAL_STRING("forbidden", json_string_value(error));
    TEST_ASSERT_NULL(json_object_get(g_response.json, "code"));
    TEST_ASSERT_TRUE(g_response.private_cache);
    TEST_ASSERT_FALSE(cell_file(1, id));
    TEST_ASSERT_TRUE(name_missing("1"));
    TEST_ASSERT_TRUE(name_missing("2"));

    TEST_ASSERT_TRUE(blob_api_token_sign_for(g_database, 1, g_secret, g_name, id,
                                             (int)sizeof(k_text), exp, good, sizeof(good)));
    serve("PUT", path, 1, good, k_text, sizeof(k_text), now);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(g_response.json, "created")));
    TEST_ASSERT_EQUAL_STRING("text/plain",
                             json_string_value(json_object_get(g_response.json, "content_type")));
    TEST_ASSERT_TRUE(g_response.private_cache);
    TEST_ASSERT_TRUE(cell_file(1, id));
    TEST_ASSERT_TRUE(name_missing("2"));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_REGISTER, g_last_ref);
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_cells_hide_each_other);
    RUN_TEST(test_put_token_is_cell_bound);
    return UNITY_END();
}
