/*
 * Lua H.mcp.elicit_url, H.mcp.upload_target, and H.mcp.files_client.
 *
 * Both features stay off unless MCP config turns them on. The database
 * and the cell for an upload target come from the trusted session.
 */

#include <src/hydrogen.h>

#include <string.h>
#include <time.h>

#include <src/mcp/mcp_rpc.h>
#include <src/mcp/mcp_session.h>
#include <src/scripting/scripting_api_blob.h>

#include "scripting_api_internal.h"

bool H_lua_mcp_copy_session_id(lua_State *L, char *dst, size_t dst_len) {
    if (!L || !dst || dst_len == 0) {
        return false;
    }
    dst[0] = '\0';
    lua_getglobal(L, "params");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    lua_getfield(L, -1, "_hydrogen");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 2);
        return false;
    }
    lua_getfield(L, -1, "session_id");
    if (lua_type(L, -1) != LUA_TSTRING) {
        lua_pop(L, 3);
        return false;
    }
    {
        size_t n = 0;
        const char *text = lua_tolstring(L, -1, &n);

        if (!text || n == 0 || n >= dst_len) {
            lua_pop(L, 3);
            return false;
        }
        memcpy(dst, text, n + 1);
    }
    lua_pop(L, 3);
    return true;
}

int H_lua_mcp_elicit_url(lua_State *L) {
    char message[1025];
    char url[2049];
    char elicitation_id[65];
    char session_id[128];
    char version[16];
    bool has_message = false;
    bool has_url = false;
    bool has_id = false;
    bool allowed = false;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 1 || !lua_istable(L, 1) ||
        !H_lua_blob_opt_text(L, 1, "message", message, sizeof(message), &has_message) ||
        !H_lua_blob_opt_text(L, 1, "url", url, sizeof(url), &has_url) ||
        !H_lua_blob_opt_text(L, 1, "elicitation_id", elicitation_id, sizeof(elicitation_id),
                             &has_id) ||
        !has_message || !has_url || !has_id ||
        !mcp_rpc_elicit_message_ok(message) ||
        !mcp_rpc_elicit_url_ok(url) ||
        !mcp_rpc_elicit_id_ok(elicitation_id)) {
        return H_lua_blob_fail(L, "error");
    }
    version[0] = '\0';
    if (!app_config || !app_config->mcp.ElicitationUrlEnabled ||
        !H_lua_mcp_copy_session_id(L, session_id, sizeof(session_id)) ||
        !mcp_session_read_client(session_id, version, sizeof(version), &allowed) ||
        !allowed || strcmp(version, MCP_ELICIT_URL_VERSION) != 0) {
        return H_lua_blob_fail(L, "elicitation_unavailable");
    }
    lua_newtable(L);
    lua_newtable(L);
    lua_newtable(L);
    lua_pushstring(L, "text");
    lua_setfield(L, -2, "type");
    lua_pushstring(L, message);
    lua_setfield(L, -2, "text");
    lua_rawseti(L, -2, 1);
    lua_setfield(L, -2, "content");
    lua_newtable(L);
    lua_pushstring(L, "url");
    lua_setfield(L, -2, "mode");
    lua_pushstring(L, elicitation_id);
    lua_setfield(L, -2, "elicitationId");
    lua_pushstring(L, url);
    lua_setfield(L, -2, "url");
    lua_pushstring(L, message);
    lua_setfield(L, -2, "message");
    lua_setfield(L, -2, "_mcp_url_elicitation");
    return 1;
}

