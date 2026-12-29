/*
 * Unity Test File: H_lua_json_decode
 *
 * JSON text becomes a Lua value. Arrays carry the array tag. JSON null
 * is the H.json.null sentinel, including inside objects and arrays.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdlib.h>
#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
#include <jansson.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_json_decode_null_state(void);
void test_H_lua_json_decode_bad_type(void);
void test_H_lua_json_decode_empty_string(void);
void test_H_lua_json_decode_trailing_junk(void);
void test_H_lua_json_decode_whitespace_array(void);
void test_H_lua_json_decode_empty_array_and_object(void);
void test_H_lua_json_decode_nested_array_is_tagged(void);
void test_H_lua_json_decode_null_sentinel_identity(void);
void test_H_lua_json_decode_object_keeps_null(void);
void test_H_lua_json_decode_round_trip(void);
void test_H_lua_json_decode_depth_cap(void);
void test_H_lua_json_decode_array_without_install(void);
void test_H_lua_json_decode_reinstall_keeps_null(void);
void test_H_lua_json_decode_installed(void);

static lua_State* L = NULL;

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

void test_H_lua_json_decode_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_json_decode(NULL));
}

void test_H_lua_json_decode_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_BAD_JSON, lua_tostring(L, -1));
}

void test_H_lua_json_decode_empty_string(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushstring(L, "");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_TRUE(lua_isstring(L, -1));
    TEST_ASSERT_GREATER_THAN_INT(0, (int)strlen(lua_tostring(L, -1)));
}

void test_H_lua_json_decode_trailing_junk(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushstring(L, "1 2");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_TRUE(lua_isstring(L, -1));
    TEST_ASSERT_GREATER_THAN_INT(0, (int)strlen(lua_tostring(L, -1)));
}

void test_H_lua_json_decode_whitespace_array(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushstring(L, " [ 1 , 2 ] ");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    lua_remove(L, 1);
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, 1));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[1,2]", lua_tostring(L, -1));
}

void test_H_lua_json_decode_empty_array_and_object(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushstring(L, "[]");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    lua_remove(L, 1);
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, 1));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[]", lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushstring(L, "{}");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    lua_remove(L, 1);
    TEST_ASSERT_TRUE(lua_istable(L, 1));
    TEST_ASSERT_FALSE(H_lua_json_table_is_array(L, 1));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("{}", lua_tostring(L, -1));
}

void test_H_lua_json_decode_nested_array_is_tagged(void) {
    lua_settop(L, 0);
    lua_pushstring(L, "[[]]");
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_decode(L));
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, -1));
    lua_rawgeti(L, -1, 1);
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, -1));
}

void test_H_lua_json_decode_null_sentinel_identity(void) {
    int ref = 0;

    lua_settop(L, 0);
    lua_pushstring(L, "null");
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_decode(L));
    lua_remove(L, 1);
    TEST_ASSERT_TRUE(H_lua_json_is_null(L, 1));
    ref = luaL_ref(L, LUA_REGISTRYINDEX);

    lua_settop(L, 0);
    lua_pushstring(L, "[null]");
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_decode(L));
    lua_remove(L, 1);
    lua_rawgeti(L, 1, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    TEST_ASSERT_TRUE(lua_rawequal(L, -1, -2));

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "json");
    lua_getfield(L, -1, "null");
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    TEST_ASSERT_TRUE(lua_rawequal(L, -1, -2));
    lua_pop(L, 1);
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_null_tostring(L));
    TEST_ASSERT_EQUAL_STRING("null", lua_tostring(L, -1));
    luaL_unref(L, LUA_REGISTRYINDEX, ref);
}

void test_H_lua_json_decode_object_keeps_null(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushstring(L, "{\"a\":null}");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    lua_remove(L, 1);
    lua_getfield(L, 1, "a");
    TEST_ASSERT_TRUE(H_lua_json_is_null(L, -1));
    lua_pop(L, 1);
    lua_getfield(L, 1, "b");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));
    lua_pop(L, 1);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("{\"a\":null}", lua_tostring(L, -1));
}

void test_H_lua_json_decode_round_trip(void) {
    static const char* samples[] = {
        "null",
        "true",
        "false",
        "0",
        "-2",
        "1.5",
        "\"hello\"",
        "[]",
        "{}",
        "[1,null,\"c\"]",
        "{\"a\":null}",
        "[[]]",
        NULL
    };
    int i = 0;

    for (i = 0; samples[i] != NULL; i++) {
        int n = 0;

        lua_settop(L, 0);
        lua_pushstring(L, samples[i]);
        n = H_lua_json_decode(L);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, n, samples[i]);
        lua_remove(L, 1);
        n = H_lua_json_encode(L);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, n, samples[i]);
        TEST_ASSERT_EQUAL_STRING(samples[i], lua_tostring(L, -1));
    }
}

void test_H_lua_json_decode_depth_cap(void) {
    json_t* node = NULL;
    char* text = NULL;
    int i = 0;
    int n = 0;

    node = json_array();
    TEST_ASSERT_NOT_NULL(node);
    for (i = 0; i < H_LUA_JSON_MAX_DEPTH + 2; i++) {
        json_t* outer = json_array();

        TEST_ASSERT_NOT_NULL(outer);
        TEST_ASSERT_EQUAL_INT(0, json_array_append_new(outer, node));
        node = outer;
    }
    text = json_dumps(node, JSON_COMPACT);
    json_decref(node);
    TEST_ASSERT_NOT_NULL(text);

    lua_settop(L, 0);
    lua_pushstring(L, text);
    free(text);
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_DECODE, lua_tostring(L, -1));
}

void test_H_lua_json_decode_array_without_install(void) {
    int n = 0;

    lua_close(L);
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    lua_pushstring(L, "[]");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_DECODE, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushstring(L, "1");
    n = H_lua_json_decode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_INT(1, (int)lua_tointeger(L, -1));
}

void test_H_lua_json_decode_reinstall_keeps_null(void) {
    int ref = 0;

    lua_settop(L, 0);
    lua_pushstring(L, "null");
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_decode(L));
    ref = luaL_ref(L, LUA_REGISTRYINDEX);
    H_lua_install_json(L);
    lua_settop(L, 0);
    lua_pushstring(L, "null");
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_decode(L));
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    TEST_ASSERT_TRUE(lua_rawequal(L, -1, -2));
    luaL_unref(L, LUA_REGISTRYINDEX, ref);
}

void test_H_lua_json_decode_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "json");
    lua_getfield(L, -1, "decode");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_json_decode);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_json_decode_null_state);
    RUN_TEST(test_H_lua_json_decode_bad_type);
    RUN_TEST(test_H_lua_json_decode_empty_string);
    RUN_TEST(test_H_lua_json_decode_trailing_junk);
    RUN_TEST(test_H_lua_json_decode_whitespace_array);
    RUN_TEST(test_H_lua_json_decode_empty_array_and_object);
    RUN_TEST(test_H_lua_json_decode_nested_array_is_tagged);
    RUN_TEST(test_H_lua_json_decode_null_sentinel_identity);
    RUN_TEST(test_H_lua_json_decode_object_keeps_null);
    RUN_TEST(test_H_lua_json_decode_round_trip);
    RUN_TEST(test_H_lua_json_decode_depth_cap);
    RUN_TEST(test_H_lua_json_decode_array_without_install);
    RUN_TEST(test_H_lua_json_decode_reinstall_keeps_null);
    RUN_TEST(test_H_lua_json_decode_installed);
    return UNITY_END();
}
