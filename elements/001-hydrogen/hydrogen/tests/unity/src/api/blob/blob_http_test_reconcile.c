/*
 * Unity Test File: blob reconcile HTTP
 *
 * POST /api/blob/{store}/reconcile requires AdminRoles.
 * The body is the failing rows only. Empty AdminRoles is 403.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/blob/blob_api.h>

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static char g_admin[] = "1";
static char g_blank[] = "";
static BlobsConfig g_blobs;
static BlobApiResponse g_response;
static json_t *g_rows;
static int g_list_calls;
static int g_query_ref;

static void remove_tree(const char *path);
static void fill_store(void);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void serve(const char *method, const char *path, const char *roles);
static const char *error_text(void);
static void plant(const void *data, size_t len, char *id, size_t id_len);
static void add_row(json_t *list, const char *id, int byte_len);

static void test_empty_admin_roles(void);
static void test_method_and_unknown_store(void);
static void test_down_store(void);
static void test_clean_array(void);
static void test_missing_row_omits_healthy(void);

void setUp(void) {
    char tmpl[] = "/tmp/hblobhttpXXXXXX";
    char *made;

    memset(&g_response, 0, sizeof(g_response));
    g_rows = NULL;
    g_list_calls = 0;
    g_query_ref = 0;
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    fill_store();
    blob_stores_open(&g_blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    blob_repo_set_executor(seam_execute);
}

void tearDown(void) {
    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    blob_repo_set_executor(NULL);
    blob_stores_open(NULL);
    json_decref(g_rows);
    g_rows = NULL;
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
    explicit_bzero(g_blobs.Stores[0].Key, sizeof(g_blobs.Stores[0].Key));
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
    store->ProbeMinBytes = 1;
    store->MinFreeBytes = 0;
    store->MaxConcurrent = 4;
    store->TempMaxAgeHours = 24;
    store->DirMode = 02775;
    store->FileMode = 0440;
    store->AdminRoles = g_admin;
}

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    (void)database;
    (void)params_json;
    g_list_calls++;
    g_query_ref = query_ref;
    if (!callback || query_ref != BLOB_QREF_LIST) {
        return false;
    }
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, g_rows, 0);
    return true;
}

static void serve(const char *method, const char *path, const char *roles) {
    BlobApiCall call;

    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    memset(&call, 0, sizeof(call));
    call.method = method;
    call.path = path;
    call.database = "demo";
    call.roles = roles;
    blob_api_serve(&g_blobs, &call, &g_response);
}

static const char *error_text(void) {
    json_t *value;

    if (!g_response.json || !json_is_object(g_response.json)) {
        return NULL;
    }
    value = json_object_get(g_response.json, "error");
    if (!json_is_string(value)) {
        return NULL;
    }
    return json_string_value(value);
}

static void plant(const void *data, size_t len, char *id, size_t id_len) {
    unsigned char cipher[128];
    size_t cipher_len = 0;
    char path[PATH_MAX];

    TEST_ASSERT_TRUE(blob_plaintext_id((const unsigned char *)data, len, id, id_len));
    TEST_ASSERT_TRUE(blob_encrypt(g_blobs.Stores[0].Key, (const unsigned char *)data, len,
                                 cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_TRUE(blob_mkdir_fanout(&g_blobs.Stores[0], id));
    TEST_ASSERT_TRUE(blob_object_path(g_root, id, path, sizeof(path)));
    TEST_ASSERT_TRUE(blob_write_ciphertext_file(path, cipher, cipher_len, 0440));
}

static void add_row(json_t *list, const char *id, int byte_len) {
    json_t *obj = json_object();

    TEST_ASSERT_NOT_NULL(obj);
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(obj, "id", json_string(id)));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(obj, "byte_len", json_integer(byte_len)));
    TEST_ASSERT_EQUAL_INT(0, json_array_append_new(list, obj));
}

static void test_empty_admin_roles(void) {
    g_blobs.Stores[0].AdminRoles = NULL;
    serve("POST", "blob/mail/reconcile", "1");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_FORBIDDEN, g_response.status);
    TEST_ASSERT_EQUAL_STRING("forbidden", error_text());
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);

    g_blobs.Stores[0].AdminRoles = g_blank;
    serve("POST", "blob/mail/reconcile", "1");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_FORBIDDEN, g_response.status);
    TEST_ASSERT_EQUAL_STRING("forbidden", error_text());
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);

    g_blobs.Stores[0].AdminRoles = g_admin;
    serve("POST", "blob/mail/reconcile", "2");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_FORBIDDEN, g_response.status);
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);
}

static void test_method_and_unknown_store(void) {
    TEST_ASSERT_TRUE(blob_api_immediate(BLOB_API_RECONCILE, "POST"));
    TEST_ASSERT_FALSE(blob_api_immediate(BLOB_API_RECONCILE, "GET"));
    TEST_ASSERT_FALSE(blob_api_immediate(BLOB_API_RECONCILE, NULL));

    serve("GET", "blob/mail/reconcile", "1");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_METHOD_NOT_ALLOWED, g_response.status);
    TEST_ASSERT_EQUAL_STRING("method", error_text());
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);

    serve("POST", "blob/other/reconcile", "1");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, g_response.status);
    TEST_ASSERT_EQUAL_STRING("not found", error_text());
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);
}

static void test_down_store(void) {
    blob_stores_open(NULL);
    serve("POST", "blob/mail/reconcile", "1");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_SERVICE_UNAVAILABLE, g_response.status);
    TEST_ASSERT_EQUAL_STRING("unavailable", error_text());
    TEST_ASSERT_EQUAL_INT(0, g_list_calls);
}

static void test_clean_array(void) {
    g_rows = json_array();
    serve("POST", "blob/mail/reconcile", "1");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_TRUE(json_is_array(g_response.json));
    TEST_ASSERT_EQUAL_size_t(0, json_array_size(g_response.json));
    TEST_ASSERT_EQUAL_INT(1, g_list_calls);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_LIST, g_query_ref);
}

static void test_missing_row_omits_healthy(void) {
    char missing_id[BLOB_ID_TEXT_LEN + 1];
    char healthy_id[BLOB_ID_TEXT_LEN + 1];
    const char gone[] = "gone";
    const char hello[] = "hello";
    json_t *list;
    json_t *row;
    char path[PATH_MAX];
    struct stat st;
    size_t i;

    TEST_ASSERT_TRUE(blob_plaintext_id((const unsigned char *)gone, sizeof(gone) - 1,
                                      missing_id, sizeof(missing_id)));
    plant(hello, sizeof(hello) - 1, healthy_id, sizeof(healthy_id));
    list = json_array();
    add_row(list, missing_id, 4);
    add_row(list, healthy_id, 5);
    json_decref(g_rows);
    g_rows = list;

    serve("POST", "blob/mail/reconcile", "1");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_TRUE(json_is_array(g_response.json));
    TEST_ASSERT_EQUAL_size_t(1, json_array_size(g_response.json));
    row = json_array_get(g_response.json, 0);
    TEST_ASSERT_EQUAL_STRING(missing_id, json_string_value(json_object_get(row, "id")));
    TEST_ASSERT_EQUAL_INT(4, (int)json_integer_value(json_object_get(row, "byte_len")));
    TEST_ASSERT_EQUAL_STRING("missing", json_string_value(json_object_get(row, "problem")));
    for (i = 0; i < json_array_size(g_response.json); i++) {
        json_t *item = json_array_get(g_response.json, i);
        const char *id = json_string_value(json_object_get(item, "id"));

        TEST_ASSERT_FALSE(id && strcmp(id, healthy_id) == 0);
    }
    TEST_ASSERT_TRUE(blob_object_path(g_root, healthy_id, path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, lstat(path, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_LIST, g_query_ref);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_empty_admin_roles);
    RUN_TEST(test_method_and_unknown_store);
    RUN_TEST(test_down_store);
    RUN_TEST(test_clean_array);
    RUN_TEST(test_missing_row_omits_healthy);
    return UNITY_END();
}
