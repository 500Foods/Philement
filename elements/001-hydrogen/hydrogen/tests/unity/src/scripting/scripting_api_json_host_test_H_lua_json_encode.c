/*
 * Unity Test File: H_lua_json_encode
 *
 * Compact JSON from H.json.encode, including the array tag and the
 * null sentinel. H_lua_table_to_json_string is the path H.set_result_json,
 * MCP, and NATS use, so a tagged empty array is checked there too.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdlib.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_json_encode_null_state(void);
void test_H_lua_json_encode_missing_value(void);
void test_H_lua_json_encode_nil_is_null(void);
void test_H_lua_json_encode_sentinel_null(void);
void test_H_lua_json_encode_scalars(void);
void test_H_lua_json_encode_empty_object(void);
void test_H_lua_json_encode_dense_array(void);
void test_H_lua_json_encode_empty_tagged_array(void);
void test_H_lua_json_encode_holes_are_null(void);
void test_H_lua_json_encode_stray_key_fails(void);
void test_H_lua_json_encode_non_positive_key_fails(void);
void test_H_lua_json_encode_index_cap_fails(void);
void test_H_lua_json_encode_unsupported_type(void);
void test_H_lua_json_encode_invalid_utf8(void);
void test_H_lua_json_encode_foreign_metatable_stays_object(void);
void test_H_lua_json_encode_depth_cap(void);
void test_H_lua_json_encode_shared_serializer(void);
void test_H_lua_json_encode_installed(void);

static lua_State* L = NULL;

static void wrap_table(int times) {
    int i = 0;

    lua_newtable(L);
    for (i = 0; i < times; i++) {
        lua_newtable(L);
        lua_insert(L, -2);
        lua_rawseti(L, -2, 1);
    }
}

void setUp(void) {
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    lua_newtable(L);
    lua_setglobal(L, "H");
    H_lua_install_json(L);
    lua_settop(L, 0);
}

void tearDown(void) {
    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void test_H_lua_json_encode_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_json_encode(NULL));
}

void test_H_lua_json_encode_missing_value(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_MISSING, lua_tostring(L, -1));
}

void test_H_lua_json_encode_nil_is_null(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushnil(L);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("null", lua_tostring(L, -1));
}

void test_H_lua_json_encode_sentinel_null(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "json");
    lua_getfield(L, -1, "null");
    lua_replace(L, 1);
    lua_settop(L, 1);
    TEST_ASSERT_TRUE(H_lua_json_is_null(L, 1));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("null", lua_tostring(L, -1));
}

void test_H_lua_json_encode_scalars(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushboolean(L, 1);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("true", lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushboolean(L, 0);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("false", lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushinteger(L, -2);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("-2", lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushnumber(L, 1.5);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("1.5", lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushstring(L, "\xC3\x89mile");
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("\"\xC3\x89mile\"", lua_tostring(L, -1));
}

void test_H_lua_json_encode_empty_object(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("{}", lua_tostring(L, -1));
}

void test_H_lua_json_encode_dense_array(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushboolean(L, 1);
    lua_rawseti(L, -2, 1);
    lua_pushboolean(L, 0);
    lua_rawseti(L, -2, 2);
    lua_pushinteger(L, 0);
    lua_rawseti(L, -2, 3);
    lua_pushinteger(L, -2);
    lua_rawseti(L, -2, 4);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[true,false,0,-2]", lua_tostring(L, -1));
}

void test_H_lua_json_encode_empty_tagged_array(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_json_array(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[]", lua_tostring(L, -1));
}

void test_H_lua_json_encode_holes_are_null(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushinteger(L, 1);
    lua_rawseti(L, -2, 1);
    lua_pushstring(L, "c");
    lua_rawseti(L, -2, 3);
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[1,null,\"c\"]", lua_tostring(L, -1));
}

void test_H_lua_json_encode_stray_key_fails(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushinteger(L, 1);
    lua_rawseti(L, -2, 1);
    lua_pushinteger(L, 2);
    lua_setfield(L, -2, "x");
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushinteger(L, 1);
    lua_setfield(L, -2, "1");
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));
}

void test_H_lua_json_encode_non_positive_key_fails(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushboolean(L, 1);
    lua_rawseti(L, -2, 0);
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushboolean(L, 1);
    lua_rawseti(L, -2, -1);
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));
}

void test_H_lua_json_encode_index_cap_fails(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushboolean(L, 1);
    lua_rawseti(L, -2, (lua_Integer)H_LUA_JSON_MAX_ARRAY + 1);
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));
}

void test_H_lua_json_encode_unsupported_type(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushcfunction(L, H_lua_json_encode);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));
}

void test_H_lua_json_encode_invalid_utf8(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, "\xff", 1);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));
}

void test_H_lua_json_encode_foreign_metatable_stays_object(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    lua_newtable(L);
    lua_setmetatable(L, -2);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("{}", lua_tostring(L, -1));
}

void test_H_lua_json_encode_depth_cap(void) {
    int n = 0;

    lua_settop(L, 0);
    wrap_table(3);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[[[{}]]]", lua_tostring(L, -1));

    lua_settop(L, 0);
    wrap_table(H_LUA_JSON_MAX_DEPTH + 2);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ENCODE, lua_tostring(L, -1));
}

void test_H_lua_json_encode_shared_serializer(void) {
    char* text = NULL;

    lua_settop(L, 0);
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    text = H_lua_table_to_json_string(L, 1);
    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_EQUAL_STRING("[]", text);
    free(text);

    lua_settop(L, 0);
    lua_newtable(L);
    text = H_lua_table_to_json_string(L, 1);
    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_EQUAL_STRING("{}", text);
    free(text);

    lua_settop(L, 0);
    lua_newtable(L);
    lua_getglobal(L, "H");
    lua_getfield(L, -1, "json");
    lua_getfield(L, -1, "null");
    lua_setfield(L, 1, "a");
    lua_settop(L, 1);
    text = H_lua_table_to_json_string(L, 1);
    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_EQUAL_STRING("{\"a\":null}", text);
    free(text);
}

void test_H_lua_json_encode_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "json");
    lua_getfield(L, -1, "encode");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_json_encode);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_json_encode_null_state);
    RUN_TEST(test_H_lua_json_encode_missing_value);
    RUN_TEST(test_H_lua_json_encode_nil_is_null);
    RUN_TEST(test_H_lua_json_encode_sentinel_null);
    RUN_TEST(test_H_lua_json_encode_scalars);
    RUN_TEST(test_H_lua_json_encode_empty_object);
    RUN_TEST(test_H_lua_json_encode_dense_array);
    RUN_TEST(test_H_lua_json_encode_empty_tagged_array);
    RUN_TEST(test_H_lua_json_encode_holes_are_null);
    RUN_TEST(test_H_lua_json_encode_stray_key_fails);
    RUN_TEST(test_H_lua_json_encode_non_positive_key_fails);
    RUN_TEST(test_H_lua_json_encode_index_cap_fails);
    RUN_TEST(test_H_lua_json_encode_unsupported_type);
    RUN_TEST(test_H_lua_json_encode_invalid_utf8);
    RUN_TEST(test_H_lua_json_encode_foreign_metatable_stays_object);
    RUN_TEST(test_H_lua_json_encode_depth_cap);
    RUN_TEST(test_H_lua_json_encode_shared_serializer);
    RUN_TEST(test_H_lua_json_encode_installed);
    return UNITY_END();
}
