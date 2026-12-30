/*
 * Unity Test File: H.blob cells
 *
 * An unbound job on a cell-enabled database fails closed. A bound job
 * uses the trusted database, and two session cells do not see each other.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/conduit/helpers/claim_params.h>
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

typedef struct LuaRow {
    bool used;
    int32_t cell;
    int byte_len;
    char id[BLOB_ID_TEXT_LEN + 1];
    char type[80];
} LuaRow;

static const unsigned char k_png[] = {
    0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 'c', 'e', 'l', 'l'
};

static const char *k_mail_opt = "{\"blob\":{\"stores\":[\"mail\"]}}";
static const char *k_db = "{\"_hydrogen\":{\"database\":\"Acuranzo\"}}";

static AppConfig *g_saved_config;
static AppConfig g_config;
static char g_root[PATH_MAX];
static char g_mail[] = "mail";
static char g_acuranzo[] = "Acuranzo";
static char g_trusted[] = "Trusted";
static char g_claim[] = "tree_id";
static lua_State *g_L;
static LuaRow g_rows[ROW_MAX];
static int g_calls;
static int g_bad_ref;
static int g_last_ref;
static char g_lock_owner[UUID_STR_LEN];
static char g_seen_db[64];
static char g_id[BLOB_ID_TEXT_LEN + 1];

static void test_unbound_cell_is_denied(void);
static void test_bound_cells_are_isolated(void);
static void test_unset_blob_cell_stays_legacy(void);
static void test_trusted_database_wins(void);
static void remove_tree(const char *path);
static bool seam_execute(const char *database, int query_ref, const char *params_json,
                         blob_repo_callback_fn callback, void *user_data);
static void fill_store(void);
static void arm_db(char *name, char *claim);
static void bind_cell(int user, const char *database, int cell);
static void prep(const char *method);
static void call_put(const unsigned char *bytes, size_t n);
static void call_get(const char *id);
static void assert_fail(const char *message);
static void assert_png_back(void);
static const char *field_string(const char *key);
static int field_bool(const char *key);
static bool name_missing(const char *name);
static bool object_file(int32_t cell, const char *id);

void setUp(void) {
    char tmpl[] = "/tmp/hbluaXXXXXX";
    char *made;
    size_t i;

    g_saved_config = app_config;
    memset(&g_config, 0, sizeof(g_config));
    memset(g_rows, 0, sizeof(g_rows));
    memset(g_seen_db, 0, sizeof(g_seen_db));
    memset(g_id, 0, sizeof(g_id));
    g_calls = 0;
    g_bad_ref = 0;
    g_last_ref = 0;
    g_lock_owner[0] = '\0';
    g_L = NULL;
    g_root[0] = '\0';
    made = mkdtemp(tmpl);
    TEST_ASSERT_NOT_NULL(made);
    TEST_ASSERT_TRUE(blob_copy_text(g_root, sizeof(g_root), made));
    fill_store();
    app_config = &g_config;
    blob_stores_open(&g_config.blobs);
    TEST_ASSERT_TRUE(blob_store_is_ready(0));
    blob_set_free_space_fn(NULL);
    blob_repo_set_hooks(NULL);
    blob_repo_set_executor(seam_execute);
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        blob_inflight_release(i);
        blob_inflight_release(i);
    }
    g_L = H_lua_create_context_ex(k_mail_opt);
    TEST_ASSERT_NOT_NULL(g_L);
    H_lua_inject_job_params(g_L, k_db);
}

void tearDown(void) {
    size_t i;

    if (g_L) {
        scripting_session_clear(g_L);
        H_lua_destroy_context(g_L);
        g_L = NULL;
    }
    scripting_session_shutdown();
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
    app_config = g_saved_config;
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

static LuaRow *find_row(int32_t cell, const char *id) {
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
        g_calls++;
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
        LuaRow *found = id[0] != '\0' ? find_row(cell, id) : NULL;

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
        LuaRow *found = find_row(cell, id);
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

    g_config.blobs.Enabled = true;
    g_config.blobs.StoreCount = 1;
    store = &g_config.blobs.Stores[0];
    memset(store, 0, sizeof(*store));
    store->Name = g_mail;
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

static void arm_db(char *name, char *claim) {
    DatabaseConnection *conn = &g_config.databases.connections[0];

    memset(conn, 0, sizeof(*conn));
    conn->name = name;
    conn->connection_name = name;
    conn->enabled = true;
    conn->blob_cell = claim;
    g_config.databases.connection_count = 1;
}

static void bind_cell(int user, const char *database, int cell) {
    json_t *session = json_object();

    TEST_ASSERT_NOT_NULL(session);
    json_object_set_new(session, "tree_id", json_integer(cell));
    TEST_ASSERT_TRUE(scripting_session_bind(g_L, user, database, session));
    json_decref(session);
}

static void prep(const char *method) {
    lua_settop(g_L, 0);
    lua_getglobal(g_L, "H");
    lua_getfield(g_L, -1, "blob");
    lua_getfield(g_L, -1, method);
    lua_remove(g_L, -2);
    lua_remove(g_L, -2);
}

static void call_put(const unsigned char *bytes, size_t n) {
    int rc;

    prep("put");
    lua_pushstring(g_L, "mail");
    lua_pushlstring(g_L, (const char *)bytes, n);
    rc = lua_pcall(g_L, 2, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
}

static void call_get(const char *id) {
    int rc;

    prep("get");
    lua_pushstring(g_L, "mail");
    lua_pushstring(g_L, id);
    rc = lua_pcall(g_L, 2, LUA_MULTRET, 0);
    TEST_ASSERT_EQUAL_INT(LUA_OK, rc);
}

static void assert_fail(const char *message) {
    const char *text;

    TEST_ASSERT_EQUAL_INT(2, lua_gettop(g_L));
    TEST_ASSERT_TRUE(lua_isnil(g_L, 1));
    text = lua_tostring(g_L, 2);
    TEST_ASSERT_EQUAL_STRING(message, text);
}

static void assert_png_back(void) {
    size_t n = 0;
    const char *bytes;
    const char *type;

    TEST_ASSERT_EQUAL_INT(2, lua_gettop(g_L));
    TEST_ASSERT_FALSE(lua_isnil(g_L, 1));
    bytes = lua_tolstring(g_L, 1, &n);
    TEST_ASSERT_NOT_NULL(bytes);
    TEST_ASSERT_EQUAL_UINT(sizeof(k_png), (unsigned)n);
    TEST_ASSERT_EQUAL_MEMORY(k_png, bytes, sizeof(k_png));
    type = lua_tostring(g_L, 2);
    TEST_ASSERT_EQUAL_STRING("image/png", type);
}

static const char *field_string(const char *key) {
    const char *value;

    lua_getfield(g_L, 1, key);
    value = lua_tostring(g_L, -1);
    TEST_ASSERT_NOT_NULL(value);
    TEST_ASSERT_TRUE(strlen(value) < sizeof(g_id));
    memcpy(g_id, value, strlen(value) + 1);
    lua_pop(g_L, 1);
    return g_id;
}

static int field_bool(const char *key) {
    int value;

    lua_getfield(g_L, 1, key);
    TEST_ASSERT_TRUE(lua_isboolean(g_L, -1));
    value = lua_toboolean(g_L, -1);
    lua_pop(g_L, 1);
    return value;
}

static bool name_missing(const char *name) {
    char path[PATH_MAX];
    struct stat st;

    if (!blob_join(path, sizeof(path), g_root, name)) {
        return false;
    }
    return lstat(path, &st) != 0 && errno == ENOENT;
}

static bool object_file(int32_t cell, const char *id) {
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

static void test_unbound_cell_is_denied(void) {
    arm_db(g_acuranzo, g_claim);
    call_put(k_png, sizeof(k_png));
    assert_fail(CONDUIT_CLAIM_MISMATCH_ERROR);
    TEST_ASSERT_EQUAL_INT(0, g_calls);
    TEST_ASSERT_TRUE(name_missing("1"));
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static void test_bound_cells_are_isolated(void) {
    const char *id;
    char saved[BLOB_ID_TEXT_LEN + 1];

    arm_db(g_acuranzo, g_claim);
    bind_cell(7, g_acuranzo, 1);
    call_put(k_png, sizeof(k_png));
    TEST_ASSERT_EQUAL_INT(1, lua_gettop(g_L));
    TEST_ASSERT_TRUE(field_bool("created"));
    TEST_ASSERT_EQUAL_STRING("image/png", field_string("content_type"));
    id = field_string("id");
    TEST_ASSERT_TRUE(strlen(id) < sizeof(saved));
    memcpy(saved, id, strlen(id) + 1);
    TEST_ASSERT_EQUAL_INT(1, g_calls);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_REGISTER, g_last_ref);
    TEST_ASSERT_EQUAL_STRING(g_acuranzo, g_seen_db);
    TEST_ASSERT_TRUE(object_file(1, saved));

    scripting_session_clear(g_L);
    bind_cell(7, g_acuranzo, 2);
    call_get(saved);
    assert_fail("not found");
    TEST_ASSERT_TRUE(name_missing("2"));

    scripting_session_clear(g_L);
    bind_cell(7, g_acuranzo, 1);
    call_get(saved);
    assert_png_back();
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_GET, g_last_ref);
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static void test_unset_blob_cell_stays_legacy(void) {
    const char *id;

    arm_db(g_acuranzo, NULL);
    call_put(k_png, sizeof(k_png));
    TEST_ASSERT_EQUAL_INT(1, lua_gettop(g_L));
    TEST_ASSERT_TRUE(field_bool("created"));
    id = field_string("id");
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_REGISTER, g_last_ref);
    TEST_ASSERT_EQUAL_STRING(g_acuranzo, g_seen_db);
    TEST_ASSERT_TRUE(object_file(0, id));
    TEST_ASSERT_TRUE(name_missing("1"));
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

static void test_trusted_database_wins(void) {
    arm_db(g_trusted, g_claim);
    bind_cell(4, g_trusted, 1);
    call_put(k_png, sizeof(k_png));
    TEST_ASSERT_EQUAL_INT(1, lua_gettop(g_L));
    TEST_ASSERT_TRUE(field_bool("created"));
    TEST_ASSERT_EQUAL_STRING(g_trusted, g_seen_db);
    TEST_ASSERT_EQUAL_INT(BLOB_QREF_CELL_REGISTER, g_last_ref);
    TEST_ASSERT_TRUE(object_file(1, field_string("id")));
    TEST_ASSERT_EQUAL_INT(0, g_bad_ref);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_unbound_cell_is_denied);
    RUN_TEST(test_bound_cells_are_isolated);
    RUN_TEST(test_unset_blob_cell_stays_legacy);
    RUN_TEST(test_trusted_database_wins);
    return UNITY_END();
}
