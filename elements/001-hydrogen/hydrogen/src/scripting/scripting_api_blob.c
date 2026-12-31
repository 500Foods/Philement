/*
 * Lua H.blob.
 *
 * probe, put, get, and info call the store core. There is no HTTP
 * token and no WriteRoles check. An opted-in probe passes writer
 * true, so a hit inserts the registry row.
 * The database string is copied from the registry at call time.
 * H_lua_inject_job_params fills that slot from params JSON before
 * the chunk runs. The live params table is not read again.
 */

#include <src/hydrogen.h>

#include <limits.h>
#include <string.h>

#include <lua.h>
#include <jansson.h>

#include "scripting_api_blob.h"
#include <src/api/blob/blob_api.h>
#include <src/api/conduit/helpers/claim_params.h>
#include <src/scripting/scripting_session.h>

static const char g_lua_blob_stores_key = 0;
static const char g_lua_blob_database_key = 0;

ssize_t H_lua_blob_mem_read(void *user, void *buf, size_t len) {
    HLuaBlobMem *mem = user;
    size_t n;

    if (!mem || !buf) {
        return -1;
    }
    if (mem->off >= mem->len || len == 0) {
        return 0;
    }
    n = mem->len - mem->off;
    if (n > len) {
        n = len;
    }
    if (!mem->data) {
        return -1;
    }
    memcpy(buf, mem->data + mem->off, n);
    mem->off += n;
    return (ssize_t)n;
}

const char *H_lua_blob_status_text(BlobStatus status) {
    switch (status) {
        case BLOB_STATUS_OK:
            return "ok";
        case BLOB_STATUS_NOT_FOUND:
            return "not found";
        case BLOB_STATUS_CONFLICT:
            return "conflict";
        case BLOB_STATUS_TOO_LARGE:
            return "too large";
        case BLOB_STATUS_LOW_SPACE:
            return "insufficient storage";
        case BLOB_STATUS_BUSY:
            return "busy";
        case BLOB_STATUS_DOWN:
            return "unavailable";
        case BLOB_STATUS_QUOTA:
            return BLOB_QUOTA_ERROR;
        case BLOB_STATUS_ERROR:
        default:
            return "error";
    }
}

int H_lua_blob_fail(lua_State *L, const char *message) {
    if (!L) {
        return 0;
    }
    lua_pushnil(L);
    if (!message || message[0] == '\0') {
        lua_pushstring(L, "error");
    } else {
        lua_pushstring(L, message);
    }
    return 2;
}

void H_lua_blob_snapshot_database(lua_State *L, const json_t *root) {
    const char *name = NULL;

    if (!L) {
        return;
    }
    if (json_is_object(root)) {
        const json_t *hydrogen = json_object_get(root, "_hydrogen");

        if (json_is_object(hydrogen)) {
            const json_t *database = json_object_get(hydrogen, "database");

            if (json_is_string(database)) {
                name = json_string_value(database);
            }
        }
    }
    lua_pushlightuserdata(L, (void *)&g_lua_blob_database_key);
    if (!name || name[0] == '\0') {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, name);
    }
    lua_settable(L, LUA_REGISTRYINDEX);
}

void H_lua_install_blob(lua_State *L, const H_LuaScriptOptions *opt) {
    int limit;
    int i;

    if (!L || !opt || opt->blob_count < 1) {
        return;
    }
    lua_getglobal(L, "H");
    if (lua_type(L, -1) != LUA_TTABLE) {
        log_this(SR_SCRIPTING, "H_lua_install_blob: H table missing",
                 LOG_LEVEL_ERROR, 0);
        lua_pop(L, 1);
        return;
    }

    limit = opt->blob_count;
    if (limit > BLOBS_MAX_STORES) {
        limit = BLOBS_MAX_STORES;
    }
    lua_pushlightuserdata(L, (void *)&g_lua_blob_stores_key);
    lua_newtable(L);
    for (i = 0; i < limit; i++) {
        if (opt->blob_stores[i][0] == '\0') {
            continue;
        }
        lua_pushstring(L, opt->blob_stores[i]);
        lua_rawseti(L, -2, (lua_Integer)(lua_rawlen(L, -2) + 1));
    }
    lua_settable(L, LUA_REGISTRYINDEX);

    lua_newtable(L);
    lua_pushcfunction(L, H_lua_blob_probe);
    lua_setfield(L, -2, "probe");
    lua_pushcfunction(L, H_lua_blob_put);
    lua_setfield(L, -2, "put");
    lua_pushcfunction(L, H_lua_blob_get);
    lua_setfield(L, -2, "get");
    lua_pushcfunction(L, H_lua_blob_info);
    lua_setfield(L, -2, "info");
    lua_pushcfunction(L, H_lua_blob_usage);
    lua_setfield(L, -2, "usage");
    lua_pushcfunction(L, H_lua_blob_mint_upload_token);
    lua_setfield(L, -2, "mint_upload_token");
    lua_pushcfunction(L, H_lua_blob_fetch);
    lua_setfield(L, -2, "fetch");
    lua_setfield(L, -2, "blob");
    lua_pop(L, 1);
}

