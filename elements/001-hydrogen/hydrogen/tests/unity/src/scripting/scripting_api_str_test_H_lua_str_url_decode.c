/*
 * Unity Test File: H_lua_str_url_decode
 *
 * Percent-decoding. '+' stays '+'. A truncated or non-hex % is
 * nil, "bad url".
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_str_url_decode_null_state(void);
void test_H_lua_str_url_decode_bad_type(void);
void test_H_lua_str_url_decode_percent(void);
void test_H_lua_str_url_decode_bad_url(void);
void test_H_lua_str_url_decode_installed(void);

static lua_State* L = NULL;

static void assert_bytes(const char* in, size_t in_len,
                          const char* expect, size_t expect_len) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
    n = H_lua_str_url_decode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64((uint64_t)expect_len, (uint64_t)got_len);
    if (expect_len > 0u) {
        TEST_ASSERT_EQUAL_MEMORY(expect, got, expect_len);
    }
}

static void assert_bad(const char* in) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, strlen(in));
    n = H_lua_str_url_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_URL, lua_tostring(L, -1));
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

void test_H_lua_str_url_decode_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_str_url_decode(NULL));
}

void test_H_lua_str_url_decode_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_str_url_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_str_url_decode_percent(void) {
    assert_bytes("", 0u, "", 0u);
    assert_bytes("%20", 3u, " ", 1u);
    assert_bytes("+", 1u, "+", 1u);
    assert_bytes("%2B", 3u, "+", 1u);
    assert_bytes("%2b", 3u, "+", 1u);
    assert_bytes("%C3%A9", 6u, "\xC3\xA9", 2u);
    assert_bytes("%c3%a9", 6u, "\xC3\xA9", 2u);
    assert_bytes("a%20b+c%2b", 10u, "a b+c+", 6u);
    assert_bytes("%00", 3u, "\x00", 1u);
    assert_bytes("%FF", 3u, "\xFF", 1u);
    assert_bytes("Az09-._~", 8u, "Az09-._~", 8u);
}

void test_H_lua_str_url_decode_bad_url(void) {
    assert_bad("%");
    assert_bad("%2");
    assert_bad("%GG");
    assert_bad("%%32");
    assert_bad("a%");
    assert_bad("%2G");
}

void test_H_lua_str_url_decode_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "str");
    lua_getfield(L, -1, "url_decode");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_str_url_decode);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_str_url_decode_null_state);
    RUN_TEST(test_H_lua_str_url_decode_bad_type);
    RUN_TEST(test_H_lua_str_url_decode_percent);
    RUN_TEST(test_H_lua_str_url_decode_bad_url);
    RUN_TEST(test_H_lua_str_url_decode_installed);
    return UNITY_END();
}
