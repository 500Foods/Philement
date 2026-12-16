/*
 * Unity Test File: scripting_api_blob_test_put
 *
 * H.blob put, probe, get, and info. The registry seam stands in for
 * QueryRef 181 and 182. Mail and share share one temp root.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <dirent.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <jansson.h>
#include <lua.h>
#include <lauxlib.h>

#include <src/blob/blob.h>
#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_blob.h>

static AppConfig g_config;
static char g_root[PATH_MAX];
static char g_mail_name[] = "mail";
static char g_share_name[] = "share";
static lua_State *g_L;
static char g_field[128];
static char g_database[64];
static char g_id[BLOB_ID_TEXT_LEN + 1];
static char g_type[64];
static int g_len;
static int g_registers;
static int g_calls;

static const char *k_mail_opt = "{\"blob\":{\"stores\":[\"mail\"]}}";
static const char *k_db = "{\"_hydrogen\":{\"database\":\"Acuranzo\"}}";

static void test_reader_and_status_text(void);
static void test_null_and_helper_guards(void);
static void test_table_unset_without_stores(void);
static void test_install_skips_empty_name(void);
static void test_allowed_put_uses_claim(void);
static void test_duplicate_put_ignores_params_write(void);
static void test_get_returns_plaintext(void);
static void test_info_omits_created(void);
static void test_binary_with_nul(void);
static void test_denied_store(void);
static void test_unknown_store(void);
static void test_missing_claim(void);
static void test_database_too_long(void);
static void test_empty_body(void);
static void test_put_too_large(void);
static void test_probe_miss_conflict_and_hit(void);
static void test_probe_length_rejected(void);
static void test_busy_low_space_and_down(void);
static void test_get_miss_and_bad_id(void);
static void test_bad_arguments(void);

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

static int count_files(const char *path) {
    DIR *dir = opendir(path);
    int total = 0;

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
            total += count_files(child);
        } else if (S_ISREG(st.st_mode)) {
            total++;
        }
    }
    closedir(dir);
    return total;
}

static int object_count(void) {
    char path[PATH_MAX];

    TEST_ASSERT_TRUE(blob_join(path, sizeof(path), g_root, "sha256"));
    return count_files(path);
}

static bool seam_execute(const char *database, int query_ref,
                         const char *params_json,
                         blob_repo_callback_fn callback, void *user_data) {
    json_error_t err;
    json_t *root;
    json_t *strings;
    json_t *integers;
    const char *id = NULL;
    const char *type_text = "";
    int byte_len = 0;

    g_calls++;
    if (!database || !params_json || !callback) {
        return false;
    }
    root = json_loads(params_json, 0, &err);
    if (!root) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_PARSE_ERROR,
                         "bad params", NULL, 0);
        return false;
    }
    strings = json_object_get(root, "STRING");
    integers = json_object_get(root, "INTEGER");
    if (json_is_object(strings)) {
        json_t *id_value = json_object_get(strings, "ID");
        json_t *type_value = json_object_get(strings, "CONTENT_TYPE");

        if (json_is_string(id_value)) {
            id = json_string_value(id_value);
        }
        if (json_is_string(type_value)) {
            type_text = json_string_value(type_value);
        }
    }
    if (json_is_object(integers)) {
        json_t *len_value = json_object_get(integers, "BYTE_LEN");

        if (json_is_integer(len_value)) {
            byte_len = (int)json_integer_value(len_value);
        }
    }
    blob_copy_text(g_database, sizeof(g_database), database);
    if (query_ref == BLOB_QREF_GET) {
        json_t *rows = json_array();

        if (rows && id && g_id[0] != '\0' && strcmp(id, g_id) == 0) {
            json_t *row = json_object();

            if (row) {
                json_object_set_new(row, "id", json_string(g_id));
                json_object_set_new(row, "byte_len", json_integer(g_len));
                json_object_set_new(row, "content_type", json_string(g_type));
                json_object_set_new(row, "created_at",
                                    json_string("2026-12-14T00:00:00Z"));
                json_array_append_new(rows, row);
            }
        }
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, rows, 0);
        json_decref(rows);
        json_decref(root);
        return true;
    }
    if (query_ref == BLOB_QREF_REGISTER && id) {
        int affected = 0;

        if (g_id[0] == '\0' || strcmp(id, g_id) != 0) {
            blob_copy_text(g_id, sizeof(g_id), id);
            blob_copy_text(g_type, sizeof(g_type), type_text);
            g_len = byte_len;
            affected = 1;
        }
        g_registers++;
        blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, NULL, affected);
        json_decref(root);
        return true;
    }
    json_decref(root);
    blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR,
                     "unexpected", NULL, 0);
    return false;
}

static int64_t fake_free(const char *root) {
    (void)root;
    return 0;
}

static void close_state(void) {
    if (g_L) {
        H_lua_destroy_context(g_L);
        g_L = NULL;
    }
}

static lua_State *adopt(const char *options) {
    close_state();
    g_L = H_lua_create_context_ex(options);
    TEST_ASSERT_NOT_NULL(g_L);
    return g_L;
}

static void prep(lua_State *L, const char *method) {
    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, method);
    lua_remove(L, -2);
    lua_remove(L, -2);
}

static int call_put(lua_State *L, const char *store, const void *bytes, size_t n) {
    int rc;

    prep(L, "put");
    lua_pushstring(L, store);
    lua_pushlstring(L, (const char *)bytes, n);
    rc = lua_pcall(L, 2, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    return lua_gettop(L);
}

static int call_get(lua_State *L, const char *method, const char *store,
                    const char *id) {
    int rc;

    prep(L, method);
    lua_pushstring(L, store);
    lua_pushstring(L, id);
    rc = lua_pcall(L, 2, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    return lua_gettop(L);
}

static int call_probe(lua_State *L, const char *store, const char *id,
                      lua_Integer byte_len) {
    int rc;

    prep(L, "probe");
    lua_pushstring(L, store);
    lua_pushstring(L, id);
    lua_pushinteger(L, byte_len);
    rc = lua_pcall(L, 3, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
    return lua_gettop(L);
}

static const char *err_text(lua_State *L) {
    const char *text;
    size_t n = 0;

    TEST_ASSERT_EQUAL_INT(2, lua_gettop(L));
    TEST_ASSERT_TRUE(lua_isnil(L, 1));
    text = lua_tolstring(L, 2, &n);
    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_TRUE(n < sizeof(g_field));
    memcpy(g_field, text, n + 1);
    return g_field;
}

static const char *take_string(lua_State *L, int idx, const char *key) {
    const char *value;
    size_t n = 0;

    lua_getfield(L, idx, key);
    value = lua_tolstring(L, -1, &n);
    TEST_ASSERT_NOT_NULL(value);
    TEST_ASSERT_TRUE(n < sizeof(g_field));
    memcpy(g_field, value, n + 1);
    lua_pop(L, 1);
    return g_field;
}

static int take_bool(lua_State *L, int idx, const char *key) {
    int value;

    lua_getfield(L, idx, key);
    TEST_ASSERT_TRUE(lua_isboolean(L, -1));
    value = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return value;
}

static int take_int(lua_State *L, int idx, const char *key) {
    int value;

    lua_getfield(L, idx, key);
    TEST_ASSERT_TRUE(lua_isinteger(L, -1));
    value = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    return value;
}

static void fill_store(BlobStoreConfig *store, char *name) {
    memset(store, 0, sizeof(*store));
    store->Name = name;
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
}

static lua_State *open_mail(void) {
    lua_State *L = adopt(k_mail_opt);

    H_lua_inject_job_params(L, k_db);
    return L;
}

static void copy_id(char *dst, size_t dst_len) {
    const char *id = take_string(g_L, 1, "id");

    TEST_ASSERT_EQUAL_UINT((unsigned)BLOB_ID_TEXT_LEN, (unsigned)strlen(id));
    TEST_ASSERT_EQUAL_INT(0, strncmp(id, "sha256:", 7));
    TEST_ASSERT_TRUE(strlen(id) < dst_len);
    memcpy(dst, id, strlen(id) + 1);
}

void setUp(void) {
    char tmpl[] = "/tmp/hblobXXXXXX";
    char *made;
    size_t i;

    close_state();
    memset(&g_config, 0, sizeof(g_config));
    memset(g_database, 0, sizeof(g_database));
    memset(g_id, 0, sizeof(g_id));
    memset(g_type, 0, sizeof(g_type));
    g_len = 0;
    g_registers = 0;
    g_calls = 0;
    g_root[0] = '\0';
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    g_config.blobs.Enabled = true;
    g_config.blobs.StoreCount = 2;
    fill_store(&g_config.blobs.Stores[0], g_mail_name);
    fill_store(&g_config.blobs.Stores[1], g_share_name);
    app_config = &g_config;
    blob_stores_open(&g_config.blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    TEST_ASSERT_TRUE(blob_store_is_ready(1));
    blob_set_free_space_fn(NULL);
    blob_repo_set_hooks(NULL);
    blob_repo_set_executor(seam_execute);
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
}

void tearDown(void) {
    size_t i;

    close_state();
    blob_set_free_space_fn(NULL);
    blob_repo_set_executor(NULL);
    blob_repo_set_hooks(NULL);
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
    blob_stores_open(NULL);
    if (g_root[0] != '\0') {
        remove_tree(g_root);
        g_root[0] = '\0';
    }
    explicit_bzero(g_config.blobs.Stores[0].Key, sizeof(g_config.blobs.Stores[0].Key));
    explicit_bzero(g_config.blobs.Stores[1].Key, sizeof(g_config.blobs.Stores[1].Key));
    app_config = NULL;
}

static void test_reader_and_status_text(void) {
    HLuaBlobMem mem;
    char out[8];

    memset(&mem, 0, sizeof(mem));
    memset(out, 0, sizeof(out));
    mem.data = "hello";
    mem.len = 5;
    TEST_ASSERT_EQUAL_INT(-1, (int)H_lua_blob_mem_read(NULL, out, 4));
    TEST_ASSERT_EQUAL_INT(-1, (int)H_lua_blob_mem_read(&mem, NULL, 4));
    TEST_ASSERT_EQUAL_INT(0, (int)H_lua_blob_mem_read(&mem, out, 0));
    TEST_ASSERT_EQUAL_INT(3, (int)H_lua_blob_mem_read(&mem, out, 3));
    TEST_ASSERT_EQUAL_INT(2, (int)H_lua_blob_mem_read(&mem, out + 3, 8));
    TEST_ASSERT_EQUAL_MEMORY("hello", out, 5);
    TEST_ASSERT_EQUAL_INT(0, (int)H_lua_blob_mem_read(&mem, out, 4));
    mem.data = NULL;
    mem.len = 4;
    mem.off = 0;
    TEST_ASSERT_EQUAL_INT(-1, (int)H_lua_blob_mem_read(&mem, out, 4));

    TEST_ASSERT_EQUAL_STRING("ok", H_lua_blob_status_text(BLOB_STATUS_OK));
    TEST_ASSERT_EQUAL_STRING("not found", H_lua_blob_status_text(BLOB_STATUS_NOT_FOUND));
    TEST_ASSERT_EQUAL_STRING("conflict", H_lua_blob_status_text(BLOB_STATUS_CONFLICT));
    TEST_ASSERT_EQUAL_STRING("too large", H_lua_blob_status_text(BLOB_STATUS_TOO_LARGE));
    TEST_ASSERT_EQUAL_STRING("insufficient storage",
                             H_lua_blob_status_text(BLOB_STATUS_LOW_SPACE));
    TEST_ASSERT_EQUAL_STRING("busy", H_lua_blob_status_text(BLOB_STATUS_BUSY));
    TEST_ASSERT_EQUAL_STRING("unavailable", H_lua_blob_status_text(BLOB_STATUS_DOWN));
    TEST_ASSERT_EQUAL_STRING("error", H_lua_blob_status_text(BLOB_STATUS_ERROR));
    TEST_ASSERT_EQUAL_STRING("error", H_lua_blob_status_text((BlobStatus)99));
}

static void test_null_and_helper_guards(void) {
    char name[8];
    char database[8];
    const char *reason = NULL;
    int byte_len = 0;
    lua_State *L;

    TEST_ASSERT_EQUAL_INT(0, H_lua_blob_put(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_blob_probe(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_blob_get(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_blob_info(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_blob_fail(NULL, "x"));
    H_lua_install_blob(NULL, NULL);
    H_lua_blob_snapshot_database(NULL, NULL);
    H_lua_blob_push_record(NULL, NULL, true);
    TEST_ASSERT_FALSE(H_lua_blob_store_allowed(NULL, "mail"));
    TEST_ASSERT_FALSE(H_lua_blob_copy_database(NULL, database, sizeof(database), &reason));
    TEST_ASSERT_EQUAL_STRING("database claim missing", reason);
    TEST_ASSERT_FALSE(H_lua_blob_copy_stack_string(NULL, 1, name, sizeof(name)));
    TEST_ASSERT_FALSE(H_lua_blob_resolve(NULL, "mail", NULL, NULL, database,
                                         sizeof(database), NULL));
    TEST_ASSERT_FALSE(H_lua_blob_take_byte_len(NULL, 1, NULL, NULL));
    TEST_ASSERT_FALSE(H_lua_blob_take_byte_len(NULL, 1, &byte_len, &reason));
    TEST_ASSERT_EQUAL_STRING("error", reason);

    L = adopt(k_mail_opt);
    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    TEST_ASSERT_FALSE(H_lua_blob_take_byte_len(L, 1, &byte_len, &reason));
    TEST_ASSERT_EQUAL_STRING("error", reason);
    lua_settop(L, 0);
    lua_pushinteger(L, (lua_Integer)INT_MAX + 1);
    TEST_ASSERT_FALSE(H_lua_blob_take_byte_len(L, 1, &byte_len, &reason));
    TEST_ASSERT_EQUAL_STRING("too large", reason);
    lua_settop(L, 0);
    lua_pushinteger(L, 5);
    TEST_ASSERT_TRUE(H_lua_blob_take_byte_len(L, 1, &byte_len, &reason));
    TEST_ASSERT_EQUAL_INT(5, byte_len);
    H_lua_blob_push_record(L, NULL, false);
    TEST_ASSERT_EQUAL_INT(2, H_lua_blob_fail(L, ""));
    TEST_ASSERT_EQUAL_STRING("error", lua_tostring(L, -1));
}

static void test_table_unset_without_stores(void) {
    H_LuaScriptOptions opt;
    lua_State *L = adopt(NULL);

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));
    lua_pop(L, 2);

    L = adopt("{\"blob\":{\"stores\":[]}}");
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));
    lua_pop(L, 2);
    H_lua_script_options_clear(&opt);
    H_lua_install_blob(L, &opt);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));
    lua_pop(L, 2);

    L = adopt(k_mail_opt);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    TEST_ASSERT_TRUE(lua_istable(L, -1));
    lua_getfield(L, -1, "probe");
    TEST_ASSERT_TRUE(lua_iscfunction(L, -1));
    lua_getfield(L, -2, "put");
    TEST_ASSERT_TRUE(lua_iscfunction(L, -1));
    lua_getfield(L, -3, "get");
    TEST_ASSERT_TRUE(lua_iscfunction(L, -1));
    lua_getfield(L, -4, "info");
    TEST_ASSERT_TRUE(lua_iscfunction(L, -1));
    lua_pop(L, 6);
}

static void test_install_skips_empty_name(void) {
    H_LuaScriptOptions opt;
    lua_State *L;

    memset(&opt, 0, sizeof(opt));
    opt.blob_count = BLOBS_MAX_STORES + 1;
    memcpy(opt.blob_stores[0], "mail", 5);
    L = adopt(NULL);
    lua_pushnil(L);
    lua_setglobal(L, "H");
    H_lua_install_blob(L, &opt);
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));
    lua_pop(L, 1);

    L = adopt(NULL);
    memset(&opt, 0, sizeof(opt));
    opt.blob_count = BLOBS_MAX_STORES + 1;
    memcpy(opt.blob_stores[1], "mail", 5);
    H_lua_install_blob(L, &opt);
    H_lua_inject_job_params(L, k_db);
    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_TRUE(lua_istable(L, 1));
    TEST_ASSERT_EQUAL_INT(1, take_bool(L, 1, "created"));
    TEST_ASSERT_EQUAL_INT(1, object_count());
    TEST_ASSERT_EQUAL_STRING("Acuranzo", g_database);
}

static void test_allowed_put_uses_claim(void) {
    lua_State *L = open_mail();
    char id[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_TRUE(lua_istable(L, 1));
    TEST_ASSERT_EQUAL_INT(1, take_bool(L, 1, "created"));
    TEST_ASSERT_EQUAL_INT(5, take_int(L, 1, "byte_len"));
    TEST_ASSERT_EQUAL_STRING("text/plain", take_string(L, 1, "content_type"));
    copy_id(id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(1, object_count());
    TEST_ASSERT_EQUAL_STRING("Acuranzo", g_database);
    TEST_ASSERT_EQUAL_INT(1, g_registers);
    TEST_ASSERT_EQUAL_STRING(id, g_id);
}

static void test_duplicate_put_ignores_params_write(void) {
    lua_State *L = open_mail();
    char first[BLOB_ID_TEXT_LEN + 1];
    char second[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", "hello", 5));
    copy_id(first, sizeof(first));
    TEST_ASSERT_EQUAL_INT(LUA_OK, luaL_dostring(L,
        "params._hydrogen.database = 'Other'"));
    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_EQUAL_INT(0, take_bool(L, 1, "created"));
    copy_id(second, sizeof(second));
    TEST_ASSERT_EQUAL_STRING(first, second);
    TEST_ASSERT_EQUAL_INT(1, object_count());
    TEST_ASSERT_EQUAL_STRING("Acuranzo", g_database);
    TEST_ASSERT_EQUAL_INT(2, g_registers);
}

static void test_get_returns_plaintext(void) {
    lua_State *L = open_mail();
    char id[BLOB_ID_TEXT_LEN + 1];
    size_t n = 0;
    const char *body;

    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", "hello", 5));
    copy_id(id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "get", "mail", id));
    body = lua_tolstring(L, 1, &n);
    TEST_ASSERT_EQUAL_UINT(5, (unsigned)n);
    TEST_ASSERT_EQUAL_MEMORY("hello", body, 5);
    TEST_ASSERT_EQUAL_STRING("text/plain", lua_tostring(L, 2));
}

static void test_info_omits_created(void) {
    lua_State *L = open_mail();
    char id[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", "hello", 5));
    copy_id(id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(1, call_get(L, "info", "mail", id));
    TEST_ASSERT_TRUE(lua_istable(L, 1));
    TEST_ASSERT_EQUAL_STRING(id, take_string(L, 1, "id"));
    TEST_ASSERT_EQUAL_INT(5, take_int(L, 1, "byte_len"));
    TEST_ASSERT_EQUAL_STRING("text/plain", take_string(L, 1, "content_type"));
    TEST_ASSERT_EQUAL_STRING("2026-12-14T00:00:00Z", take_string(L, 1, "created_at"));
    lua_getfield(L, 1, "created");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));
}

static void test_binary_with_nul(void) {
    lua_State *L = open_mail();
    char body[5] = {'h', 'e', 'l', '\0', 'o'};
    char id[BLOB_ID_TEXT_LEN + 1];
    size_t n = 0;
    const char *got;

    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", body, sizeof(body)));
    TEST_ASSERT_EQUAL_STRING("application/octet-stream",
                             take_string(L, 1, "content_type"));
    copy_id(id, sizeof(id));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "get", "mail", id));
    got = lua_tolstring(L, 1, &n);
    TEST_ASSERT_EQUAL_UINT(5, (unsigned)n);
    TEST_ASSERT_EQUAL_MEMORY(body, got, 5);
    TEST_ASSERT_EQUAL_INT(1, object_count());
}

static void expect_denied(lua_State *L) {
    char id[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_TRUE(blob_plaintext_id((const unsigned char *)"hello", 5,
                                       id, sizeof(id)));
    TEST_ASSERT_EQUAL_INT(2, call_put(L, "share", "hello", 5));
    TEST_ASSERT_EQUAL_STRING("store denied", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "share", id, 5));
    TEST_ASSERT_EQUAL_STRING("store denied", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "get", "share", id));
    TEST_ASSERT_EQUAL_STRING("store denied", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "info", "share", id));
    TEST_ASSERT_EQUAL_STRING("store denied", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
    TEST_ASSERT_EQUAL_INT(0, g_calls);
}

static void test_denied_store(void) {
    expect_denied(open_mail());
}

static void test_unknown_store(void) {
    lua_State *L = adopt("{\"blob\":{\"stores\":[\"mail\",\"other\"]}}");

    H_lua_inject_job_params(L, k_db);
    TEST_ASSERT_EQUAL_INT(2, call_put(L, "other", "hello", 5));
    TEST_ASSERT_EQUAL_STRING("not found", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
    TEST_ASSERT_EQUAL_INT(0, g_calls);
}

static void test_missing_claim(void) {
    lua_State *L = adopt(k_mail_opt);
    const char *shapes[] = {
        NULL,
        "",
        "{",
        "[1]",
        "{}",
        "{\"_hydrogen\":\"nope\"}",
        "{\"_hydrogen\":{}}",
        "{\"_hydrogen\":{\"database\":\"\"}}",
        "{\"_hydrogen\":{\"database\":1}}",
        "true"
    };
    size_t i;

    for (i = 0; i < sizeof(shapes) / sizeof(shapes[0]); i++) {
        H_lua_inject_job_params(L, shapes[i]);
        TEST_ASSERT_EQUAL_INT(2, call_put(L, "mail", "hello", 5));
        TEST_ASSERT_EQUAL_STRING("database claim missing", err_text(L));
    }
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "mail",
        "sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        5));
    TEST_ASSERT_EQUAL_STRING("database claim missing", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "get", "mail",
        "sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    TEST_ASSERT_EQUAL_STRING("database claim missing", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "info", "mail",
        "sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    TEST_ASSERT_EQUAL_STRING("database claim missing", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
    TEST_ASSERT_EQUAL_INT(0, g_calls);
}

static void test_database_too_long(void) {
    lua_State *L = adopt(k_mail_opt);
    char name[257];
    char json[320];
    int wrote;

    memset(name, 'D', 256);
    name[256] = '\0';
    wrote = snprintf(json, sizeof(json),
                     "{\"_hydrogen\":{\"database\":\"%s\"}}", name);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(json));
    H_lua_inject_job_params(L, json);
    TEST_ASSERT_EQUAL_INT(2, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_EQUAL_STRING("error", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
    TEST_ASSERT_EQUAL_INT(0, g_calls);
}

static void test_empty_body(void) {
    lua_State *L = open_mail();

    TEST_ASSERT_EQUAL_INT(2, call_put(L, "mail", "", 0));
    TEST_ASSERT_EQUAL_STRING("error", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
}

static void test_put_too_large(void) {
    lua_State *L = open_mail();

    g_config.blobs.Stores[0].MaxBytes = 4;
    TEST_ASSERT_EQUAL_INT(2, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_EQUAL_STRING("too large", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
}

static void test_probe_miss_conflict_and_hit(void) {
    lua_State *L = open_mail();
    char id[BLOB_ID_TEXT_LEN + 1];
    char missing[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_EQUAL_INT(1, call_put(L, "mail", "hello", 5));
    copy_id(id, sizeof(id));
    TEST_ASSERT_TRUE(blob_plaintext_id((const unsigned char *)"absent", 6,
                                       missing, sizeof(missing)));
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "mail", missing, 6));
    TEST_ASSERT_EQUAL_STRING("not found", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "mail", id, 4));
    TEST_ASSERT_EQUAL_STRING("conflict", err_text(L));
    TEST_ASSERT_EQUAL_INT(1, call_probe(L, "mail", id, 5));
    TEST_ASSERT_TRUE(lua_istable(L, 1));
    TEST_ASSERT_EQUAL_INT(0, take_bool(L, 1, "created"));
    TEST_ASSERT_EQUAL_STRING(id, take_string(L, 1, "id"));
    TEST_ASSERT_EQUAL_STRING("text/plain", take_string(L, 1, "content_type"));
    TEST_ASSERT_EQUAL_INT(1, object_count());
    TEST_ASSERT_EQUAL_STRING("Acuranzo", g_database);
}

static void test_probe_length_rejected(void) {
    lua_State *L = open_mail();
    char id[BLOB_ID_TEXT_LEN + 1];
    int calls;

    TEST_ASSERT_TRUE(blob_plaintext_id((const unsigned char *)"hello", 5,
                                       id, sizeof(id)));
    calls = g_calls;
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "mail", id, 0));
    TEST_ASSERT_EQUAL_STRING("error", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "mail", id, (lua_Integer)INT_MAX + 1));
    TEST_ASSERT_EQUAL_STRING("too large", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "mail", id, (1024 * 1024) + 1));
    TEST_ASSERT_EQUAL_STRING("too large", err_text(L));
    TEST_ASSERT_EQUAL_INT(calls, g_calls);
    TEST_ASSERT_EQUAL_INT(0, object_count());
}

static void test_busy_low_space_and_down(void) {
    lua_State *L = open_mail();

    g_config.blobs.Stores[0].MaxConcurrent = 0;
    TEST_ASSERT_EQUAL_INT(2, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_EQUAL_STRING("busy", err_text(L));
    g_config.blobs.Stores[0].MaxConcurrent = 4;
    g_config.blobs.Stores[0].MinFreeBytes = 1;
    blob_set_free_space_fn(fake_free);
    TEST_ASSERT_EQUAL_INT(2, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_EQUAL_STRING("insufficient storage", err_text(L));
    blob_set_free_space_fn(NULL);
    g_config.blobs.Stores[0].MinFreeBytes = 0;
    blob_stores_open(NULL);
    TEST_ASSERT_EQUAL_INT(2, call_put(L, "mail", "hello", 5));
    TEST_ASSERT_EQUAL_STRING("unavailable", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_probe(L, "mail",
        "sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        5));
    TEST_ASSERT_EQUAL_STRING("unavailable", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
}

static void test_get_miss_and_bad_id(void) {
    lua_State *L = open_mail();
    char missing[BLOB_ID_TEXT_LEN + 1];

    TEST_ASSERT_TRUE(blob_plaintext_id((const unsigned char *)"absent", 6,
                                       missing, sizeof(missing)));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "get", "mail", missing));
    TEST_ASSERT_EQUAL_STRING("not found", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "info", "mail", missing));
    TEST_ASSERT_EQUAL_STRING("not found", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "get", "mail", "nope"));
    TEST_ASSERT_EQUAL_STRING("error", err_text(L));
    TEST_ASSERT_EQUAL_INT(2, call_get(L, "info", "mail", "nope"));
    TEST_ASSERT_EQUAL_STRING("error", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, object_count());
}

static void test_bad_arguments(void) {
    lua_State *L = open_mail();
    char long_name[BLOBS_NAME_MAX + 8];

    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "blob");
    lua_getfield(L, -1, "put");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, "mail");
    TEST_ASSERT_EQUAL_INT(LUA_OK, lua_pcall(L, 1, LUA_MULTRET, 0));
    TEST_ASSERT_EQUAL_STRING("error", err_text(L));

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    lua_pushinteger(L, 2);
    TEST_ASSERT_EQUAL_INT(2, H_lua_blob_put(L));
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING("error", lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushstring(L, "mail");
    lua_pushstring(L, "sha256:aa");
    TEST_ASSERT_EQUAL_INT(2, H_lua_blob_probe(L));
    TEST_ASSERT_EQUAL_STRING("error", lua_tostring(L, -1));

    memset(long_name, 'a', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    TEST_ASSERT_EQUAL_INT(2, call_put(L, long_name, "hello", 5));
    TEST_ASSERT_EQUAL_STRING("store denied", err_text(L));
    TEST_ASSERT_EQUAL_INT(0, g_calls);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_reader_and_status_text);
    RUN_TEST(test_null_and_helper_guards);
    RUN_TEST(test_table_unset_without_stores);
    RUN_TEST(test_install_skips_empty_name);
    RUN_TEST(test_allowed_put_uses_claim);
    RUN_TEST(test_duplicate_put_ignores_params_write);
    RUN_TEST(test_get_returns_plaintext);
    RUN_TEST(test_info_omits_created);
    RUN_TEST(test_binary_with_nul);
    RUN_TEST(test_denied_store);
    RUN_TEST(test_unknown_store);
    RUN_TEST(test_missing_claim);
    RUN_TEST(test_database_too_long);
    RUN_TEST(test_empty_body);
    RUN_TEST(test_put_too_large);
    RUN_TEST(test_probe_miss_conflict_and_hit);
    RUN_TEST(test_probe_length_rejected);
    RUN_TEST(test_busy_low_space_and_down);
    RUN_TEST(test_get_miss_and_bad_id);
    RUN_TEST(test_bad_arguments);
    return UNITY_END();
}
