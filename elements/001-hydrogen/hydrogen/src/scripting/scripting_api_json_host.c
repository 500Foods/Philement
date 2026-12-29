/*
 * Lua host API for JSON.
 *
 * H.json.encode, H.json.decode, H.json.array, and H.json.null.
 * Decode tags arrays and turns JSON null into one shared userdata.
 * Query-result conversion stays on push_json_value_as_lua and still
 * pushes Lua nil for JSON null. The array tag is read by
 * H_lua_value_to_json, which H.set_result_json, MCP, and NATS share.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>

#include <lua.h>
#include <jansson.h>

#include "scripting_api.h"
#include "scripting_api_internal.h"

bool H_lua_json_is_null(lua_State* L, int idx) {
    bool match = false;

    if (!L || lua_type(L, idx) != LUA_TUSERDATA) {
        return false;
    }
    idx = lua_absindex(L, idx);
    lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_NULL_KEY);
    match = lua_rawequal(L, -1, idx);
    lua_pop(L, 1);
    return match;
}

bool H_lua_json_table_is_array(lua_State* L, int idx) {
    bool match = false;

    if (!L || !lua_istable(L, idx)) {
        return false;
    }
    idx = lua_absindex(L, idx);
    if (!lua_getmetatable(L, idx)) {
        return false;
    }
    lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_ARRAY_MT);
    match = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return match;
}

bool H_lua_json_push_value(lua_State* L, json_t* val, int depth) {
    if (!L || !val || depth > H_LUA_JSON_MAX_DEPTH) {
        return false;
    }
    /* Same stack rule as H_lua_value_to_json. Nested arrays stay on
     * the stack while their children are pushed. */
    if (!lua_checkstack(L, 4)) {
        return false;
    }

    switch (json_typeof(val)) {
    case JSON_NULL:
        lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_NULL_KEY);
        if (lua_type(L, -1) != LUA_TUSERDATA) {
            lua_pop(L, 1);
            return false;
        }
        return true;
    case JSON_TRUE:
        lua_pushboolean(L, 1);
        return true;
    case JSON_FALSE:
        lua_pushboolean(L, 0);
        return true;
    case JSON_INTEGER:
        lua_pushinteger(L, (lua_Integer)json_integer_value(val));
        return true;
    case JSON_REAL:
        lua_pushnumber(L, (lua_Number)json_real_value(val));
        return true;
    case JSON_STRING:
        lua_pushlstring(L, json_string_value(val), json_string_length(val));
        return true;
    case JSON_ARRAY: {
        size_t n = 0;
        size_t i = 0;

        lua_newtable(L);
        lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_ARRAY_MT);
        if (!lua_istable(L, -1)) {
            lua_pop(L, 2);
            return false;
        }
        lua_setmetatable(L, -2);
        n = json_array_size(val);
        for (i = 0; i < n; i++) {
            if (!H_lua_json_push_value(L, json_array_get(val, i), depth + 1)) {
                lua_pop(L, 1);
                return false;
            }
            lua_rawseti(L, -2, (lua_Integer)i + 1);
        }
        return true;
    }
    case JSON_OBJECT: {
        const char* key = NULL;
        json_t* child = NULL;

        lua_newtable(L);
        json_object_foreach(val, key, child) {
            if (!H_lua_json_push_value(L, child, depth + 1)) {
                lua_pop(L, 1);
                return false;
            }
            lua_setfield(L, -2, key);
        }
        return true;
    }
    default:
        return false;
    }
}

int H_lua_json_null_tostring(lua_State* L) {
    if (!L) {
        return 0;
    }
    lua_pushstring(L, "null");
    return 1;
}

int H_lua_json_encode(lua_State* L) {
    json_t* root = NULL;
    char* out = NULL;

    if (!L) {
        return 0;
    }
    if (lua_gettop(L) < 1) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_MISSING);
        return 2;
    }

    root = H_lua_value_to_json(L, 1, 0);
    if (!root) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_ENCODE);
        return 2;
    }
    /* JSON_ENCODE_ANY: jansson refuses a root that is not an object
     * or an array unless this flag is set. Tables do not need it. */
    out = json_dumps(root, JSON_COMPACT | JSON_ENCODE_ANY);
    json_decref(root);
    if (!out) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_ENCODE);
        return 2;
    }
    lua_pushstring(L, out);
    free(out);
    return 1;
}

int H_lua_json_decode(lua_State* L) {
    size_t len = 0;
    const char* text = NULL;
    json_error_t err;
    json_t* root = NULL;
    bool ok = false;

    if (!L) {
        return 0;
    }
    if (lua_type(L, 1) != LUA_TSTRING) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_BAD_JSON);
        return 2;
    }
    text = lua_tolstring(L, 1, &len);
    if (!text) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_BAD_JSON);
        return 2;
    }

    memset(&err, 0, sizeof(err));
    /* JSON_DECODE_ANY: a script decodes null, numbers, strings, and
     * booleans, not only objects and arrays. Trailing junk still fails. */
    root = json_loadb(text, len, JSON_DECODE_ANY, &err);
    if (!root) {
        lua_pushnil(L);
        lua_pushstring(L, err.text[0] != '\0' ? err.text : H_LUA_JSON_ERR_BAD_JSON);
        return 2;
    }
    ok = H_lua_json_push_value(L, root, 0);
    json_decref(root);
    if (!ok) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_DECODE);
        return 2;
    }
    return 1;
}

int H_lua_json_array(lua_State* L) {
    if (!L) {
        return 0;
    }
    if (lua_gettop(L) == 0 || lua_isnil(L, 1)) {
        lua_newtable(L);
    } else if (!lua_istable(L, 1)) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_BAD_TABLE);
        return 2;
    } else {
        lua_pushvalue(L, 1);
    }

    lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_ARRAY_MT);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 2);
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_JSON_ERR_ARRAY);
        return 2;
    }
    lua_setmetatable(L, -2);
    return 1;
}

void H_lua_install_json(lua_State* L) {
    if (!L) {
        return;
    }

    lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_ARRAY_MT);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushstring(L, "H.json.array");
        lua_setfield(L, -2, "__name");
        lua_setfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_ARRAY_MT);
    } else {
        lua_pop(L, 1);
    }

    lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_NULL_KEY);
    if (lua_type(L, -1) != LUA_TUSERDATA) {
        lua_pop(L, 1);
        (void)lua_newuserdata(L, 1);
        lua_newtable(L);
        lua_pushstring(L, "null");
        lua_setfield(L, -2, "__name");
        lua_pushcfunction(L, H_lua_json_null_tostring);
        lua_setfield(L, -2, "__tostring");
        lua_setmetatable(L, -2);
        lua_setfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_NULL_KEY);
    } else {
        lua_pop(L, 1);
    }

    lua_getglobal(L, "H");
    if (!lua_istable(L, -1)) {
        log_this(SR_SCRIPTING, "H_lua_install_json: H table missing",
                 LOG_LEVEL_ERROR, 0);
        lua_pop(L, 1);
        return;
    }

    lua_newtable(L);
    lua_pushcfunction(L, H_lua_json_encode);
    lua_setfield(L, -2, "encode");
    lua_pushcfunction(L, H_lua_json_decode);
    lua_setfield(L, -2, "decode");
    lua_pushcfunction(L, H_lua_json_array);
    lua_setfield(L, -2, "array");
    lua_getfield(L, LUA_REGISTRYINDEX, H_LUA_JSON_NULL_KEY);
    lua_setfield(L, -2, "null");
    lua_setfield(L, -2, "json");
    lua_pop(L, 1);
}
