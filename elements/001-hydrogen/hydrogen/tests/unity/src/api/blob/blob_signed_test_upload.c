/*
 * Unity Test File: signed blob upload
 *
 * Calls blob_signed_serve and H.blob.mint_upload_token. No live socket
 * and no live engine. The repository seam stands in for QueryRef 181
 * and, when the test asks, for the replay claim and the quota read.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/api_service.h>
#include <src/api/blob/blob_signed.h>
#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_blob.h>
#include <src/utils/utils_crypto.h>

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <jansson.h>
#include <lua.h>

#include "mock_logging.h"

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static char g_db[] = "acuranzo";
static char g_replay_memory[] = "memory";
static char g_replay_database[] = "database";
static char g_jpeg_type[] = "image/jpeg";
static AppConfig g_app;
static AppConfig *g_saved_config;
static BlobApiResponse g_response;
static lua_State *g_L;
static int g_created_left;
static int g_claim_left;
static const time_t k_now = 1700000000;

static const unsigned char k_jpeg[] = {0xFF, 0xD8, 0xFF, 0x00, 'J'};
static const unsigned char k_html[] = {'<', 'h', 't', 'm', 'l', '>'};
static const unsigned char k_short[] = {'h', 'i'};
static const unsigned char k_over[] = {'1', '2', '3', '4', '5'};

static void remove_tree(const char *path);
static int count_parts(const char *path);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void fill_store(void);
static void arm_quota(void);
static const char *json_str(const char *key);
static void expect_error(unsigned int status, const char *reason);
static bool mint_token(int32_t cell, const BlobSignedMintOpts *opts, time_t now,
                       BlobSignedMintOut *out);
static void serve_put(const char *token, const unsigned char *body, size_t len,
                      const char *content_type, const char *content_length,
                      time_t now, const char *ip);
static void craft_token(const char *store, char *token, size_t token_len);
static void flip_mac(char *token);
static lua_State *open_mail(void);
static int call_mint(lua_State *L);

static void test_disabled_is_not_found(void);
static void test_lua_disabled(void);
static void test_valid_then_duplicate(void);
static void test_tampered_mac(void);
static void test_expired_and_equal_exp(void);
static void test_wrong_store(void);
static void test_replay(void);
static void test_database_replay(void);
static void test_over_cap_and_content_length(void);
static void test_hash_mismatch(void);
static void test_wrong_magic(void);
static void test_quota_does_not_burn(void);
static void test_token_not_logged(void);
static void test_jwt_and_redaction(void);
static void test_method_empty_and_headers(void);
static void test_rate_limit(void);

void setUp(void) {
    char tmpl[] = "/tmp/hblobsignedXXXXXX";
    char *made;
    int i;

    g_saved_config = app_config;
    g_L = NULL;
    memset(&g_app, 0, sizeof(g_app));
    memset(&g_response, 0, sizeof(g_response));
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    fill_store();
    app_config = &g_app;
    blob_stores_open(&g_app.blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    g_created_left = 1;
    g_claim_left = 1;
    blob_repo_set_executor(seam_execute);
    blob_set_free_space_fn(NULL);
    mock_logging_reset_all();
    for (i = 0; i < 8; i++) {
        blob_inflight_release(0);
    }
}

void tearDown(void) {
    int i;

    if (g_L) {
        H_lua_destroy_context(g_L);
        g_L = NULL;
    }
    app_config = g_saved_config;
    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    blob_repo_set_executor(NULL);
    blob_set_free_space_fn(NULL);
    blob_stores_open(NULL);
    for (i = 0; i < 8; i++) {
        blob_inflight_release(0);
    }
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
    explicit_bzero(g_app.blobs.Stores[0].Key, sizeof(g_app.blobs.Stores[0].Key));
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

static int count_parts(const char *path) {
    DIR *dir = opendir(path);
    int total = 0;

    if (!dir) {
        return 0;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        char child[PATH_MAX];
        struct stat st;
        size_t n;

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
            total += count_parts(child);
            continue;
        }
        n = strlen(ent->d_name);
        if (n >= 5 && strcmp(ent->d_name + n - 5, ".part") == 0) {
            total++;
        }
    }
    closedir(dir);
    return total;
}

static bool seam_quota(blob_repo_callback_fn callback, void *user_data) {
    json_t *rows = json_array();
    json_t *row = json_object();

    if (!rows || !row) {
        json_decref(row);
        json_decref(rows);
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, "quota", NULL, 0);
        return true;
    }
    json_object_set_new(row, "quota_bytes", json_integer(0));
    json_array_append_new(rows, row);
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
    json_decref(rows);
    return true;
}

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    (void)database;
    (void)params_json;
    if (query_ref == 200) {
        return seam_quota(callback, user_data);
    }
    if (query_ref == 209) {
        if (g_claim_left > 0) {
            g_claim_left--;
            blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 1);
            return true;
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 0);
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

    g_app.blobs.Enabled = true;
    g_app.blobs.StoreCount = 1;
    store = &g_app.blobs.Stores[0];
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
    store->SignedUploads.Enabled = true;
    store->SignedUploads.DefaultTTLSeconds = 300;
    store->SignedUploads.MaxTTLSeconds = 900;
    store->SignedUploads.SingleUse = true;
    store->SignedUploads.RateLimitPerMinute = 0;
    store->SignedUploads.ReplayStore = g_replay_memory;
}

static void arm_quota(void) {
    DatabaseConnection *conn = &g_app.databases.connections[0];

    conn->name = g_db;
    conn->connection_name = g_db;
    conn->enabled = true;
    conn->blob_cell_quota_query_ref = 200;
    g_app.databases.connection_count = 1;
}

static const char *json_str(const char *key) {
    json_t *value;

    if (!g_response.json) {
        return NULL;
    }
    value = json_object_get(g_response.json, key);
    if (!json_is_string(value)) {
        return NULL;
    }
    return json_string_value(value);
}

static void expect_error(unsigned int status, const char *reason) {
    TEST_ASSERT_EQUAL_UINT(status, g_response.status);
    TEST_ASSERT_EQUAL_STRING(reason, json_str("error"));
    TEST_ASSERT_EQUAL_INT(0, count_parts(g_root));
}

static bool mint_token(int32_t cell, const BlobSignedMintOpts *opts, time_t now,
                       BlobSignedMintOut *out) {
    BlobSignedMintOpts local;
    const BlobSignedMintOpts *use = opts;
    const char *err;

    if (!use) {
        memset(&local, 0, sizeof(local));
        local.ttl_seconds = 30;
        local.single_use = -1;
        use = &local;
    }
    err = blob_signed_mint(&g_app.blobs.Stores[0], g_db, cell, use, now, "/api", out);
    return err == NULL;
}

static void serve_put(const char *token, const unsigned char *body, size_t len,
                      const char *content_type, const char *content_length,
                      time_t now, const char *ip) {
    char path[BLOBS_SIGNED_TOKEN_MAX + 32];
    BlobSignedRequest req;

    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "blob/upload/%s", token) > 0);
    memset(&req, 0, sizeof(req));
    req.method = "PUT";
    req.path = path;
    req.content_type = content_type;
    req.content_length = content_length;
    req.client_ip = ip ? ip : "198.51.100.10";
    req.body = body;
    req.body_len = len;
    req.now = now;
    req.body_ready = true;
    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    blob_signed_serve(&g_app.blobs, &req, &g_response);
}

static void craft_token(const char *store, char *token, size_t token_len) {
    json_t *obj = json_object();
    char *text;
    char *b64;
    int wrote;

    TEST_ASSERT_NOT_NULL(obj);
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(obj, "store", json_string(store)));
    text = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    TEST_ASSERT_NOT_NULL(text);
    b64 = utils_base64url_encode((const unsigned char *)text, strlen(text));
    free(text);
    TEST_ASSERT_NOT_NULL(b64);
    wrote = snprintf(token, token_len, "v1.%s.AAAA", b64);
    free(b64);
    TEST_ASSERT_TRUE(wrote > 8 && (size_t)wrote < token_len);
}

static void flip_mac(char *token) {
    char *dot = strrchr(token, '.');

    TEST_ASSERT_NOT_NULL(dot);
    TEST_ASSERT_TRUE(dot[1] != '\0');
    dot[1] = (dot[1] == 'A') ? 'B' : 'A';
}

static lua_State *open_mail(void) {
    json_t *root;

    if (g_L) {
        H_lua_destroy_context(g_L);
        g_L = NULL;
    }
    g_L = H_lua_create_context_ex("{\"blob\":{\"stores\":[\"mail\"]}}");
    TEST_ASSERT_NOT_NULL(g_L);
    root = json_loads("{\"_hydrogen\":{\"database\":\"acuranzo\"}}", 0, NULL);
    TEST_ASSERT_NOT_NULL(root);
    H_lua_blob_snapshot_database(g_L, root);
    json_decref(root);
    return g_L;
}

static int call_mint(lua_State *L) {
    int rc;

    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, "mint_upload_token");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, "mail");
    rc = lua_pcall(L, 1, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    return lua_gettop(L);
}

static void test_disabled_is_not_found(void) {
    char token[128];

    g_app.blobs.Stores[0].SignedUploads.Enabled = false;
    craft_token("mail", token, sizeof(token));
    serve_put(token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_NOT_FOUND, "not_found");
}

static void test_lua_disabled(void) {
    lua_State *L;

    g_app.blobs.Stores[0].SignedUploads.Enabled = false;
    L = open_mail();
    TEST_ASSERT_EQUAL_INT(2, call_mint(L));
    TEST_ASSERT_TRUE(lua_isnil(L, 1));
    TEST_ASSERT_EQUAL_STRING("signed uploads disabled", lua_tostring(L, 2));
}

static void test_valid_then_duplicate(void) {
    BlobSignedMintOut first;
    BlobSignedMintOut second;
    char saved_id[BLOB_ID_TEXT_LEN + 1];
    const char *id;
    json_t *created;

    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &first));
    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &second));
    serve_put(first.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now + 30, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(g_response.json, "ok")));
    TEST_ASSERT_EQUAL_STRING("mail", json_str("store"));
    id = json_str("id");
    TEST_ASSERT_NOT_NULL(id);
    TEST_ASSERT_EQUAL_INT(BLOB_ID_TEXT_LEN, (int)strlen(id));
    TEST_ASSERT_TRUE(strncmp(id, BLOB_ID_PREFIX, strlen(BLOB_ID_PREFIX)) == 0);
    TEST_ASSERT_TRUE(blob_copy_text(saved_id, sizeof(saved_id), id));
    TEST_ASSERT_EQUAL_INT((int)sizeof(k_jpeg),
                          (int)json_integer_value(json_object_get(g_response.json, "byte_len")));
    TEST_ASSERT_EQUAL_STRING("image/jpeg", json_str("content_type"));
    TEST_ASSERT_EQUAL_STRING("image/jpeg", json_str("sniffed_mime"));
    created = json_object_get(g_response.json, "created");
    TEST_ASSERT_TRUE(json_is_true(created));
    TEST_ASSERT_EQUAL_INT(0, count_parts(g_root));

    serve_put(second.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now + 30, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_OK, g_response.status);
    TEST_ASSERT_EQUAL_STRING(saved_id, json_str("id"));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(g_response.json, "created")));
    TEST_ASSERT_EQUAL_INT(0, count_parts(g_root));
    blob_signed_mint_clear(&first);
    blob_signed_mint_clear(&second);
}

static void test_tampered_mac(void) {
    BlobSignedMintOut minted;

    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &minted));
    flip_mac(minted.token);
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_UNAUTHORIZED, "invalid_token");
    blob_signed_mint_clear(&minted);
}

static void test_expired_and_equal_exp(void) {
    BlobSignedMintOut expired;
    BlobSignedMintOut live;

    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &expired));
    serve_put(expired.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now + 31, NULL);
    expect_error(MHD_HTTP_UNAUTHORIZED, "token_expired");

    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &live));
    serve_put(live.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now + 30, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);
    blob_signed_mint_clear(&expired);
    blob_signed_mint_clear(&live);
}

static void test_wrong_store(void) {
    char token[256];

    craft_token("missing", token, sizeof(token));
    serve_put(token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_NOT_FOUND, "not_found");
}

static void test_replay(void) {
    BlobSignedMintOut minted;

    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &minted));
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_CONFLICT, "token_already_used");
    blob_signed_mint_clear(&minted);
}

static void test_database_replay(void) {
    BlobSignedMintOut minted;

    g_app.blobs.Stores[0].SignedUploads.ReplayStore = g_replay_database;
    g_app.blobs.Stores[0].SignedUploads.ReplayQueryRefClaim = 209;
    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &minted));
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_CONFLICT, "token_already_used");
    blob_signed_mint_clear(&minted);
}

static void test_over_cap_and_content_length(void) {
    BlobSignedMintOpts opts;
    BlobSignedMintOut by_length;
    BlobSignedMintOut by_body;

    memset(&opts, 0, sizeof(opts));
    opts.ttl_seconds = 30;
    opts.max_bytes = 4;
    opts.single_use = -1;
    TEST_ASSERT_TRUE(mint_token(0, &opts, k_now, &by_length));
    serve_put(by_length.token, k_short, sizeof(k_short), NULL, "5", k_now, NULL);
    expect_error(MHD_HTTP_CONTENT_TOO_LARGE, "too_large");
    TEST_ASSERT_EQUAL_INT(4, (int)json_integer_value(json_object_get(g_response.json, "max_bytes")));
    serve_put(by_length.token, k_short, sizeof(k_short), NULL, NULL, k_now, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);

    TEST_ASSERT_TRUE(mint_token(0, &opts, k_now, &by_body));
    serve_put(by_body.token, k_over, sizeof(k_over), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_CONTENT_TOO_LARGE, "too_large");
    g_created_left = 1;
    serve_put(by_body.token, k_short, sizeof(k_short), NULL, NULL, k_now, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);
    blob_signed_mint_clear(&by_length);
    blob_signed_mint_clear(&by_body);
}

static void test_hash_mismatch(void) {
    BlobSignedMintOpts opts;
    BlobSignedMintOut minted;
    char wrong[BLOB_ID_HEX_LEN + 1];

    memset(wrong, 'a', BLOB_ID_HEX_LEN);
    wrong[BLOB_ID_HEX_LEN] = '\0';
    memset(&opts, 0, sizeof(opts));
    opts.ttl_seconds = 30;
    opts.sha256 = wrong;
    opts.single_use = -1;
    TEST_ASSERT_TRUE(mint_token(0, &opts, k_now, &minted));
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_UNPROCESSABLE_CONTENT, "sha256_mismatch");
    TEST_ASSERT_EQUAL_STRING(wrong, json_str("expected"));
    TEST_ASSERT_NOT_NULL(json_str("actual"));
    TEST_ASSERT_TRUE(strcmp(json_str("actual"), wrong) != 0);
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_UNPROCESSABLE_CONTENT, "sha256_mismatch");
    blob_signed_mint_clear(&minted);
}

static void test_wrong_magic(void) {
    BlobSignedMintOut minted;

    g_app.blobs.Stores[0].SignedUploads.AllowedContentTypes[0] = g_jpeg_type;
    g_app.blobs.Stores[0].SignedUploads.AllowedContentTypeCount = 1;
    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &minted));
    serve_put(minted.token, k_html, sizeof(k_html), "image/jpeg", NULL, k_now, NULL);
    expect_error(MHD_HTTP_UNSUPPORTED_MEDIA_TYPE, "unsupported_media_type");
    TEST_ASSERT_EQUAL_STRING("", json_str("sniffed"));
    serve_put(minted.token, k_html, sizeof(k_html), "image/jpeg", NULL, k_now, NULL);
    expect_error(MHD_HTTP_UNSUPPORTED_MEDIA_TYPE, "unsupported_media_type");
    blob_signed_mint_clear(&minted);
}

static void test_quota_does_not_burn(void) {
    BlobSignedMintOut minted;

    arm_quota();
    TEST_ASSERT_TRUE(mint_token(1, NULL, k_now, &minted));
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_INSUFFICIENT_STORAGE, "quota_exceeded");
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_INSUFFICIENT_STORAGE, "quota_exceeded");
    blob_signed_mint_clear(&minted);
}

static void test_token_not_logged(void) {
    BlobSignedMintOut minted;
    lua_State *L;

    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &minted));
    mock_logging_reset_all();
    serve_put(minted.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, NULL);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);
    TEST_ASSERT_FALSE(mock_logging_message_contains(minted.token));
    TEST_ASSERT_FALSE(mock_logging_message_contains("v1."));
    TEST_ASSERT_TRUE(mock_logging_message_contains(minted.jti));

    L = open_mail();
    TEST_ASSERT_EQUAL_INT(1, call_mint(L));
    TEST_ASSERT_TRUE(lua_istable(L, 1));
    lua_getfield(L, 1, "token");
    TEST_ASSERT_TRUE(lua_isstring(L, -1));
    TEST_ASSERT_TRUE(strncmp(lua_tostring(L, -1), "v1.", 3) == 0);
    lua_getfield(L, 1, "method");
    TEST_ASSERT_EQUAL_STRING("PUT", lua_tostring(L, -1));
    lua_getfield(L, 1, "path");
    TEST_ASSERT_TRUE(strstr(lua_tostring(L, -1), "/blob/upload/v1.") != NULL);
    lua_getfield(L, 1, "jti");
    TEST_ASSERT_EQUAL_INT(32, (int)strlen(lua_tostring(L, -1)));
    blob_signed_mint_clear(&minted);
}

static void test_jwt_and_redaction(void) {
    char hex[80];
    char url[160];

    memset(hex, 'a', 64);
    hex[64] = '\0';
    TEST_ASSERT_TRUE(api_service_blob_requires_jwt("blob/mail/sha"));
    TEST_ASSERT_FALSE(api_service_blob_requires_jwt("blob/upload/v1.abc"));
    snprintf(url, sizeof(url), "blob/upload/%s", hex);
    TEST_ASSERT_TRUE(api_service_blob_requires_jwt(url));
    TEST_ASSERT_FALSE(api_service_blob_requires_jwt("health"));
    TEST_ASSERT_EQUAL_STRING("[redacted]", api_service_public_text("/api/blob/upload/v1.secret"));
    TEST_ASSERT_EQUAL_STRING("/api/blob/mail/x", api_service_public_text("/api/blob/mail/x"));
    mock_logging_reset_all();
    api_service_log_request("/api/blob/upload/v1.secret", "PUT");
    TEST_ASSERT_TRUE(mock_logging_message_contains("[redacted]"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("v1.secret"));
}

static void test_method_empty_and_headers(void) {
    BlobSignedMintOut minted;
    BlobSignedRequest req;
    char path[BLOBS_SIGNED_TOKEN_MAX + 32];

    memset(&req, 0, sizeof(req));
    req.method = "OPTIONS";
    req.path = "blob/upload/v1.ignored";
    req.now = k_now;
    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    blob_signed_serve(&g_app.blobs, &req, &g_response);
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_NO_CONTENT, g_response.status);

    req.method = "GET";
    blob_signed_serve(&g_app.blobs, &req, &g_response);
    expect_error(MHD_HTTP_METHOD_NOT_ALLOWED, "method_not_allowed");

    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &minted));
    serve_put(minted.token, NULL, 0, NULL, NULL, k_now, NULL);
    expect_error(MHD_HTTP_BAD_REQUEST, "empty_body");
    serve_put(minted.token, NULL, 0, NULL, "0", k_now, NULL);
    expect_error(MHD_HTTP_BAD_REQUEST, "empty_body");

    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "blob/upload/%s", minted.token) > 0);
    memset(&req, 0, sizeof(req));
    req.method = "PUT";
    req.path = path;
    req.now = k_now;
    req.client_ip = "198.51.100.11";
    blob_api_response_free(&g_response);
    memset(&g_response, 0, sizeof(g_response));
    blob_signed_serve(&g_app.blobs, &req, &g_response);
    TEST_ASSERT_EQUAL_UINT(0, g_response.status);
    TEST_ASSERT_TRUE(req.proceed);
    TEST_ASSERT_EQUAL_INT(64, req.max_bytes);
    TEST_ASSERT_EQUAL_INT(0, count_parts(g_root));
    blob_signed_mint_clear(&minted);
}

static void test_rate_limit(void) {
    BlobSignedMintOut first;
    BlobSignedMintOut second;

    g_app.blobs.Stores[0].SignedUploads.RateLimitPerMinute = 1;
    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &first));
    TEST_ASSERT_TRUE(mint_token(0, NULL, k_now, &second));
    serve_put(first.token, k_jpeg, sizeof(k_jpeg), NULL, NULL, k_now, "203.0.113.50");
    TEST_ASSERT_EQUAL_UINT(MHD_HTTP_CREATED, g_response.status);
    serve_put(second.token, k_short, sizeof(k_short), NULL, NULL, k_now, "203.0.113.50");
    expect_error(MHD_HTTP_TOO_MANY_REQUESTS, "rate_limited");
    blob_signed_mint_clear(&first);
    blob_signed_mint_clear(&second);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_disabled_is_not_found);
    RUN_TEST(test_lua_disabled);
    RUN_TEST(test_valid_then_duplicate);
    RUN_TEST(test_tampered_mac);
    RUN_TEST(test_expired_and_equal_exp);
    RUN_TEST(test_wrong_store);
    RUN_TEST(test_replay);
    RUN_TEST(test_database_replay);
    RUN_TEST(test_over_cap_and_content_length);
    RUN_TEST(test_hash_mismatch);
    RUN_TEST(test_wrong_magic);
    RUN_TEST(test_quota_does_not_burn);
    RUN_TEST(test_token_not_logged);
    RUN_TEST(test_jwt_and_redaction);
    RUN_TEST(test_method_empty_and_headers);
    RUN_TEST(test_rate_limit);
    return UNITY_END();
}
