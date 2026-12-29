/*
 * Unity Test File: H_lua_json_array
 *
 * H.json.array tags a table in place, or allocates one when the
 * argument is absent or nil. The tag is the registry metatable.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_json_array_null_state(void);
void test_H_lua_json_array_no_arg(void);
void test_H_lua_json_array_nil_arg(void);
void test_H_lua_json_array_same_table(void);
void test_H_lua_json_array_bad_type(void);
void test_H_lua_json_array_replaces_metatable(void);
void test_H_lua_json_array_without_install(void);
void test_H_lua_install_json_missing_h(void);
void test_H_lua_json_array_installed(void);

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

void test_H_lua_json_array_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_json_array(NULL));
    H_lua_install_json(NULL);
}

void test_H_lua_json_array_no_arg(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_json_array(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, 1));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[]", lua_tostring(L, -1));
}

void test_H_lua_json_array_nil_arg(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushnil(L);
    n = H_lua_json_array(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_TRUE(lua_isnil(L, 1));
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, 2));
    lua_remove(L, 1);
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[]", lua_tostring(L, -1));
}

void test_H_lua_json_array_same_table(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_newtable(L);
    lua_pushinteger(L, 7);
    lua_rawseti(L, -2, 1);
    n = H_lua_json_array(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_TRUE(lua_rawequal(L, 1, 2));
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, 1));
    n = H_lua_json_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("[7]", lua_tostring(L, -1));
}

void test_H_lua_json_array_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    n = H_lua_json_array(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_BAD_TABLE, lua_tostring(L, -1));
}

void test_H_lua_json_array_replaces_metatable(void) {
    lua_settop(L, 0);
    lua_newtable(L);
    lua_newtable(L);
    lua_setmetatable(L, -2);
    TEST_ASSERT_FALSE(H_lua_json_table_is_array(L, 1));
    TEST_ASSERT_EQUAL_INT(1, H_lua_json_array(L));
    TEST_ASSERT_TRUE(H_lua_json_table_is_array(L, 1));
}

void test_H_lua_json_array_without_install(void) {
    int n = 0;

    lua_close(L);
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    lua_settop(L, 0);
    n = H_lua_json_array(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_JSON_ERR_ARRAY, lua_tostring(L, -1));
}

void test_H_lua_install_json_missing_h(void) {
    lua_pushnil(L);
    lua_setglobal(L, "H");
    H_lua_install_json(L);
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));
}

void test_H_lua_json_array_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "json");
    lua_getfield(L, -1, "array");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_json_array);
    lua_pop(L, 1);
    lua_getfield(L, -1, "null");
    TEST_ASSERT_TRUE(H_lua_json_is_null(L, -1));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_json_array_null_state);
    RUN_TEST(test_H_lua_json_array_no_arg);
    RUN_TEST(test_H_lua_json_array_nil_arg);
    RUN_TEST(test_H_lua_json_array_same_table);
    RUN_TEST(test_H_lua_json_array_bad_type);
    RUN_TEST(test_H_lua_json_array_replaces_metatable);
    RUN_TEST(test_H_lua_json_array_without_install);
    RUN_TEST(test_H_lua_install_json_missing_h);
    RUN_TEST(test_H_lua_json_array_installed);
    return UNITY_END();
}
