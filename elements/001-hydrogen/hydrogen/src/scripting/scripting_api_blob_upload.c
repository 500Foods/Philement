/*
 * Lua H.blob.mint_upload_token.
 *
 * The database and the cell come from the trusted session. Lua cannot
 * choose them. The returned path is the capability URL.
 */

#include <src/hydrogen.h>

#include <string.h>
#include <time.h>

#include <src/api/blob/blob_signed.h>
#include <src/scripting/scripting_api_blob.h>

bool H_lua_blob_opt_int(lua_State *L, int table, const char *field, int *out) {
    if (!L || !field || !out || !lua_istable(L, table)) {
        return false;
    }
    lua_getfield(L, table, field);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_isinteger(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    *out = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    return true;
}

bool H_lua_blob_opt_bool(lua_State *L, int table, const char *field, int *out) {
    if (!L || !field || !out || !lua_istable(L, table)) {
        return false;
    }
    lua_getfield(L, table, field);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (lua_type(L, -1) != LUA_TBOOLEAN) {
        lua_pop(L, 1);
        return false;
    }
    *out = lua_toboolean(L, -1) ? 1 : 0;
    lua_pop(L, 1);
    return true;
}

bool H_lua_blob_opt_text(lua_State *L, int table, const char *field, char *dst,
                         size_t dst_len, bool *present) {
    size_t n = 0;
    const char *text;

    if (present) {
        *present = false;
    }
    if (!L || !field || !dst || dst_len == 0 || !lua_istable(L, table)) {
        return false;
    }
    dst[0] = '\0';
    lua_getfield(L, table, field);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (lua_type(L, -1) != LUA_TSTRING) {
        lua_pop(L, 1);
        return false;
    }
    text = lua_tolstring(L, -1, &n);
    if (!text || n == 0 || n >= dst_len) {
        lua_pop(L, 1);
        return false;
    }
    memcpy(dst, text, n + 1);
    lua_pop(L, 1);
    if (present) {
        *present = true;
    }
    return true;
}

int H_lua_blob_mint_upload_token(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    char sha[BLOB_ID_HEX_LEN + 1];
    char content_type[BLOBS_SIGNED_MIME_LEN];
    const char *reason = "error";
    const char *prefix = NULL;
    const char *err;
    const BlobStoreConfig *store = NULL;
    size_t index = 0;
    int32_t cell = 0;
    bool has_sha = false;
    bool has_type = false;
    BlobSignedMintOpts opts;
    BlobSignedMintOut minted;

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
    memset(&opts, 0, sizeof(opts));
    opts.single_use = -1;
    sha[0] = '\0';
    content_type[0] = '\0';
    if (lua_gettop(L) >= 2 && !lua_isnil(L, 2)) {
        if (!lua_istable(L, 2) ||
            !H_lua_blob_opt_int(L, 2, "ttl_seconds", &opts.ttl_seconds) ||
            !H_lua_blob_opt_int(L, 2, "max_bytes", &opts.max_bytes) ||
            !H_lua_blob_opt_bool(L, 2, "single_use", &opts.single_use) ||
            !H_lua_blob_opt_text(L, 2, "sha256", sha, sizeof(sha), &has_sha) ||
            !H_lua_blob_opt_text(L, 2, "content_type", content_type, sizeof(content_type),
                                 &has_type)) {
            return H_lua_blob_fail(L, "error");
        }
    }
    if (has_sha) {
        opts.sha256 = sha;
    }
    if (has_type) {
        opts.content_type = content_type;
    }
    if (app_config && app_config->api.prefix) {
        prefix = app_config->api.prefix;
    }
    err = blob_signed_mint(store, database, cell, &opts, time(NULL), prefix, &minted);
    if (err) {
        blob_signed_mint_clear(&minted);
        return H_lua_blob_fail(L, err);
    }
    lua_newtable(L);
    lua_pushstring(L, minted.token);
    lua_setfield(L, -2, "token");
    lua_pushstring(L, minted.jti);
    lua_setfield(L, -2, "jti");
    lua_pushstring(L, minted.path);
    lua_setfield(L, -2, "path");
    lua_pushstring(L, "PUT");
    lua_setfield(L, -2, "method");
    lua_pushstring(L, minted.expires_at);
    lua_setfield(L, -2, "expires_at");
    lua_pushinteger(L, (lua_Integer)minted.max_bytes);
    lua_setfield(L, -2, "max_bytes");
    lua_pushboolean(L, minted.single_use);
    lua_setfield(L, -2, "single_use");
    blob_signed_mint_clear(&minted);
    return 1;
}
