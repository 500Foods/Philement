/*
 * H.idp.request. The Lua caller supplies a method and an allowlisted
 * path. The Hydrogen JWT hash stays in C.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>

#include <lua.h>
#include <lauxlib.h>

#include "scripting_api.h"
#include "scripting_api_internal.h"
#include "scripting_session.h"

#include <src/api/auth/oidc_rp/oidc_rp_account.h>

int H_lua_idp_push_error(lua_State *L, const char *code, const char *message) {
    lua_pushnil(L);
    lua_newtable(L);
    lua_pushstring(L, code ? code : "upstream_error");
    lua_setfield(L, -2, "code");
    lua_pushstring(L, message ? message : "");
    lua_setfield(L, -2, "message");
    return 2;
}

int H_lua_idp_request(lua_State *L) {
    const char *method;
    const char *path;
    char *query = NULL;
    int timeout = 0;
    char *hash;
    OidcRpProxyResult result;
    const char *code;
    const char *message;

    method = luaL_checkstring(L, 1);
    path = luaL_checkstring(L, 2);
    if (lua_gettop(L) >= 3 && lua_istable(L, 3)) {
        lua_getfield(L, 3, "query");
        if (lua_isstring(L, -1)) query = strdup(lua_tostring(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, 3, "timeout");
        if (lua_isnumber(L, -1)) timeout = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
    }
    if (!oidc_rp_account_any_enabled()) {
        free(query);
        return H_lua_idp_push_error(L, "not_configured", "account proxy is off");
    }
    hash = scripting_session_jwt_hash(L);
    if (!hash) {
        free(query);
        return H_lua_idp_push_error(L, "unbound_session", "no Hydrogen session");
    }
    memset(&result, 0, sizeof(result));
    oidc_rp_account_request(hash, method, path, query, timeout, &result);
    free(hash);
    free(query);
    if (result.status == OIDC_RP_PROXY_OK) {
        lua_newtable(L);
        lua_pushinteger(L, result.http_status);
        lua_setfield(L, -2, "status");
        if (result.json) {
            char *dump = json_dumps(result.json, JSON_COMPACT);
            lua_pushstring(L, dump ? dump : "");
            free(dump);
            lua_setfield(L, -2, "body");
            push_json_value_as_lua(L, result.json);
            lua_setfield(L, -2, "json");
        } else {
            lua_pushstring(L, "");
            lua_setfield(L, -2, "body");
            lua_newtable(L);
            lua_setfield(L, -2, "json");
        }
        lua_pushnil(L);
        oidc_rp_account_result_clear(&result);
        return 2;
    }
    code = "upstream_error";
    message = "upstream error";
    if (result.status == OIDC_RP_PROXY_NOT_CONFIGURED) {
        code = "not_configured";
        message = "account proxy is off";
    } else if (result.status == OIDC_RP_PROXY_UNBOUND ||
               result.status == OIDC_RP_PROXY_UNAUTHORIZED) {
        code = "unbound_session";
        message = "no Hydrogen session";
    } else if (result.status == OIDC_RP_PROXY_FORBIDDEN ||
               result.status == OIDC_RP_PROXY_BAD_REQUEST) {
        code = "path_not_allowed";
        message = "path is not allowed";
    } else if (result.status == OIDC_RP_PROXY_NOT_FOUND) {
        code = "no_idp_token";
        message = "no stored IdP token";
    } else if (result.status == OIDC_RP_PROXY_EXPIRED) {
        code = "idp_session_expired";
        message = "IdP session expired";
    } else if (result.status == OIDC_RP_PROXY_TIMEOUT) {
        code = "upstream_timeout";
        message = "upstream timeout";
    } else if (result.status == OIDC_RP_PROXY_TOO_LARGE) {
        code = "upstream_too_large";
        message = "upstream response too large";
    }
    oidc_rp_account_result_clear(&result);
    return H_lua_idp_push_error(L, code, message);
}

void H_lua_install_idp(lua_State *L) {
    if (!L) return;
    lua_getglobal(L, "H");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    lua_newtable(L);
    lua_pushcfunction(L, H_lua_idp_request);
    lua_setfield(L, -2, "request");
    lua_setfield(L, -2, "idp");
    lua_pop(L, 1);
}
