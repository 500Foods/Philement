/*
 * Unity Test File: H_lua_str_fold_accents
 *
 * Simple lowercase, canonical decomposition, combining marks dropped.
 * Hangul syllables stay intact. Compatibility folds are not applied.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_str_fold_accents_null_state(void);
void test_H_lua_str_fold_accents_bad_type(void);
void test_H_lua_str_fold_accents_names(void);
void test_H_lua_str_fold_accents_marks(void);
void test_H_lua_str_fold_accents_leaves_letters(void);
void test_H_lua_str_fold_accents_bad_utf8(void);
void test_H_lua_str_fold_accents_installed(void);

static lua_State* L = NULL;

static void assert_bytes(const char* in, const char* expect) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, strlen(in));
    n = H_lua_str_fold_accents(L);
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

void test_H_lua_str_fold_accents_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_str_fold_accents(NULL));
}

void test_H_lua_str_fold_accents_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_str_fold_accents(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_str_fold_accents_names(void) {
    assert_bytes("", "");
    assert_bytes("\xC3\x89mile Gamache", "emile gamache");
    assert_bytes("Fran\xC3\xA7ois", "francois");
    assert_bytes("M\xC3\xBCller", "muller");
    assert_bytes("\xC3\x89mile Fran\xC3\xA7ois M\xC3\xBCller",
                 "emile francois muller");
    assert_bytes("\xC3\x89mile, Fran\xC3\xA7ois!", "emile, francois!");
}

void test_H_lua_str_fold_accents_marks(void) {
    assert_bytes("e\xCC\x81", "e");
    assert_bytes("\xCC\x81", "");
    assert_bytes("\xE1\xBA\xBF", "e");
    assert_bytes("\xE1\xBE\x82", "\xCE\xB1");
    assert_bytes("\xE0\xA7\x8B", "\xE0\xA7\x87\xE0\xA6\xBE");
}

void test_H_lua_str_fold_accents_leaves_letters(void) {
    assert_bytes("\xC3\x9F", "\xC3\x9F");
    assert_bytes("\xC3\x86", "\xC3\xA6");
    assert_bytes("\xC5\x92", "\xC5\x93");
    assert_bytes("\xC3\x98", "\xC3\xB8");
    assert_bytes("\xC5\x81", "\xC5\x82");
    assert_bytes("\xC4\x90", "\xC4\x91");
    assert_bytes("\xC3\x9E", "\xC3\xBE");
    assert_bytes("\xED\x95\x9C", "\xED\x95\x9C");
    assert_bytes("\xEF\xAC\x81", "\xEF\xAC\x81");
    assert_bytes("\xE2\x84\xA6", "\xCF\x89");
    assert_bytes("\xE2\x84\xAA", "k");
    assert_bytes("\xC4\xB0", "i");
}

void test_H_lua_str_fold_accents_bad_utf8(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, "\x80", 1u);
    n = H_lua_str_fold_accents(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_UTF8, lua_tostring(L, -1));
}

void test_H_lua_str_fold_accents_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "str");
    lua_getfield(L, -1, "fold_accents");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_str_fold_accents);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_str_fold_accents_null_state);
    RUN_TEST(test_H_lua_str_fold_accents_bad_type);
    RUN_TEST(test_H_lua_str_fold_accents_names);
    RUN_TEST(test_H_lua_str_fold_accents_marks);
    RUN_TEST(test_H_lua_str_fold_accents_leaves_letters);
    RUN_TEST(test_H_lua_str_fold_accents_bad_utf8);
    RUN_TEST(test_H_lua_str_fold_accents_installed);
    return UNITY_END();
}
