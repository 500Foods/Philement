/*
 * Unity Test File: H_lua_str_lower_utf8
 *
 * Unicode 17 simple lowercase. One code point in, one code point out.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_str_lower_utf8_null_state(void);
void test_H_lua_str_lower_utf8_bad_type(void);
void test_H_lua_str_lower_utf8_ascii_and_latin(void);
void test_H_lua_str_lower_utf8_identity_and_expansion(void);
void test_H_lua_str_lower_utf8_bad_utf8(void);
void test_H_lua_str_lower_utf8_installed(void);

static lua_State* L = NULL;

static void assert_bytes(const char* in, const char* expect) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, strlen(in));
    n = H_lua_str_lower_utf8(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64((uint64_t)strlen(expect), (uint64_t)got_len);
    if (strlen(expect) > 0u) {
        TEST_ASSERT_EQUAL_MEMORY(expect, got, strlen(expect));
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

void test_H_lua_str_lower_utf8_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_str_lower_utf8(NULL));
}

void test_H_lua_str_lower_utf8_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_str_lower_utf8(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_STRING, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushinteger(L, 65);
    n = H_lua_str_lower_utf8(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_str_lower_utf8_ascii_and_latin(void) {
    assert_bytes("", "");
    assert_bytes("ABC xyz 09", "abc xyz 09");
    assert_bytes("\xC3\x89mile", "\xC3\xA9mile");
    assert_bytes("FRAN\xC3\x87OIS", "fran\xC3\xA7ois");
    assert_bytes("M\xC3\x9CLLER", "m\xC3\xBCller");
    assert_bytes("I", "i");
    assert_bytes("\xC4\xB0", "i");
    assert_bytes("\xCE\xA3", "\xCF\x83");
    assert_bytes("\xCF\x82", "\xCF\x82");
}

void test_H_lua_str_lower_utf8_identity_and_expansion(void) {
    assert_bytes("\xC3\x9F", "\xC3\x9F");
    assert_bytes("\xC8\xBA", "\xE2\xB1\xA5");
    assert_bytes("\xE2\x84\xAA", "k");
    assert_bytes("\xE2\x84\xA6", "\xCF\x89");
    assert_bytes("\xF0\x9D\x90\x80", "\xF0\x9D\x90\x80");
}

void test_H_lua_str_lower_utf8_bad_utf8(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, "\xC3", 1u);
    n = H_lua_str_lower_utf8(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_UTF8, lua_tostring(L, -1));
}

void test_H_lua_str_lower_utf8_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "str");
    lua_getfield(L, -1, "lower_utf8");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_str_lower_utf8);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_str_lower_utf8_null_state);
    RUN_TEST(test_H_lua_str_lower_utf8_bad_type);
    RUN_TEST(test_H_lua_str_lower_utf8_ascii_and_latin);
    RUN_TEST(test_H_lua_str_lower_utf8_identity_and_expansion);
    RUN_TEST(test_H_lua_str_lower_utf8_bad_utf8);
    RUN_TEST(test_H_lua_str_lower_utf8_installed);
    return UNITY_END();
}