bool H_lua_blob_store_allowed(lua_State *L, const char *store_name) {
    size_t n;
    size_t i;

    if (!L || !store_name || store_name[0] == '\0') {
        return false;
    }
    lua_pushlightuserdata(L, (void *)&g_lua_blob_stores_key);
    lua_gettable(L, LUA_REGISTRYINDEX);
    if (lua_type(L, -1) != LUA_TTABLE) {
        lua_pop(L, 1);
        return false;
    }
    n = (size_t)lua_rawlen(L, -1);
    for (i = 1; i <= n; i++) {
        const char *item = NULL;

        lua_rawgeti(L, -1, (lua_Integer)i);
        if (lua_type(L, -1) == LUA_TSTRING) {
            item = lua_tostring(L, -1);
        }
        if (item && strcmp(item, store_name) == 0) {
            lua_pop(L, 2);
            return true;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return false;
}

bool H_lua_blob_copy_database(lua_State *L, char *dst, size_t dst_len,
                              const char **reason) {
    size_t n = 0;
    const char *text;

    if (reason) {
        *reason = "database claim missing";
    }
    if (!L || !dst || dst_len == 0) {
        return false;
    }
    dst[0] = '\0';
    lua_pushlightuserdata(L, (void *)&g_lua_blob_database_key);
    lua_gettable(L, LUA_REGISTRYINDEX);
    if (lua_type(L, -1) != LUA_TSTRING) {
        lua_pop(L, 1);
        return false;
    }
    text = lua_tolstring(L, -1, &n);
    if (!text || n == 0) {
        lua_pop(L, 1);
        return false;
    }
    if (n >= dst_len) {
        lua_pop(L, 1);
        if (reason) {
            *reason = "error";
        }
        return false;
    }
    memcpy(dst, text, n + 1);
    lua_pop(L, 1);
    return true;
}

bool H_lua_blob_copy_stack_string(lua_State *L, int index, char *dst,
                                  size_t dst_len) {
    size_t n = 0;
    const char *text;

    if (!L || !dst || dst_len == 0 || lua_type(L, index) != LUA_TSTRING) {
        return false;
    }
    text = lua_tolstring(L, index, &n);
    if (!text || n >= dst_len) {
        return false;
    }
    memcpy(dst, text, n + 1);
    return true;
}

bool H_lua_blob_resolve(lua_State *L, const char *store_name, size_t *index,
                        const BlobStoreConfig **store, char *database,
                        size_t database_len, const char **reason) {
    size_t found = 0;

    if (!reason) {
        return false;
    }
    *reason = "error";
    if (!H_lua_blob_store_allowed(L, store_name)) {
        *reason = "store denied";
        return false;
    }
    if (!H_lua_blob_copy_database(L, database, database_len, reason)) {
        return false;
    }
    if (!app_config ||
            !blob_api_find_store(&app_config->blobs, store_name, &found)) {
        *reason = "not found";
        return false;
    }
    if (index) {
        *index = found;
    }
    if (store) {
        *store = &app_config->blobs.Stores[found];
    }
    return true;
}

bool H_lua_blob_select_cell(const lua_State *L, const char *store_name,
                            char *database, size_t database_len,
                            int32_t *cell, const char **reason) {
    ScriptingSessionView view;
    BlobCellKind kind;
    int32_t resolved = 0;

    if (cell) {
        *cell = 0;
    }
    if (!reason) {
        return false;
    }
    *reason = "error";
    memset(&view, 0, sizeof(view));
    if (scripting_session_export(L, &view) == SCRIPTING_SESSION_COPY_FAILED) {
        scripting_session_release(&view);
        return false;
    }
    if (view.status == SCRIPTING_SESSION_EXPORTED &&
        view.database && view.database[0] != '\0') {
        if (!database || !blob_copy_text(database, database_len, view.database)) {
            scripting_session_release(&view);
            return false;
        }
    }
    kind = blob_cell_for_database(database, view.session, view.user_id,
                                  store_name, &resolved);
    scripting_session_release(&view);
    if (kind == BLOB_CELL_DENIED) {
        *reason = CONDUIT_CLAIM_MISMATCH_ERROR;
        return false;
    }
    if (cell) {
        *cell = resolved;
    }
    return true;
}

bool H_lua_blob_take_byte_len(lua_State *L, int index, int *out,
                              const char **reason) {
    lua_Integer n;

    if (!reason || !out) {
        return false;
    }
    *reason = "error";
    if (!L || !lua_isinteger(L, index)) {
        return false;
    }
    n = lua_tointeger(L, index);
    if (n < 1) {
        return false;
    }
    if (n > (lua_Integer)INT_MAX) {
        *reason = "too large";
        return false;
    }
    *out = (int)n;
    return true;
}

void H_lua_blob_push_record(lua_State *L, const BlobResult *result,
                            bool with_created) {
    if (!L || !result) {
        return;
    }
    lua_newtable(L);
    lua_pushstring(L, result->id);
    lua_setfield(L, -2, "id");
    lua_pushinteger(L, (lua_Integer)result->byte_len);
    lua_setfield(L, -2, "byte_len");
    lua_pushstring(L, result->content_type);
    lua_setfield(L, -2, "content_type");
    if (with_created) {
        lua_pushboolean(L, result->created);
        lua_setfield(L, -2, "created");
        return;
    }
    lua_pushstring(L, result->created_at);
    lua_setfield(L, -2, "created_at");
}

int H_lua_blob_put(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    const char *reason = "error";
    const char *bytes;
    size_t nbytes = 0;
    size_t index = 0;
    const BlobStoreConfig *store = NULL;
    int32_t cell = 0;
    HLuaBlobMem mem;
    BlobReader reader;
    BlobResult result;
    BlobStatus status;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 2 || lua_type(L, 1) != LUA_TSTRING ||
            lua_type(L, 2) != LUA_TSTRING) {
        return H_lua_blob_fail(L, "error");
    }
    if (!H_lua_blob_copy_stack_string(L, 1, store_name, sizeof(store_name))) {
        return H_lua_blob_fail(L, "store denied");
    }
    if (!H_lua_blob_resolve(L, store_name, &index, &store, database,
                            sizeof(database), &reason) || !store) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_select_cell(L, store_name, database, sizeof(database),
                                &cell, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    bytes = lua_tolstring(L, 2, &nbytes);
    if (!bytes) {
        return H_lua_blob_fail(L, "error");
    }
    memset(&mem, 0, sizeof(mem));
    mem.data = bytes;
    mem.len = nbytes;
    reader.read = H_lua_blob_mem_read;
    reader.user = &mem;
    memset(&result, 0, sizeof(result));
    status = cell > 0
        ? blob_put_in(index, store, database, NULL, &reader, &result, cell)
        : blob_put(index, store, database, NULL, &reader, &result);
    if (status != BLOB_STATUS_OK) {
        blob_result_free(&result);
        return H_lua_blob_fail(L, H_lua_blob_status_text(status));
    }
    H_lua_blob_push_record(L, &result, true);
    blob_result_free(&result);
    return 1;
}

int H_lua_blob_probe(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char id[BLOB_ID_TEXT_LEN + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    const char *reason = "error";
    size_t index = 0;
    const BlobStoreConfig *store = NULL;
    int byte_len = 0;
    int32_t cell = 0;
    BlobResult result;
    BlobStatus status;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 3 || lua_type(L, 1) != LUA_TSTRING ||
            lua_type(L, 2) != LUA_TSTRING || !lua_isinteger(L, 3)) {
        return H_lua_blob_fail(L, "error");
    }
    if (!H_lua_blob_copy_stack_string(L, 1, store_name, sizeof(store_name))) {
        return H_lua_blob_fail(L, "store denied");
    }
    if (!H_lua_blob_resolve(L, store_name, &index, &store, database,
                            sizeof(database), &reason) || !store) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_select_cell(L, store_name, database, sizeof(database),
                                &cell, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_take_byte_len(L, 3, &byte_len, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_copy_stack_string(L, 2, id, sizeof(id))) {
        return H_lua_blob_fail(L, "error");
    }
    memset(&result, 0, sizeof(result));
    status = cell > 0
        ? blob_probe_in(index, store, database, id, byte_len, true, &result, cell)
        : blob_probe(index, store, database, id, byte_len, true, &result);
    if (status != BLOB_STATUS_OK) {
        blob_result_free(&result);
        return H_lua_blob_fail(L, H_lua_blob_status_text(status));
    }
    H_lua_blob_push_record(L, &result, true);
    blob_result_free(&result);
    return 1;
}

int H_lua_blob_get(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char id[BLOB_ID_TEXT_LEN + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    const char *reason = "error";
    size_t index = 0;
    const BlobStoreConfig *store = NULL;
    BlobResult result;
    BlobStatus status;
    int32_t cell = 0;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 2 || lua_type(L, 1) != LUA_TSTRING ||
            lua_type(L, 2) != LUA_TSTRING) {
        return H_lua_blob_fail(L, "error");
    }
    if (!H_lua_blob_copy_stack_string(L, 1, store_name, sizeof(store_name))) {
        return H_lua_blob_fail(L, "store denied");
    }
    if (!H_lua_blob_resolve(L, store_name, &index, &store, database,
                            sizeof(database), &reason) || !store) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_select_cell(L, store_name, database, sizeof(database),
                                &cell, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_copy_stack_string(L, 2, id, sizeof(id))) {
        return H_lua_blob_fail(L, "error");
    }
    memset(&result, 0, sizeof(result));
    status = cell > 0
        ? blob_get_in(index, store, database, id, &result, cell)
        : blob_get(index, store, database, id, &result);
    if (status != BLOB_STATUS_OK || !result.plain) {
        const char *text = "error";

        if (status != BLOB_STATUS_OK) {
            text = H_lua_blob_status_text(status);
        }
        blob_result_free(&result);
        return H_lua_blob_fail(L, text);
    }
    lua_pushlstring(L, (const char *)result.plain, result.plain_len);
    lua_pushstring(L, result.content_type);
    blob_result_free(&result);
    return 2;
}

int H_lua_blob_info(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char id[BLOB_ID_TEXT_LEN + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    const char *reason = "error";
    size_t index = 0;
    const BlobStoreConfig *store = NULL;
    BlobResult result;
    BlobStatus status;
    int32_t cell = 0;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 2 || lua_type(L, 1) != LUA_TSTRING ||
            lua_type(L, 2) != LUA_TSTRING) {
        return H_lua_blob_fail(L, "error");
    }
    if (!H_lua_blob_copy_stack_string(L, 1, store_name, sizeof(store_name))) {
        return H_lua_blob_fail(L, "store denied");
    }
    if (!H_lua_blob_resolve(L, store_name, &index, &store, database,
                            sizeof(database), &reason) || !store) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_select_cell(L, store_name, database, sizeof(database),
                                &cell, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_copy_stack_string(L, 2, id, sizeof(id))) {
        return H_lua_blob_fail(L, "error");
    }
    memset(&result, 0, sizeof(result));
    status = cell > 0
        ? blob_get_in(index, store, database, id, &result, cell)
        : blob_get(index, store, database, id, &result);
    if (status != BLOB_STATUS_OK) {
        blob_result_free(&result);
        return H_lua_blob_fail(L, H_lua_blob_status_text(status));
    }
    H_lua_blob_push_record(L, &result, false);
    blob_result_free(&result);
    return 1;
}

int H_lua_blob_usage(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    const char *reason = "error";
    size_t index = 0;
    const BlobStoreConfig *store = NULL;
    int32_t cell = 0;
    BlobUsage usage;
    BlobStatus status;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 1 || lua_type(L, 1) != LUA_TSTRING) {
        return H_lua_blob_fail(L, "error");
    }
    if (!H_lua_blob_copy_stack_string(L, 1, store_name, sizeof(store_name))) {
        return H_lua_blob_fail(L, "store denied");
    }
    if (!H_lua_blob_resolve(L, store_name, &index, &store, database,
                            sizeof(database), &reason) || !store) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_select_cell(L, store_name, database, sizeof(database),
                                &cell, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    memset(&usage, 0, sizeof(usage));
    status = blob_cell_report(index, store, database, cell, &usage);
    if (status != BLOB_STATUS_OK) {
        return H_lua_blob_fail(L, H_lua_blob_status_text(status));
    }
    lua_newtable(L);
    lua_pushstring(L, store_name);
    lua_setfield(L, -2, "store");
    lua_pushinteger(L, (lua_Integer)cell);
    lua_setfield(L, -2, "cell");
    lua_pushinteger(L, (lua_Integer)usage.files);
    lua_setfield(L, -2, "files");
    lua_pushinteger(L, (lua_Integer)usage.bytes);
    lua_setfield(L, -2, "bytes");
    lua_pushinteger(L, (lua_Integer)usage.stored_bytes);
    lua_setfield(L, -2, "stored_bytes");
    if (usage.has_quota) {
        lua_pushinteger(L, (lua_Integer)usage.quota_bytes);
        lua_setfield(L, -2, "quota_bytes");
        if (usage.quota[0] != '\0') {
            lua_pushstring(L, usage.quota);
            lua_setfield(L, -2, "quota");
        }
    }
    return 1;
}
