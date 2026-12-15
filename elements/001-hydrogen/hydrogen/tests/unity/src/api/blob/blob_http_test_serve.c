/*
 * Unity Test File: blob REST serve
 *
 * Calls blob_api_serve and the upload helpers. No live socket and no
 * live engine. The repository seam stands in for QueryRef 181 and 182.
 * ProbeMinBytes is 8 so a two-byte put is small and an eight-byte put
 * needs a token.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/blob/blob_api.h>

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void mock_mhd_reset_all(void);
void mock_mhd_set_create_response_should_fail(bool should_fail);
unsigned int mock_mhd_get_last_status_code(void);

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static char g_roles[80];
static char g_secret[] = "blob-test-secret";
static AppConfig g_app;
static BlobsConfig g_blobs;
static BlobApiResponse g_response;
static json_t *g_rows;
static int g_call_count;
static int g_created_left;

static const char k_small[] = "ab";
static const char k_large[] = "abcdefgh";

static void remove_tree(const char *path);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void fill_store(void);
static const char *error_text(void);
static void expect_error(unsigned int status, const char *reason);
static void expect_created(bool created, int byte_len);
static void id_of(const unsigned char *data, size_t len, char *id, size_t id_len);
static void object_url(const char *id, char *out, size_t out_len);
static bool file_there(const char *id);
static void serve(const char *method, const char *path, const char *database,
                  const char *roles, const char *token, const unsigned char *body,
                  size_t len, time_t now);
static void put_small(char *id, size_t id_len, char *path, size_t path_len);
static void set_small_row(const char *id, const char *created_at);
static int64_t fake_free(const char *root);

static void test_large_put_without_token(void);
static void test_small_put_created(void);
static void test_small_put_ignores_token(void);
static void test_second_put_one_file(void);
static void test_empty_roles_put(void);
static void test_role_prefix_rejected(void);
static void test_listed_role_allowed(void);
static void test_empty_body(void);
static void test_oversize_put(void);
static void test_id_mismatch(void);
static void test_probe_small_miss(void);
static void test_probe_large_miss_then_put(void);
static void test_tampered_token(void);
static void test_expired_token(void);
static void test_other_store_token(void);
static void test_probe_oversize(void);
static void test_probe_bad_json(void);
static void test_probe_hit_without_writer(void);
static void test_probe_hit_with_writer(void);
static void test_down_store(void);
static void test_size_conflict(void);
static void test_low_space(void);
static void test_busy(void);
static void test_info_four_fields(void);
static void test_get_without_role(void);
static void test_get_missing_row(void);
static void test_unknown_store(void);
static void test_bad_method(void);
static void test_empty_database(void);
static void test_created_at_copies(void);
static void test_upload_limits(void);
static void test_upload_token_and_release(void);
static void test_handler_guards(void);
static void test_mhd_adapter(void);

void setUp(void) {
    app_config = NULL;
    char tmpl[] = "/tmp/hblobapiXXXXXX";
    char *made;
    int i;

    memset(&g_response, 0, sizeof(g_response));
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    fill_store();
    blob_stores_open(&g_blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    g_call_count = 0;
    g_created_left = 1;
    blob_set_free_space_fn(NULL);
    blob_repo_set_executor(seam_execute);
    for (i = 0; i < 8; i++) {
        blob_inflight_release(0);
    }
}

void tearDown(void) {
    int i;

    app_config = NULL;
    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    blob_repo_set_executor(NULL);
    blob_set_free_space_fn(NULL);
    for (i = 0; i < 8; i++) {
        blob_inflight_release(0);
    }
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

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    (void)database;
    (void)params_json;
    g_call_count++;
    if (query_ref == BLOB_QREF_GET) {
        json_t *rows = g_rows;
        bool owned = false;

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
    if (g_created_left > 0) {
        g_created_left--;
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 1);
        return true;
    }
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 0);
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
    store->MaxBytes = 64;
    store->ProbeMinBytes = 8;
    store->MinFreeBytes = 0;
    store->MaxConcurrent = 4;
    store->TempMaxAgeHours = 24;
    store->DirMode = 02775;
    store->FileMode = 0440;
    strcpy(g_roles, "1");
    store->WriteRoles = g_roles;
}

static const char *error_text(void) {
    json_t *value;

    if (!g_response.json) {
        return NULL;
    }
    value = json_object_get(g_response.json, "error");
    if (!json_is_string(value)) {
        return NULL;
    }
    return json_string_value(value);
}

static void expect_error(unsigned int status, const char *reason) {
    TEST_ASSERT_EQUAL_UINT(status, g_response.status);
    TEST_ASSERT_EQUAL_STRING(reason, error_text());
    TEST_ASSERT_NULL(g_response.bytes);
}

static void expect_created(bool created, int byte_len) {
    json_t *obj = g_response.json;

    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_NOT_NULL(obj);
    TEST_ASSERT_EQUAL_INT(4, (int)json_object_size(obj));
    TEST_ASSERT_EQUAL_INT(byte_len, (int)json_integer_value(json_object_get(obj, "byte_len")));
    TEST_ASSERT_EQUAL_STRING("text/plain", json_string_value(json_object_get(obj, "content_type")));
    if (created) {
        TEST_ASSERT_TRUE(json_is_true(json_object_get(obj, "created")));
    } else {
        TEST_ASSERT_TRUE(json_is_false(json_object_get(obj, "created")));
    }
}

static void id_of(const unsigned char *data, size_t len, char *id, size_t id_len) {
    TEST_ASSERT_TRUE(blob_plaintext_id(data, len, id, id_len));
}

static void object_url(const char *id, char *out, size_t out_len) {
    int wrote = snprintf(out, out_len, "blob/mail/%s", id + strlen(BLOB_ID_PREFIX));

    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < out_len);
}

static bool file_there(const char *id) {
    char path[PATH_MAX];
    struct stat st;

    if (!blob_object_path(g_root, id, path, sizeof(path))) {
        return false;
    }
    return lstat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void serve(const char *method, const char *path, const char *database,
                  const char *roles, const char *token, const unsigned char *body,
                  size_t len, time_t now) {
    BlobApiCall call;

    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    memset(&call, 0, sizeof(call));
    call.method = method;
    call.path = path;
    call.database = database;
    call.roles = roles;
    call.secret = g_secret;
    call.blob_token = token;
    call.body = body;
    call.body_len = len;
    call.now = now;
    blob_api_serve(&g_blobs, &call, &g_response);
}

static void put_small(char *id, size_t id_len, char *path, size_t path_len) {
    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, id_len);
    object_url(id, path, path_len);
    serve("PUT", path, "acuranzo", "1", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_created(true, 2);
}

static void set_small_row(const char *id, const char *created_at) {
    json_t *rows = json_array();
    json_t *row = json_object();

    json_decref(g_rows);
    json_object_set_new(row, "id", json_string(id));
    json_object_set_new(row, "byte_len", json_integer(2));
    json_object_set_new(row, "content_type", json_string("text/plain"));
    json_object_set_new(row, "created_at", json_string(created_at));
    json_array_append_new(rows, row);
    g_rows = rows;
}

static int64_t fake_free(const char *root) {
    (void)root;
    return 0;
}

static void test_large_put_without_token(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL,
          (const unsigned char *)k_large, sizeof(k_large) - 1, 0);
    expect_error(MHD_HTTP_FORBIDDEN, "forbidden");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_FALSE(file_there(id));
}

static void test_small_put_created(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    put_small(id, sizeof(id), path, sizeof(path));
    TEST_ASSERT_EQUAL_STRING(id, json_string_value(json_object_get(g_response.json, "id")));
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
    TEST_ASSERT_TRUE(file_there(id));
}

static void test_small_put_ignores_token(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", "not-a-token",
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_created(true, 2);
    TEST_ASSERT_TRUE(file_there(id));
}

static void test_second_put_one_file(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    put_small(id, sizeof(id), path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_created(false, 2);
    TEST_ASSERT_TRUE(file_there(id));
}

static void test_empty_roles_put(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    g_roles[0] = '\0';
    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_error(MHD_HTTP_FORBIDDEN, "forbidden");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_FALSE(file_there(id));
}

static void test_role_prefix_rejected(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "11", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_error(MHD_HTTP_FORBIDDEN, "forbidden");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_listed_role_allowed(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    strcpy(g_roles, "mail-writer");
    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "mail-writer", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_created(true, 2);
}

static void test_empty_body(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL, NULL, 0, 0);
    expect_error(MHD_HTTP_BAD_REQUEST, "bad request");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_oversize_put(void) {
    unsigned char body[65];
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    memset(body, 'x', sizeof(body));
    memcpy(id, BLOB_ID_PREFIX, strlen(BLOB_ID_PREFIX));
    memset(id + strlen(BLOB_ID_PREFIX), 'a', BLOB_ID_HEX_LEN);
    id[BLOB_ID_TEXT_LEN] = '\0';
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL, body, sizeof(body), 0);
    expect_error(MHD_HTTP_CONTENT_TOO_LARGE, "too large");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_id_mismatch(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    memcpy(id, BLOB_ID_PREFIX, strlen(BLOB_ID_PREFIX));
    memset(id + strlen(BLOB_ID_PREFIX), 'a', BLOB_ID_HEX_LEN);
    id[BLOB_ID_TEXT_LEN] = '\0';
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_error(MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
    TEST_ASSERT_FALSE(file_there(id));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_probe_small_miss(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char body[160];

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":2}", id);
    serve("POST", "blob/mail/probe", "acuranzo", "1", NULL,
          (const unsigned char *)body, strlen(body), 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, g_response.status);
    TEST_ASSERT_NULL(json_object_get(g_response.json, "error"));
    TEST_ASSERT_NULL(json_object_get(g_response.json, "token"));
    TEST_ASSERT_NULL(json_object_get(g_response.json, "expires_at"));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_probe_large_miss_then_put(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char body[160];
    char token[BLOB_API_TOKEN_MAX];
    const char *got;
    json_int_t expires;
    time_t now;

    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":8}", id);
    serve("POST", "blob/mail/probe", "acuranzo", NULL, NULL,
          (const unsigned char *)body, strlen(body), 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, g_response.status);
    TEST_ASSERT_NULL(json_object_get(g_response.json, "error"));
    TEST_ASSERT_EQUAL_STRING(id, json_string_value(json_object_get(g_response.json, "id")));
    got = json_string_value(json_object_get(g_response.json, "token"));
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_TRUE(blob_copy_text(token, sizeof(token), got));
    TEST_ASSERT_TRUE(json_is_integer(json_object_get(g_response.json, "expires_at")));
    expires = json_integer_value(json_object_get(g_response.json, "expires_at"));
    now = time(NULL);
    TEST_ASSERT_TRUE(expires >= (json_int_t)now + BLOB_TOKEN_TTL_SEC - 2);
    TEST_ASSERT_TRUE(expires <= (json_int_t)now + BLOB_TOKEN_TTL_SEC + 2);
    TEST_ASSERT_TRUE(blob_api_token_accept("blob-test-secret", "mail", id, 8, token, now));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);

    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", token,
          (const unsigned char *)k_large, sizeof(k_large) - 1, now);
    expect_created(true, 8);
    TEST_ASSERT_TRUE(file_there(id));
    TEST_ASSERT_EQUAL_INT(1, g_call_count);
}

static void test_tampered_token(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char token[BLOB_API_TOKEN_MAX];
    size_t n;
    time_t exp = time(NULL) + BLOB_TOKEN_TTL_SEC;

    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    TEST_ASSERT_TRUE(blob_api_token_sign("blob-test-secret", "mail", id, 8, exp, token, sizeof(token)));
    n = strlen(token);
    token[n - 1] = (char)(token[n - 1] ^ 1);
    serve("PUT", path, "acuranzo", "1", token,
          (const unsigned char *)k_large, sizeof(k_large) - 1, time(NULL));
    expect_error(MHD_HTTP_FORBIDDEN, "forbidden");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
    TEST_ASSERT_FALSE(file_there(id));
}

static void test_expired_token(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char token[BLOB_API_TOKEN_MAX];

    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    TEST_ASSERT_TRUE(blob_api_token_sign("blob-test-secret", "mail", id, 8, 1000, token, sizeof(token)));
    serve("PUT", path, "acuranzo", "1", token,
          (const unsigned char *)k_large, sizeof(k_large) - 1, 1000);
    expect_error(MHD_HTTP_FORBIDDEN, "forbidden");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_other_store_token(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char token[BLOB_API_TOKEN_MAX];
    time_t exp = time(NULL) + BLOB_TOKEN_TTL_SEC;

    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    TEST_ASSERT_TRUE(blob_api_token_sign("blob-test-secret", "other", id, 8, exp, token, sizeof(token)));
    serve("PUT", path, "acuranzo", "1", token,
          (const unsigned char *)k_large, sizeof(k_large) - 1, time(NULL));
    expect_error(MHD_HTTP_FORBIDDEN, "forbidden");
    TEST_ASSERT_FALSE(file_there(id));
}

static void test_probe_oversize(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char body[160];

    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":65}", id);
    serve("POST", "blob/mail/probe", "acuranzo", "1", NULL,
          (const unsigned char *)body, strlen(body), 0);
    expect_error(MHD_HTTP_CONTENT_TOO_LARGE, "too large");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_probe_bad_json(void) {
    const char *bad = "{\"hash\":\"sha256:nope\",\"byte_len\":1}";

    serve("POST", "blob/mail/probe", "acuranzo", "1", NULL,
          (const unsigned char *)"{", 1, 0);
    expect_error(MHD_HTTP_BAD_REQUEST, "bad request");
    serve("POST", "blob/mail/probe", "acuranzo", "1", NULL,
          (const unsigned char *)bad, strlen(bad), 0);
    expect_error(MHD_HTTP_BAD_REQUEST, "bad request");
}

static void test_probe_hit_without_writer(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char body[160];
    int calls;

    put_small(id, sizeof(id), path, sizeof(path));
    calls = g_call_count;
    g_roles[0] = '\0';
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":2}", id);
    serve("POST", "blob/mail/probe", "acuranzo", "1", NULL,
          (const unsigned char *)body, strlen(body), 0);
    expect_created(false, 2);
    TEST_ASSERT_EQUAL_INT(calls, g_call_count);
}

static void test_probe_hit_with_writer(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char body[160];
    int calls;

    put_small(id, sizeof(id), path, sizeof(path));
    g_created_left = 1;
    calls = g_call_count;
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":2}", id);
    serve("POST", "blob/mail/probe", "acuranzo", "1", NULL,
          (const unsigned char *)body, strlen(body), 0);
    expect_created(true, 2);
    TEST_ASSERT_EQUAL_INT(calls + 1, g_call_count);
}

static void test_down_store(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    g_blobs.Enabled = false;
    blob_stores_open(&g_blobs);
    TEST_ASSERT_FALSE(blob_store_is_ready(0));
    serve("GET", path, "acuranzo", NULL, NULL, NULL, 0, 0);
    expect_error(MHD_HTTP_SERVICE_UNAVAILABLE, "unavailable");
}

static void test_size_conflict(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char body[160];

    put_small(id, sizeof(id), path, sizeof(path));
    snprintf(body, sizeof(body), "{\"hash\":\"%s\",\"byte_len\":3}", id);
    serve("POST", "blob/mail/probe", "acuranzo", "1", NULL,
          (const unsigned char *)body, strlen(body), 0);
    expect_error(MHD_HTTP_CONFLICT, "conflict");
    TEST_ASSERT_TRUE(file_there(id));
}

static void test_low_space(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    g_blobs.Stores[0].MinFreeBytes = 100;
    blob_set_free_space_fn(fake_free);
    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_error(MHD_HTTP_INSUFFICIENT_STORAGE, "insufficient storage");
    TEST_ASSERT_FALSE(file_there(id));
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_busy(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    g_blobs.Stores[0].MaxConcurrent = 1;
    TEST_ASSERT_TRUE(blob_inflight_acquire(0, 1));
    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("PUT", path, "acuranzo", "1", NULL,
          (const unsigned char *)k_small, sizeof(k_small) - 1, 0);
    expect_error(MHD_HTTP_SERVICE_UNAVAILABLE, "busy");
    TEST_ASSERT_FALSE(file_there(id));
}

static void test_info_four_fields(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];
    char info[180];

    put_small(id, sizeof(id), path, sizeof(path));
    set_small_row(id, "2026-12-14T00:00:00");
    snprintf(info, sizeof(info), "%s/info", path);
    serve("GET", info, "acuranzo", NULL, NULL, NULL, 0, 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_EQUAL_INT(4, (int)json_object_size(g_response.json));
    TEST_ASSERT_EQUAL_STRING(id, json_string_value(json_object_get(g_response.json, "id")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(g_response.json, "byte_len")));
    TEST_ASSERT_EQUAL_STRING("text/plain",
                             json_string_value(json_object_get(g_response.json, "content_type")));
    TEST_ASSERT_EQUAL_STRING("2026-12-14T00:00:00",
                             json_string_value(json_object_get(g_response.json, "created_at")));
    TEST_ASSERT_NULL(json_object_get(g_response.json, "filename"));
    TEST_ASSERT_NULL(json_object_get(g_response.json, "created"));
}

static void test_get_without_role(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    put_small(id, sizeof(id), path, sizeof(path));
    set_small_row(id, "2026-12-14T00:00:00");
    serve("GET", path, "acuranzo", NULL, NULL, NULL, 0, 0);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_NULL(g_response.json);
    TEST_ASSERT_EQUAL_INT(2, (int)g_response.nbytes);
    TEST_ASSERT_EQUAL_MEMORY(k_small, g_response.bytes, 2);
    TEST_ASSERT_EQUAL_STRING("text/plain", g_response.content_type);
}

static void test_get_missing_row(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("GET", path, "acuranzo", NULL, NULL, NULL, 0, 0);
    expect_error(MHD_HTTP_NOT_FOUND, "not found");
    TEST_ASSERT_FALSE(file_there(id));
}

static void test_unknown_store(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    serve("GET", "blob/nope", "acuranzo", "1", NULL, NULL, 0, 0);
    expect_error(MHD_HTTP_NOT_FOUND, "not found");
    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    snprintf(path, sizeof(path), "blob/other/%s", id + strlen(BLOB_ID_PREFIX));
    serve("GET", path, "acuranzo", NULL, NULL, NULL, 0, 0);
    expect_error(MHD_HTTP_NOT_FOUND, "not found");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_bad_method(void) {
    serve("GET", "blob/mail/probe", "acuranzo", "1", NULL, NULL, 0, 0);
    expect_error(MHD_HTTP_METHOD_NOT_ALLOWED, "method");
}

static void test_empty_database(void) {
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[160];

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    serve("GET", path, "", NULL, NULL, NULL, 0, 0);
    expect_error(MHD_HTTP_UNAUTHORIZED, "unauthorized");
    TEST_ASSERT_EQUAL_INT(0, g_call_count);
}

static void test_created_at_copies(void) {
    char dst[BLOB_CREATED_AT_MAX + 1];
    json_t *rows;
    json_t *row;

    rows = json_array();
    row = json_object();
    json_object_set_new(row, "created_at", json_string("2026-12-14"));
    json_array_append_new(rows, row);
    TEST_ASSERT_TRUE(blob_copy_created_at(rows, dst, sizeof(dst)));
    TEST_ASSERT_EQUAL_STRING("2026-12-14", dst);
    json_decref(rows);

    rows = json_array();
    row = json_object();
    json_object_set_new(row, "created_at", json_integer(42));
    json_array_append_new(rows, row);
    TEST_ASSERT_TRUE(blob_copy_created_at(rows, dst, sizeof(dst)));
    TEST_ASSERT_EQUAL_STRING("42", dst);
    json_decref(rows);

    rows = json_array();
    row = json_object();
    json_array_append_new(rows, row);
    TEST_ASSERT_FALSE(blob_copy_created_at(rows, dst, sizeof(dst)));
    TEST_ASSERT_EQUAL_STRING("", dst);
    json_decref(rows);
    TEST_ASSERT_FALSE(blob_copy_created_at(NULL, dst, sizeof(dst)));
    TEST_ASSERT_EQUAL_STRING("", dst);
}

static void test_upload_limits(void) {
    BlobUpload *up;
    BlobStoreConfig *store = &g_blobs.Stores[0];
    unsigned char big[65];
    void *cls;
    char id[BLOB_ID_TEXT_LEN + 1];

    memset(big, 'x', sizeof(big));
    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_NOT_NULL(up);
    TEST_ASSERT_TRUE(blob_upload_add(up, big, sizeof(big)));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CONTENT_TOO_LARGE, up->fail);
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));
    TEST_ASSERT_NULL(cls);

    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST,
                           blob_upload_arm(up, store, "blob-test-secret", id, "1", NULL, "0"));
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));

    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CONTENT_TOO_LARGE,
                           blob_upload_arm(up, store, "blob-test-secret", id, "1", NULL, "65"));
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));

    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_BAD_REQUEST,
                           blob_upload_arm(up, store, "blob-test-secret", id, "1", NULL, "nope"));
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));

    store->WriteRoles = NULL;
    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_FORBIDDEN,
                           blob_upload_arm(up, store, "blob-test-secret", id, NULL, NULL, "100000"));
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));
}

static void test_upload_token_and_release(void) {
    BlobUpload *up;
    BlobStoreConfig *store = &g_blobs.Stores[0];
    char id[BLOB_ID_TEXT_LEN + 1];
    char token[BLOB_API_TOKEN_MAX];
    void *cls;
    int dummy = 1234;

    id_of((const unsigned char *)k_large, sizeof(k_large) - 1, id, sizeof(id));
    TEST_ASSERT_TRUE(blob_api_token_sign("blob-test-secret", "mail", id, 8, 1700000900,
                                        token, sizeof(token)));
    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_EQUAL_UINT(0, blob_upload_arm(up, store, "blob-test-secret", id, "1", token, "8"));
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));
    TEST_ASSERT_FALSE(blob_upload_release(&cls));

    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_FORBIDDEN,
                           blob_upload_arm(up, store, "blob-test-secret", id, "1", NULL, "8"));
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));

    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_EQUAL_UINT(0, blob_upload_arm(up, store, "blob-test-secret", id, "1", NULL, NULL));
    TEST_ASSERT_TRUE(blob_upload_add(up, k_small, sizeof(k_small) - 1));
    TEST_ASSERT_EQUAL_INT(2, (int)up->len);
    cls = up;
    TEST_ASSERT_TRUE(blob_upload_release(&cls));

    cls = &dummy;
    TEST_ASSERT_FALSE(blob_upload_release(&cls));
    TEST_ASSERT_EQUAL_PTR(&dummy, cls);
}

static void test_handler_guards(void) {
    size_t n = 1;
    void *ctx = NULL;
    BlobApiResponse extra;
    char *copied = NULL;
    BlobApiCall call;

    TEST_ASSERT_EQUAL_INT((int)MHD_NO,
                          (int)handle_blob_request(NULL, NULL, "GET", NULL, &n, &ctx, "blob/mail/probe"));
    memset(&extra, 0, sizeof(extra));
    blob_api_fail(&extra, MHD_HTTP_BAD_REQUEST, "bad request");
    TEST_ASSERT_EQUAL_INT((int)MHD_NO, (int)blob_api_finish(NULL, &extra));
    TEST_ASSERT_NULL(extra.json);

    TEST_ASSERT_TRUE(blob_api_immediate(BLOB_API_PROBE, "POST"));
    TEST_ASSERT_FALSE(blob_api_immediate(BLOB_API_PROBE, "PUT"));
    TEST_ASSERT_TRUE(blob_api_immediate(BLOB_API_OBJECT, "GET"));
    TEST_ASSERT_FALSE(blob_api_immediate(BLOB_API_OBJECT, "PUT"));
    TEST_ASSERT_TRUE(blob_api_immediate(BLOB_API_INFO, "GET"));
    TEST_ASSERT_FALSE(blob_api_immediate(BLOB_API_NONE, "GET"));
    TEST_ASSERT_FALSE(blob_api_immediate(BLOB_API_PROBE, NULL));

    TEST_ASSERT_TRUE(blob_api_copy_claim(&copied, NULL, false));
    TEST_ASSERT_NULL(copied);
    TEST_ASSERT_FALSE(blob_api_copy_claim(&copied, NULL, true));
    TEST_ASSERT_TRUE(blob_api_copy_claim(&copied, "acuranzo", true));
    TEST_ASSERT_EQUAL_STRING("acuranzo", copied);
    free(copied);
    TEST_ASSERT_FALSE(blob_api_copy_claim(NULL, "x", false));

    memset(&call, 0, sizeof(call));
    call.method = "GET";
    call.path = "blob/mail/probe";
    call.database = "acuranzo";
    blob_api_serve(NULL, &call, NULL);
    blob_api_response_free(&g_response);
    blob_api_serve(NULL, &call, &g_response);
    expect_error(MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
}

static void test_mhd_adapter(void) {
    struct MHD_Connection *conn = (struct MHD_Connection *)&g_app;
    BlobApiResponse response;
    BlobUpload *up;
    void *ctx = NULL;
    size_t n = 0;
    char id[BLOB_ID_TEXT_LEN + 1];
    char path[BLOB_API_PATH_MAX];
    unsigned char *raw = malloc(3);

    memset(&g_app, 0, sizeof(g_app));
    g_app.blobs = g_blobs;
    g_app.api.jwt_secret = g_secret;
    app_config = &g_app;
    mock_mhd_reset_all();
    TEST_ASSERT_NOT_NULL(raw);
    raw[0] = 1;
    raw[1] = 2;
    raw[2] = 3;
    memset(&response, 0, sizeof(response));
    response.status = MHD_HTTP_OK;
    response.bytes = raw;
    response.nbytes = 3;
    TEST_ASSERT_EQUAL_INT((int)MHD_YES, (int)blob_api_queue(conn, &response));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, mock_mhd_get_last_status_code());
    blob_api_response_free(&response);

    memset(&response, 0, sizeof(response));
    response.status = MHD_HTTP_INTERNAL_SERVER_ERROR;
    TEST_ASSERT_EQUAL_INT((int)MHD_YES, (int)blob_api_queue(conn, &response));
    mock_mhd_set_create_response_should_fail(true);
    memset(&response, 0, sizeof(response));
    response.status = MHD_HTTP_BAD_REQUEST;
    response.json = json_object();
    json_object_set_new(response.json, "error", json_string("bad request"));
    TEST_ASSERT_EQUAL_INT((int)MHD_NO, (int)blob_api_queue(conn, &response));
    blob_api_response_free(&response);
    mock_mhd_reset_all();

    TEST_ASSERT_EQUAL_INT((int)MHD_YES,
                          (int)handle_blob_request(conn, NULL, "GET", NULL, &n, &ctx, "nope"));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NOT_FOUND, mock_mhd_get_last_status_code());
    TEST_ASSERT_EQUAL_INT((int)MHD_YES,
                          (int)handle_blob_request(conn, NULL, "POST", NULL, &n, &ctx,
                                                   "blob/mail/probe"));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_UNAUTHORIZED, mock_mhd_get_last_status_code());

    id_of((const unsigned char *)k_small, sizeof(k_small) - 1, id, sizeof(id));
    object_url(id, path, sizeof(path));
    ctx = NULL;
    TEST_ASSERT_EQUAL_INT((int)MHD_YES,
                          (int)handle_blob_request(conn, NULL, "PUT", NULL, &n, &ctx, path));
    TEST_ASSERT_NOT_NULL(ctx);
    n = 0;
    TEST_ASSERT_EQUAL_INT((int)MHD_YES,
                          (int)handle_blob_request(conn, NULL, "PUT", NULL, &n, &ctx, path));
    TEST_ASSERT_NULL(ctx);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_UNAUTHORIZED, mock_mhd_get_last_status_code());

    up = blob_upload_begin(64, 1700000000);
    TEST_ASSERT_NOT_NULL(up);
    TEST_ASSERT_TRUE(blob_copy_text(up->path, sizeof(up->path), path));
    TEST_ASSERT_TRUE(blob_api_copy_claim(&up->database, "acuranzo", true));
    TEST_ASSERT_TRUE(blob_api_copy_claim(&up->roles, "1", false));
    ctx = up;
    n = sizeof(k_small) - 1;
    TEST_ASSERT_EQUAL_INT((int)MHD_YES,
                          (int)handle_blob_request(conn, NULL, "PUT", k_small, &n, &ctx, path));
    TEST_ASSERT_EQUAL_INT(0, (int)n);
    n = 0;
    TEST_ASSERT_EQUAL_INT((int)MHD_YES,
                          (int)handle_blob_request(conn, NULL, "PUT", NULL, &n, &ctx, path));
    TEST_ASSERT_NULL(ctx);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, mock_mhd_get_last_status_code());
    TEST_ASSERT_TRUE(file_there(id));

    ctx = &n;
    n = 0;
    TEST_ASSERT_EQUAL_INT((int)MHD_YES,
                          (int)handle_blob_request(conn, NULL, "PUT", NULL, &n, &ctx, path));
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_INTERNAL_SERVER_ERROR, mock_mhd_get_last_status_code());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_large_put_without_token);
    RUN_TEST(test_small_put_created);
    RUN_TEST(test_small_put_ignores_token);
    RUN_TEST(test_second_put_one_file);
    RUN_TEST(test_empty_roles_put);
    RUN_TEST(test_role_prefix_rejected);
    RUN_TEST(test_listed_role_allowed);
    RUN_TEST(test_empty_body);
    RUN_TEST(test_oversize_put);
    RUN_TEST(test_id_mismatch);
    RUN_TEST(test_probe_small_miss);
    RUN_TEST(test_probe_large_miss_then_put);
    RUN_TEST(test_tampered_token);
    RUN_TEST(test_expired_token);
    RUN_TEST(test_other_store_token);
    RUN_TEST(test_probe_oversize);
    RUN_TEST(test_probe_bad_json);
    RUN_TEST(test_probe_hit_without_writer);
    RUN_TEST(test_probe_hit_with_writer);
    RUN_TEST(test_down_store);
    RUN_TEST(test_size_conflict);
    RUN_TEST(test_low_space);
    RUN_TEST(test_busy);
    RUN_TEST(test_info_four_fields);
    RUN_TEST(test_get_without_role);
    RUN_TEST(test_get_missing_row);
    RUN_TEST(test_unknown_store);
    RUN_TEST(test_bad_method);
    RUN_TEST(test_empty_database);
    RUN_TEST(test_created_at_copies);
    RUN_TEST(test_upload_limits);
    RUN_TEST(test_upload_token_and_release);
    RUN_TEST(test_handler_guards);
    RUN_TEST(test_mhd_adapter);
    return UNITY_END();
}
