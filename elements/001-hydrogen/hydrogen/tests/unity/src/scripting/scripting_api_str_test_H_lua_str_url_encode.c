/*
 * Unity Test File: H_lua_str_url_encode
 *
 * RFC 3986 percent-encoding. Space is %20. Unreserved bytes stay.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_str_url_encode_null_state(void);
void test_H_lua_str_url_encode_bad_type(void);
void test_H_lua_str_url_encode_unreserved_and_space(void);
void test_H_lua_str_url_encode_bytes(void);
void test_H_lua_str_url_encode_installed(void);

static lua_State* L = NULL;

static void assert_bytes(const char* in, size_t in_len,
                          const char* expect, size_t expect_len) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
    n = H_lua_str_url_encode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64((uint64_t)expect_len, (uint64_t)got_len);
    if (expect_len > 0u) {
        TEST_ASSERT_EQUAL_MEMORY(expect, got, expect_len);
    }
}

void setUp(void) {
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    lua_newtable(L);
    lua_setglobal(L, "H");
    H_lua_install_str(L);
    lua_settop(L, 0);
}

void tearDown(void) {
    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void test_H_lua_str_url_encode_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_str_url_encode(NULL));
}

void test_H_lua_str_url_encode_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushboolean(L, 0);
    n = H_lua_str_url_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_str_url_encode_unreserved_and_space(void) {
    assert_bytes("", 0u, "", 0u);
    assert_bytes("Az09-._~", 8u, "Az09-._~", 8u);
    assert_bytes(" ", 1u, "%20", 3u);
    assert_bytes("+", 1u, "%2B", 3u);
    assert_bytes("a b+c", 5u, "a%20b%2Bc", 9u);
}

void test_H_lua_str_url_encode_bytes(void) {
    assert_bytes("\xC3\xA9", 2u, "%C3%A9", 6u);
    assert_bytes("\x00", 1u, "%00", 3u);
    assert_bytes("\x80", 1u, "%80", 3u);
    assert_bytes("\xFF", 1u, "%FF", 3u);
}

void test_H_lua_str_url_encode_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "str");
    lua_getfield(L, -1, "url_encode");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_str_url_encode);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_str_url_encode_null_state);
    RUN_TEST(test_H_lua_str_url_encode_bad_type);
    RUN_TEST(test_H_lua_str_url_encode_unreserved_and_space);
    RUN_TEST(test_H_lua_str_url_encode_bytes);
    RUN_TEST(test_H_lua_str_url_encode_installed);
    return UNITY_END();
}
