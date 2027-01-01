/*
 * Unity Test File: blob URL import SSRF policy
 *
 * Classifies addresses without a public fetch. A cell-0 store and the
 * repository seam cover the magic-byte commit. Logs must not carry the URL.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/blob/blob_signed.h>
#include <src/blob/blob_url.h>
#include <src/scripting/lua_context.h>
#include <src/scripting/scripting_api_blob.h>

#include <arpa/inet.h>
#include <dirent.h>
#include <limits.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <jansson.h>
#include <lua.h>
#include <openssl/evp.h>

#include "mock_logging.h"

static char g_root[PATH_MAX];
static char g_name[] = "mail";
static char g_db[] = "acuranzo";
static char g_https[] = "https";
static char g_http[] = "http";
static char g_jpeg_type[] = "image/jpeg";
static char g_png_type[] = "image/png";
static char g_pdf_type[] = "application/pdf";
static AppConfig g_app;
static AppConfig *g_saved_config;
static lua_State *g_L;
static int g_created_left;

static const unsigned char k_jpeg[] = {0xFF, 0xD8, 0xFF, 0x00, 'J'};
static const unsigned char k_png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
static const unsigned char k_pdf[] = {'%', 'P', 'D', 'F', '-'};
static const unsigned char k_html[] = {'<', 'h', 't', 'm', 'l', '>'};
static const unsigned char k_mz[] = {'M', 'Z'};

static void remove_tree(const char *path);
static int count_parts(const char *path);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void fill_store(void);
static void https_only(BlobUrlImportConfig *cfg);
static void expect_code(const BlobUrlImportConfig *cfg, const char *url, const char *want);
static void digest_id(const unsigned char *data, size_t len, char *id, size_t id_len);
static lua_State *open_mail(void);
static void allow_images(void);

static void test_defaults_and_scheme_load(void);
static void test_classify_blocked_addresses(void);
static void test_classify_names_and_schemes(void);
static void test_classify_pins_public(void);
static void test_answers_and_redirects(void);
static void test_write_cap(void);
static void test_commit_accepts_magic(void);
static void test_commit_rejects_magic(void);
static void test_open_socket(void);
static void test_fetch_secrets_not_logged(void);
static void test_lua_disabled_and_ssrf(void);

void setUp(void) {
    char tmpl[] = "/tmp/hbloburlXXXXXX";
    char *made;
    int i;

    g_saved_config = app_config;
    g_L = NULL;
    memset(&g_app, 0, sizeof(g_app));
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    fill_store();
    app_config = &g_app;
    blob_stores_open(&g_app.blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    g_created_left = 4;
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
    blobs_url_cleanup(&g_app.blobs.Stores[0]);
    app_config = g_saved_config;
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

static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    (void)database;
    (void)query_ref;
    (void)params_json;
    if (g_created_left > 0) {
        g_created_left--;
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 1);
        return true;
    }
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, 0);
    return true;
}

static void fill_store(void) {
    BlobStoreConfig *store = &g_app.blobs.Stores[0];

    g_app.blobs.Enabled = true;
    g_app.blobs.StoreCount = 1;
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
    blobs_url_apply_defaults(store);
}

static void https_only(BlobUrlImportConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->AllowedSchemes[0] = g_https;
    cfg->AllowedSchemeCount = 1;
    cfg->TimeoutSeconds = 30;
    cfg->ConnectTimeoutSeconds = 10;
    cfg->MaxRedirects = 5;
}

static void expect_code(const BlobUrlImportConfig *cfg, const char *url, const char *want) {
    BlobUrlPin pin;
    const char *got = blob_url_classify(cfg, url, &pin);
    char msg[320];

    if (want == NULL) {
        if (got != NULL) {
            snprintf(msg, sizeof(msg), "%s -> %s", url, got);
            TEST_FAIL_MESSAGE(msg);
        }
        return;
    }
    if (!got || strcmp(got, want) != 0) {
        snprintf(msg, sizeof(msg), "%s -> %s", url, got ? got : "(null)");
        TEST_FAIL_MESSAGE(msg);
    }
}

static void digest_id(const unsigned char *data, size_t len, char *id, size_t id_len) {
    unsigned char dig[32];
    unsigned int n = 0;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();

    TEST_ASSERT_NOT_NULL(ctx);
    TEST_ASSERT_EQUAL_INT(1, EVP_DigestInit_ex(ctx, EVP_sha256(), NULL));
    TEST_ASSERT_EQUAL_INT(1, EVP_DigestUpdate(ctx, data, len));
    TEST_ASSERT_EQUAL_INT(1, EVP_DigestFinal_ex(ctx, dig, &n));
    EVP_MD_CTX_free(ctx);
    TEST_ASSERT_EQUAL_INT(32, (int)n);
    TEST_ASSERT_TRUE(blob_id_format(dig, id, id_len));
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

static void allow_images(void) {
    BlobUrlImportConfig *url = &g_app.blobs.Stores[0].UrlImport;

    url->AllowedContentTypes[0] = strdup(g_jpeg_type);
    url->AllowedContentTypes[1] = strdup(g_png_type);
    url->AllowedContentTypes[2] = strdup(g_pdf_type);
    TEST_ASSERT_NOT_NULL(url->AllowedContentTypes[0]);
    TEST_ASSERT_NOT_NULL(url->AllowedContentTypes[1]);
    TEST_ASSERT_NOT_NULL(url->AllowedContentTypes[2]);
    url->AllowedContentTypeCount = 3;
}

static void test_defaults_and_scheme_load(void) {
    BlobStoreConfig store;
    BlobUrlImportConfig bare;
    json_t *root;
    json_error_t error;

    memset(&store, 0, sizeof(store));
    store.Name = g_name;
    store.MaxBytes = 64;
    blobs_url_apply_defaults(&store);
    TEST_ASSERT_FALSE(store.UrlImport.Enabled);
    TEST_ASSERT_EQUAL_INT(1, (int)store.UrlImport.AllowedSchemeCount);
    TEST_ASSERT_EQUAL_STRING("https", store.UrlImport.AllowedSchemes[0]);
    TEST_ASSERT_EQUAL_STRING(BLOBS_URL_UA_DEFAULT, store.UrlImport.UserAgent);
    TEST_ASSERT_EQUAL_INT(30, store.UrlImport.TimeoutSeconds);
    TEST_ASSERT_EQUAL_INT(10, store.UrlImport.ConnectTimeoutSeconds);
    TEST_ASSERT_EQUAL_INT(5, store.UrlImport.MaxRedirects);
    TEST_ASSERT_EQUAL_INT(64, blob_url_effective_max(&store));
    store.UrlImport.MaxBytes = 32;
    TEST_ASSERT_EQUAL_INT(32, blob_url_effective_max(&store));
    store.UrlImport.MaxBytes = 128;
    TEST_ASSERT_EQUAL_INT(0, blob_url_effective_max(&store));
    store.UrlImport.MaxBytes = 0;

    root = json_loads("{\"UrlImport\":{\"AllowedSchemes\":[\"file\"]}}", 0, &error);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_FALSE(blobs_load_url(root, &store));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, (int)store.UrlImport.AllowedSchemeCount);

    blobs_url_cleanup(&store);
    blobs_url_apply_defaults(&store);
    root = json_loads("{}", 0, &error);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_TRUE(blobs_load_url(root, &store));
    json_decref(root);
    TEST_ASSERT_EQUAL_STRING("https", store.UrlImport.AllowedSchemes[0]);

    root = json_loads("{\"UrlImport\":{\"AllowedSchemes\":[]}}", 0, &error);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_TRUE(blobs_load_url(root, &store));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, (int)store.UrlImport.AllowedSchemeCount);
    TEST_ASSERT_FALSE(store.UrlImport.Enabled);

    blobs_url_cleanup(&store);
    blobs_url_apply_defaults(&store);
    root = json_loads("{\"UrlImport\":{\"TimeoutSeconds\":0}}", 0, &error);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_FALSE(blobs_load_url(root, &store));
    json_decref(root);
    TEST_ASSERT_FALSE(store.UrlImport.Enabled);
    blobs_url_cleanup(&store);

    memset(&bare, 0, sizeof(bare));
    TEST_ASSERT_TRUE(blob_url_type_allowed(&bare, NULL));
    bare.AllowedContentTypes[0] = g_jpeg_type;
    bare.AllowedContentTypeCount = 1;
    TEST_ASSERT_FALSE(blob_url_type_allowed(&bare, NULL));
    TEST_ASSERT_TRUE(blob_url_type_allowed(&bare, g_jpeg_type));
    TEST_ASSERT_FALSE(blob_url_type_allowed(&bare, "text/html"));
}

static void test_classify_blocked_addresses(void) {
    BlobUrlImportConfig cfg;
    static const char *const urls[] = {
        "https://127.0.0.1/",
        "https://10.0.0.1/",
        "https://172.16.0.1/",
        "https://192.168.1.1/",
        "https://169.254.169.254/",
        "https://100.64.0.1/",
        "https://0.0.0.0/",
        "https://255.255.255.255/",
        "https://2130706433/",
        "https://[::1]/",
        "https://[fc00::1]/",
        "https://[fe80::1]/",
        "https://[::ffff:127.0.0.1]/",
        "https://[::ffff:169.254.169.254]/",
        NULL
    };
    size_t i;

    https_only(&cfg);
    for (i = 0; urls[i] != NULL; i++) {
        expect_code(&cfg, urls[i], BLOB_URL_ERR_SSRF);
    }
    TEST_ASSERT_TRUE(blob_url_all_digits("2130706433"));
    TEST_ASSERT_FALSE(blob_url_all_digits("127.0.0.1"));
}

static void test_classify_names_and_schemes(void) {
    BlobUrlImportConfig cfg;
    char allow[] = "example.com";
    char deny[] = "*.invalid";
    char *allow_list[1];
    char *deny_list[1];
    static const char *const names[] = {
        "https://localhost/",
        "https://a.localhost/",
        "https://a.local/",
        "https://a.internal/",
        NULL
    };
    size_t i;

    https_only(&cfg);
    for (i = 0; names[i] != NULL; i++) {
        expect_code(&cfg, names[i], BLOB_URL_ERR_SSRF);
    }
    expect_code(&cfg, "http://127.0.0.1/", BLOB_URL_ERR_INVALID);
    expect_code(&cfg, "file:///etc/passwd", BLOB_URL_ERR_INVALID);
    expect_code(&cfg, "gopher://127.0.0.1/", BLOB_URL_ERR_INVALID);
    expect_code(&cfg, "https://u:p@127.0.0.1/", BLOB_URL_ERR_INVALID);
    expect_code(&cfg, "https://u:p@example.com/", BLOB_URL_ERR_INVALID);
    expect_code(&cfg, "https://8.8.8.8:8443/", BLOB_URL_ERR_INVALID);
    expect_code(&cfg, "https://8.8.8.8:80/", BLOB_URL_ERR_INVALID);

    allow_list[0] = allow;
    cfg.HostAllowlist[0] = allow_list[0];
    cfg.HostAllowCount = 1;
    expect_code(&cfg, "https://not-a-real-host.invalid/", BLOB_URL_ERR_HOST);

    https_only(&cfg);
    deny_list[0] = deny;
    cfg.HostDenylist[0] = deny_list[0];
    cfg.HostDenyCount = 1;
    expect_code(&cfg, "https://not-a-real-host.invalid/", BLOB_URL_ERR_HOST);

    allow_list[0] = allow;
    TEST_ASSERT_FALSE(blob_url_host_listed(allow_list, 1, "not-a-real-host.invalid"));
    {
        char wild[] = "*.example.com";
        char *list[1];

        list[0] = wild;
        TEST_ASSERT_TRUE(blob_url_host_listed(list, 1, "a.example.com"));
        TEST_ASSERT_FALSE(blob_url_host_listed(list, 1, "example.com"));
    }
}

static void test_classify_pins_public(void) {
    BlobUrlImportConfig cfg;
    BlobUrlPin pin;
    const char *got;

    https_only(&cfg);
    got = blob_url_classify(&cfg, "https://8.8.8.8/", &pin);
    TEST_ASSERT_NULL(got);
    TEST_ASSERT_EQUAL_STRING("8.8.8.8", pin.address);
    TEST_ASSERT_EQUAL_INT(443, pin.port);
    TEST_ASSERT_NOT_NULL(strstr(pin.resolve, "8.8.8.8:443:8.8.8.8"));
    expect_code(&cfg, "https://100.128.0.1/", NULL);
    expect_code(&cfg, "https://172.32.0.1/", NULL);
    expect_code(&cfg, "https://192.88.99.1/", NULL);
    expect_code(&cfg, "https://[::2]/", NULL);
    expect_code(&cfg, "https://[::ffff:8.8.8.8]/", NULL);

    cfg.AllowedSchemes[1] = g_http;
    cfg.AllowedSchemeCount = 2;
    got = blob_url_classify(&cfg, "http://8.8.8.8:80/", &pin);
    TEST_ASSERT_NULL(got);
    TEST_ASSERT_EQUAL_INT(80, pin.port);
    expect_code(&cfg, "http://127.0.0.1/", BLOB_URL_ERR_SSRF);
    {
        char listed[] = "example.com";

        cfg.HostAllowlist[0] = listed;
        cfg.HostAllowCount = 1;
        TEST_ASSERT_TRUE(blob_url_literal_denied("127.0.0.1"));
        TEST_ASSERT_TRUE(blob_url_literal_denied("::1"));
        TEST_ASSERT_FALSE(blob_url_literal_denied("8.8.8.8"));
        TEST_ASSERT_FALSE(blob_url_literal_denied("example.com"));
        TEST_ASSERT_FALSE(blob_url_literal_denied(NULL));
        expect_code(&cfg, "http://127.0.0.1/", BLOB_URL_ERR_SSRF);
        expect_code(&cfg, "https://[::1]/", BLOB_URL_ERR_SSRF);
        expect_code(&cfg, "http://8.8.8.8/", BLOB_URL_ERR_HOST);
    }
}

static void test_answers_and_redirects(void) {
    struct sockaddr_in good;
    struct sockaddr_in bad;
    struct addrinfo first;
    struct addrinfo mixed;
    struct addrinfo unknown;
    struct sockaddr weird;
    unsigned char mapped[16];
    unsigned char loop[16];
    unsigned char two[16];
    char joined[BLOB_URL_URL_CAP];
    int count;

    memset(&good, 0, sizeof(good));
    memset(&bad, 0, sizeof(bad));
    memset(&first, 0, sizeof(first));
    memset(&mixed, 0, sizeof(mixed));
    memset(&unknown, 0, sizeof(unknown));
    good.sin_family = AF_INET;
    bad.sin_family = AF_INET;
    TEST_ASSERT_EQUAL_INT(1, inet_pton(AF_INET, "8.8.8.8", &good.sin_addr));
    TEST_ASSERT_EQUAL_INT(1, inet_pton(AF_INET, "10.0.0.1", &bad.sin_addr));
    first.ai_family = AF_INET;
    first.ai_addr = (struct sockaddr *)&good;
    first.ai_addrlen = sizeof(good);
    first.ai_next = &mixed;
    mixed.ai_addr = (struct sockaddr *)&bad;
    mixed.ai_addrlen = sizeof(bad);
    TEST_ASSERT_TRUE(blob_url_answers_denied(&first));
    first.ai_next = NULL;
    TEST_ASSERT_FALSE(blob_url_answers_denied(&first));
    TEST_ASSERT_TRUE(blob_url_answers_denied(NULL));
    memset(&weird, 0, sizeof(weird));
    weird.sa_family = AF_UNIX;
    unknown.ai_addr = (struct sockaddr *)&weird;
    unknown.ai_addrlen = sizeof(weird);
    first.ai_next = &unknown;
    TEST_ASSERT_TRUE(blob_url_answers_denied(&first));

    memset(mapped, 0, sizeof(mapped));
    mapped[10] = 0xFF;
    mapped[11] = 0xFF;
    mapped[12] = 8;
    mapped[13] = 8;
    mapped[14] = 8;
    mapped[15] = 8;
    memset(loop, 0, sizeof(loop));
    loop[15] = 1;
    memset(two, 0, sizeof(two));
    two[15] = 2;
    TEST_ASSERT_FALSE(blob_url_ipv6_denied(mapped));
    TEST_ASSERT_TRUE(blob_url_ipv6_denied(loop));
    TEST_ASSERT_TRUE(blob_url_ipv6_denied(NULL));
    TEST_ASSERT_FALSE(blob_url_ipv6_denied(two));

    TEST_ASSERT_TRUE(blob_url_next_url("https://cdn.example/a/b", "/x", joined, sizeof(joined)));
    TEST_ASSERT_EQUAL_STRING("https://cdn.example/x", joined);
    {
        BlobUrlImportConfig cfg;

        https_only(&cfg);
        expect_code(&cfg, "https://169.254.169.254/latest/meta-data/", BLOB_URL_ERR_SSRF);
        expect_code(&cfg, "http://127.0.0.1/latest", BLOB_URL_ERR_INVALID);
        cfg.AllowedSchemes[1] = g_http;
        cfg.AllowedSchemeCount = 2;
        expect_code(&cfg, "http://127.0.0.1/latest", BLOB_URL_ERR_SSRF);
    }

    count = 0;
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_REDIRECTS, blob_url_count_redirect(&count, 0));
    TEST_ASSERT_EQUAL_INT(1, count);
    count = 4;
    TEST_ASSERT_NULL(blob_url_count_redirect(&count, 5));
    TEST_ASSERT_EQUAL_INT(5, count);
    count = 2147483647;
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_REDIRECTS, blob_url_count_redirect(&count, 5));
    TEST_ASSERT_EQUAL_INT(2147483647, count);
}

static void test_write_cap(void) {
    BlobStoreConfig *store = &g_app.blobs.Stores[0];
    BlobUrlBody body;
    char path[PATH_MAX];
    char chunk[8];
    struct stat st;
    int fd = -1;

    memset(chunk, 'A', sizeof(chunk));
    TEST_ASSERT_TRUE(blob_signed_open_temp(store, 0, "0123456789abcdef0123456789abcdef",
                                           path, sizeof(path), &fd));
    TEST_ASSERT_TRUE(blob_url_body_open(&body, fd, 4));
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    TEST_ASSERT_EQUAL_INT(0, (int)st.st_size);
    TEST_ASSERT_EQUAL_INT(0, (int)blob_url_write(chunk, 1, sizeof(chunk), &body));
    TEST_ASSERT_TRUE(body.too_large);
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    TEST_ASSERT_EQUAL_INT(0, (int)st.st_size);
    blob_url_drop_temp(&body, path);
    TEST_ASSERT_EQUAL_INT(0, count_parts(g_root));
}

static void commit_one(const unsigned char *data, size_t len, const char *remote,
                       const char *mime) {
    BlobStoreConfig *store = &g_app.blobs.Stores[0];
    BlobUrlBody body;
    BlobUrlResult out;
    char path[PATH_MAX];
    char expect[BLOB_ID_TEXT_LEN + 1];
    int fd = -1;
    const char *err;

    TEST_ASSERT_TRUE(blob_signed_open_temp(store, 0, "0123456789abcdef0123456789abcdef",
                                           path, sizeof(path), &fd));
    TEST_ASSERT_TRUE(blob_url_body_open(&body, fd, store->MaxBytes));
    TEST_ASSERT_EQUAL_INT((int)len, (int)blob_url_write((char *)data, 1, len, &body));
    TEST_ASSERT_TRUE(blob_copy_text(body.remote_type, sizeof(body.remote_type), remote));
    memset(&out, 0, sizeof(out));
    err = blob_url_commit(0, store, g_db, 0, &body, path, "https://cdn.example/a", 1, &out);
    TEST_ASSERT_NULL(err);
    digest_id(data, len, expect, sizeof(expect));
    TEST_ASSERT_EQUAL_STRING(expect, out.id);
    TEST_ASSERT_EQUAL_INT((int)len, out.byte_len);
    TEST_ASSERT_EQUAL_STRING(mime, out.sniffed_mime);
    TEST_ASSERT_EQUAL_STRING(mime, out.content_type);
    TEST_ASSERT_EQUAL_STRING("https://cdn.example/a", out.final_url);
    TEST_ASSERT_EQUAL_INT(1, out.redirect_count);
    TEST_ASSERT_TRUE(out.created);
    TEST_ASSERT_EQUAL_INT(20, (int)strlen(out.created_at));
    TEST_ASSERT_EQUAL_CHAR('Z', out.created_at[19]);
    TEST_ASSERT_EQUAL_INT(0, count_parts(g_root));
}

static void test_commit_accepts_magic(void) {
    allow_images();
    commit_one(k_jpeg, sizeof(k_jpeg), "Image/JPEG; charset=binary", g_jpeg_type);
    commit_one(k_png, sizeof(k_png), g_png_type, g_png_type);
    commit_one(k_pdf, sizeof(k_pdf), g_pdf_type, g_pdf_type);
}

static void reject_one(const unsigned char *data, size_t len) {
    BlobStoreConfig *store = &g_app.blobs.Stores[0];
    BlobUrlBody body;
    BlobUrlResult out;
    char path[PATH_MAX];
    int fd = -1;
    const char *err;

    TEST_ASSERT_TRUE(blob_signed_open_temp(store, 0, "0123456789abcdef0123456789abcdef",
                                           path, sizeof(path), &fd));
    TEST_ASSERT_TRUE(blob_url_body_open(&body, fd, store->MaxBytes));
    TEST_ASSERT_EQUAL_INT((int)len, (int)blob_url_write((char *)data, 1, len, &body));
    memset(&out, 0, sizeof(out));
    err = blob_url_commit(0, store, g_db, 0, &body, path, "https://cdn.example/a", 0, &out);
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_TYPE, err);
    TEST_ASSERT_EQUAL_STRING("content type not allowed", out.detail);
    TEST_ASSERT_EQUAL_INT(0, (int)strlen(out.id));
    TEST_ASSERT_EQUAL_INT(0, count_parts(g_root));
}

static void test_commit_rejects_magic(void) {
    allow_images();
    reject_one(k_html, sizeof(k_html));
    reject_one(k_mz, sizeof(k_mz));
}

static void test_open_socket(void) {
    struct curl_sockaddr address;
    struct sockaddr_in in4;
    BlobUrlBody body;
    curl_socket_t fd;

    TEST_ASSERT_TRUE(sizeof(in4) <= sizeof(address.addr));
    memset(&body, 0, sizeof(body));
    body.fd = -1;
    memset(&address, 0, sizeof(address));
    memset(&in4, 0, sizeof(in4));
    in4.sin_family = AF_INET;
    TEST_ASSERT_EQUAL_INT(1, inet_pton(AF_INET, "127.0.0.1", &in4.sin_addr));
    address.family = AF_INET;
    address.socktype = SOCK_STREAM;
    address.protocol = IPPROTO_TCP;
    address.addrlen = (unsigned int)sizeof(in4);
    memcpy(&address.addr, &in4, sizeof(in4));
    fd = blob_url_open_socket(&body, CURLSOCKTYPE_IPCXN, &address);
    TEST_ASSERT_EQUAL_INT((int)CURL_SOCKET_BAD, (int)fd);
    TEST_ASSERT_TRUE(body.blocked_connect);

    body.blocked_connect = false;
    TEST_ASSERT_EQUAL_INT(1, inet_pton(AF_INET, "8.8.8.8", &in4.sin_addr));
    memcpy(&address.addr, &in4, sizeof(in4));
    fd = blob_url_open_socket(&body, CURLSOCKTYPE_IPCXN, &address);
    TEST_ASSERT_TRUE((int)fd >= 0);
    TEST_ASSERT_FALSE(body.blocked_connect);
    TEST_ASSERT_EQUAL_INT(0, (int)syscall(SYS_close, (int)fd));
}

static void test_fetch_secrets_not_logged(void) {
    BlobStoreConfig *store = &g_app.blobs.Stores[0];
    BlobUrlResult out;
    BlobUrlFetchOpts opts;
    const char *err;

    mock_logging_reset_all();
    err = blob_url_fetch(0, store, g_db, 0, "file:///etc/passwd?token=secret", NULL, &out);
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_DISABLED, err);
    TEST_ASSERT_EQUAL_STRING("UrlImport is not enabled for this store", out.detail);
    TEST_ASSERT_FALSE(mock_logging_message_contains("secret"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("passwd"));

    store->UrlImport.Enabled = true;
    mock_logging_reset_all();
    err = blob_url_fetch(0, store, g_db, 0, "https://127.0.0.1/latest?token=secret", NULL, &out);
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_SSRF, err);
    TEST_ASSERT_TRUE(mock_logging_message_contains("127.0.0.1"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("secret"));

    memset(&opts, 0, sizeof(opts));
    opts.header_count = 1;
    TEST_ASSERT_TRUE(blob_copy_text(opts.header_name[0], sizeof(opts.header_name[0]), "Host"));
    TEST_ASSERT_TRUE(blob_copy_text(opts.header_value[0], sizeof(opts.header_value[0]),
                                    "super-secret"));
    mock_logging_reset_all();
    err = blob_url_fetch(0, store, g_db, 0, "https://127.0.0.1/", &opts, &out);
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_INVALID, err);
    TEST_ASSERT_EQUAL_STRING("header not allowed", out.detail);
    TEST_ASSERT_FALSE(mock_logging_message_contains("super-secret"));
}

static void test_lua_disabled_and_ssrf(void) {
    lua_State *L;
    int rc;

    L = open_mail();
    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, "fetch");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, "mail");
    lua_pushstring(L, "file:///etc/passwd?token=secret");
    mock_logging_reset_all();
    rc = lua_pcall(L, 2, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    TEST_ASSERT_EQUAL_INT(3, lua_gettop(L));
    TEST_ASSERT_TRUE(lua_isnil(L, 1));
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_DISABLED, lua_tostring(L, 2));
    TEST_ASSERT_EQUAL_STRING("UrlImport is not enabled for this store", lua_tostring(L, 3));
    TEST_ASSERT_FALSE(mock_logging_message_contains("secret"));
    TEST_ASSERT_FALSE(mock_logging_message_contains("passwd"));

    g_app.blobs.Stores[0].UrlImport.Enabled = true;
    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, "fetch");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, "mail");
    lua_pushstring(L, "https://127.0.0.1/");
    rc = lua_pcall(L, 2, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    TEST_ASSERT_EQUAL_INT(3, lua_gettop(L));
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_SSRF, lua_tostring(L, 2));

    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, "fetch");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, "mail");
    lua_pushstring(L, "https://127.0.0.1/");
    lua_newtable(L);
    lua_newtable(L);
    lua_pushstring(L, "super-secret");
    lua_setfield(L, -2, "Host");
    lua_setfield(L, -2, "headers");
    rc = lua_pcall(L, 3, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    TEST_ASSERT_EQUAL_INT(3, lua_gettop(L));
    TEST_ASSERT_EQUAL_STRING(BLOB_URL_ERR_INVALID, lua_tostring(L, 2));
    TEST_ASSERT_EQUAL_STRING("header not allowed", lua_tostring(L, 3));

    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, "fetch");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, "mail");
    lua_pushstring(L, "https://127.0.0.1/");
    lua_newtable(L);
    lua_pushinteger(L, -1);
    lua_setfield(L, -2, "timeout_seconds");
    rc = lua_pcall(L, 3, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    TEST_ASSERT_EQUAL_INT(2, lua_gettop(L));
    TEST_ASSERT_TRUE(lua_isnil(L, 1));
    TEST_ASSERT_EQUAL_STRING("error", lua_tostring(L, 2));

    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, "fetch");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, "mail");
    lua_pushstring(L, "https://127.0.0.1/");
    lua_newtable(L);
    lua_newtable(L);
    lua_pushinteger(L, 1);
    lua_setfield(L, -2, "Accept");
    lua_setfield(L, -2, "headers");
    rc = lua_pcall(L, 3, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    TEST_ASSERT_EQUAL_INT(2, lua_gettop(L));
    TEST_ASSERT_EQUAL_STRING("error", lua_tostring(L, 2));
}

int main(void) {
    int result;

    curl_global_init(CURL_GLOBAL_DEFAULT);
    UNITY_BEGIN();
    RUN_TEST(test_defaults_and_scheme_load);
    RUN_TEST(test_classify_blocked_addresses);
    RUN_TEST(test_classify_names_and_schemes);
    RUN_TEST(test_classify_pins_public);
    RUN_TEST(test_answers_and_redirects);
    RUN_TEST(test_write_cap);
    RUN_TEST(test_commit_accepts_magic);
    RUN_TEST(test_commit_rejects_magic);
    RUN_TEST(test_open_socket);
    RUN_TEST(test_fetch_secrets_not_logged);
    RUN_TEST(test_lua_disabled_and_ssrf);
    result = UNITY_END();
    curl_global_cleanup();
    return result;
}
