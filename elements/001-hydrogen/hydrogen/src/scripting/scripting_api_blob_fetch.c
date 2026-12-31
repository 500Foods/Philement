/*
 * Lua H.blob.fetch.
 *
 * The database and the cell come from the trusted session.
 * Disabled is reported before the URL or the headers are read.
 * Success is one table. Failure is nil, a code, and a detail.
 */

#include <src/hydrogen.h>

#include <string.h>

#include <src/blob/blob_url.h>
#include <src/scripting/scripting_api_blob.h>

int H_lua_blob_fail3(lua_State *L, const char *code, const char *detail) {
    if (!L) {
        return 0;
    }
    lua_pushnil(L);
    if (!code || code[0] == '\0') {
        lua_pushstring(L, "error");
    } else {
        lua_pushstring(L, code);
    }
    lua_pushstring(L, detail ? detail : "");
    return 3;
}

int H_lua_blob_fetch(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    char url[BLOB_URL_URL_CAP];
    const char *reason = "error";
    const char *text;
    const char *err;
    const BlobStoreConfig *store = NULL;
    size_t index = 0;
    size_t url_len = 0;
    int32_t cell = 0;
    int timeout = 0;
    int max_bytes = 0;
    BlobUrlFetchOpts opts;
    BlobUrlResult result;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 1 || lua_type(L, 1) != LUA_TSTRING) {
        return H_lua_blob_fail(L, "error");
    }
    if (!H_lua_blob_copy_stack_string(L, 1, store_name, sizeof(store_name))) {
        return H_lua_blob_fail(L, "store denied");
    }
    if (!H_lua_blob_resolve(L, store_name, &index, &store, database, sizeof(database),
                            &reason) || !store) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_select_cell(L, store_name, database, sizeof(database), &cell, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    if (!store->UrlImport.Enabled) {
        return H_lua_blob_fail3(L, BLOB_URL_ERR_DISABLED,
                                blob_url_detail_for(BLOB_URL_ERR_DISABLED));
    }
    if (lua_gettop(L) < 2 || lua_type(L, 2) != LUA_TSTRING) {
        return H_lua_blob_fail(L, "error");
    }
    text = lua_tolstring(L, 2, &url_len);
    if (!text || url_len == 0 || url_len >= sizeof(url) || strlen(text) != url_len) {
        return H_lua_blob_fail3(L, BLOB_URL_ERR_INVALID, blob_url_detail_for(BLOB_URL_ERR_INVALID));
    }
    memcpy(url, text, url_len + 1);
    memset(&opts, 0, sizeof(opts));
    if (lua_gettop(L) >= 3 && !lua_isnil(L, 3)) {
        if (!lua_istable(L, 3) ||
            !H_lua_blob_opt_int(L, 3, "timeout_seconds", &timeout) ||
            !H_lua_blob_opt_int(L, 3, "max_bytes", &max_bytes) ||
            timeout < 0 || max_bytes < 0) {
            return H_lua_blob_fail(L, "error");
        }
        lua_getfield(L, 3, "headers");
        if (!lua_isnil(L, -1)) {
            int headers_at;

            if (!lua_istable(L, -1)) {
                return H_lua_blob_fail(L, "error");
            }
            headers_at = lua_gettop(L);
            lua_pushnil(L);
            while (lua_next(L, headers_at) != 0) {
                size_t name_len = 0;
                size_t value_len = 0;
                const char *name;
                const char *value;

                if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TSTRING) {
                    return H_lua_blob_fail(L, "error");
                }
                name = lua_tolstring(L, -2, &name_len);
                value = lua_tolstring(L, -1, &value_len);
                if (opts.header_count >= BLOB_URL_HEADER_MAX) {
                    return H_lua_blob_fail3(L, BLOB_URL_ERR_INVALID, "too many headers");
                }
                if (!name || !value || name_len != strlen(name) || value_len != strlen(value) ||
                    name_len >= BLOB_URL_HEADER_NAME || value_len >= BLOB_URL_HEADER_VALUE ||
                    !blob_url_header_allowed(name, value)) {
                    return H_lua_blob_fail3(L, BLOB_URL_ERR_INVALID, "header not allowed");
                }
                memcpy(opts.header_name[opts.header_count], name, name_len + 1);
                memcpy(opts.header_value[opts.header_count], value, value_len + 1);
                opts.header_count++;
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
    }
    opts.timeout_seconds = timeout;
    opts.max_bytes = max_bytes;
    err = blob_url_fetch(index, store, database, cell, url, &opts, &result);
    if (err) {
        return H_lua_blob_fail3(L, err, result.detail[0] != '\0' ? result.detail
                                                                 : blob_url_detail_for(err));
    }
    lua_newtable(L);
    lua_pushstring(L, result.id);
    lua_setfield(L, -2, "id");
    lua_pushinteger(L, (lua_Integer)result.byte_len);
    lua_setfield(L, -2, "byte_len");
    lua_pushstring(L, result.content_type);
    lua_setfield(L, -2, "content_type");
    lua_pushstring(L, result.sniffed_mime);
    lua_setfield(L, -2, "sniffed_mime");
    lua_pushstring(L, result.final_url);
    lua_setfield(L, -2, "final_url");
    lua_pushinteger(L, (lua_Integer)result.redirect_count);
    lua_setfield(L, -2, "redirect_count");
    lua_pushboolean(L, result.created);
    lua_setfield(L, -2, "created");
    lua_pushstring(L, result.created_at);
    lua_setfield(L, -2, "created_at");
    return 1;
}