int H_lua_mcp_upload_target(lua_State *L) {
    char store_name[BLOBS_NAME_MAX + 1];
    char database[H_LUA_BLOB_DATABASE_MAX];
    char file_id[129];
    char sha[BLOB_ID_HEX_LEN + 1];
    char content_type[BLOBS_SIGNED_MIME_LEN];
    const char *reason = "error";
    const char *err;
    const BlobStoreConfig *store = NULL;
    int32_t cell = 0;
    bool has_file = false;
    bool has_sha = false;
    bool has_type = false;
    McpUploadTargetIn in;
    McpUploadTargetOut out;

    if (!L) {
        return 0;
    }
    if (!app_config || !app_config->mcp.FilesEnabled) {
        return H_lua_blob_fail(L, "files_disabled");
    }
    if (lua_gettop(L) < 1 || lua_type(L, 1) != LUA_TSTRING) {
        return H_lua_blob_fail(L, "error");
    }
    if (!H_lua_blob_copy_stack_string(L, 1, store_name, sizeof(store_name))) {
        return H_lua_blob_fail(L, "store denied");
    }
    if (!H_lua_blob_resolve(L, store_name, NULL, &store, database, sizeof(database),
                            &reason) || !store) {
        return H_lua_blob_fail(L, reason);
    }
    if (!H_lua_blob_select_cell(L, store_name, database, sizeof(database), &cell, &reason)) {
        return H_lua_blob_fail(L, reason);
    }
    if (lua_gettop(L) < 2 || !lua_istable(L, 2)) {
        return H_lua_blob_fail(L, "error");
    }
    memset(&in, 0, sizeof(in));
    in.single_use = -1;
    file_id[0] = '\0';
    sha[0] = '\0';
    content_type[0] = '\0';
    if (!H_lua_blob_opt_text(L, 2, "file_id", file_id, sizeof(file_id), &has_file) ||
        !H_lua_blob_opt_int(L, 2, "ttl_seconds", &in.ttl_seconds) ||
        !H_lua_blob_opt_int(L, 2, "max_bytes", &in.max_bytes) ||
        !H_lua_blob_opt_int(L, 2, "single_use", &in.single_use) ||
        !H_lua_blob_opt_text(L, 2, "sha256", sha, sizeof(sha), &has_sha) ||
        !H_lua_blob_opt_text(L, 2, "content_type", content_type, sizeof(content_type),
                             &has_type) ||
        !has_file) {
        return H_lua_blob_fail(L, "error");
    }
    in.file_id = file_id;
    in.store = store;
    in.database = database;
    in.cell = (int)cell;
    if (has_sha) {
        in.sha256 = sha;
    }
    if (has_type) {
        in.content_type = content_type;
    }
    err = mcp_rpc_map_upload_target(&app_config->mcp, &in, time(NULL), &out);
    if (err) {
        return H_lua_blob_fail(L, err);
    }
    lua_newtable(L);
    lua_pushstring(L, out.file_id);
    lua_setfield(L, -2, "fileId");
    lua_pushstring(L, out.url);
    lua_setfield(L, -2, "url");
    lua_pushstring(L, out.path);
    lua_setfield(L, -2, "path");
    lua_pushstring(L, out.method);
    lua_setfield(L, -2, "method");
    lua_newtable(L);
    if (out.content_type[0] != '\0') {
        lua_pushstring(L, out.content_type);
        lua_setfield(L, -2, "Content-Type");
    }
    lua_setfield(L, -2, "headers");
    lua_pushstring(L, out.credentials);
    lua_setfield(L, -2, "credentials");
    lua_pushstring(L, out.expires_at);
    lua_setfield(L, -2, "expiresAt");
    lua_pushinteger(L, (lua_Integer)out.max_bytes);
    lua_setfield(L, -2, "maxBytes");
    return 1;
}

int H_lua_mcp_files_client(lua_State *L) {
    bool declared = false;

    if (!L) {
        return 0;
    }
    if (app_config && app_config->mcp.FilesEnabled) {
        lua_getglobal(L, "params");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "_hydrogen");
            if (lua_istable(L, -1)) {
                lua_getfield(L, -1, "files_client_upload");
                if (lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1)) {
                    declared = true;
                }
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pushboolean(L, declared);
    return 1;
}
