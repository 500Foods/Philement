/*
 * Unity Test File: H_lua_str_html_escape
 *
 * Escapes & < > " and '. Apostrophe is &#39;. Any byte string is accepted.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_str_html_escape_null_state(void);
void test_H_lua_str_html_escape_bad_type(void);
void test_H_lua_str_html_escape_entities(void);
void test_H_lua_str_html_escape_bytes(void);
void test_H_lua_str_html_escape_installed(void);

static lua_State* L = NULL;

static void assert_bytes(const char* in, size_t in_len,
                          const char* expect, size_t expect_len) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
    n = H_lua_str_html_escape(L);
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

void test_H_lua_str_html_escape_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_str_html_escape(NULL));
}

void test_H_lua_str_html_escape_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_str_html_escape(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_STR_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_str_html_escape_entities(void) {
    const char* sentence = "Tom & Jerry's <b>\"show\"</b>";
    const char* escaped =
        "Tom &amp; Jerry&#39;s &lt;b&gt;&quot;show&quot;&lt;/b&gt;";

    assert_bytes("", 0u, "", 0u);
    assert_bytes("&<>\"'", 5u, "&amp;&lt;&gt;&quot;&#39;", 24u);
    assert_bytes("&amp;", 5u, "&amp;amp;", 9u);
    assert_bytes(sentence, strlen(sentence), escaped, strlen(escaped));
}

void test_H_lua_str_html_escape_bytes(void) {
    assert_bytes("\xC3\xA9", 2u, "\xC3\xA9", 2u);
    assert_bytes("\xFF", 1u, "\xFF", 1u);
    assert_bytes("a\x00" "b", 3u, "a\x00" "b", 3u);
}

void test_H_lua_str_html_escape_installed(void) {
    lua_CFunction got = NULL;

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "str");
    lua_getfield(L, -1, "html_escape");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_str_html_escape);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_str_html_escape_null_state);
    RUN_TEST(test_H_lua_str_html_escape_bad_type);
    RUN_TEST(test_H_lua_str_html_escape_entities);
    RUN_TEST(test_H_lua_str_html_escape_bytes);
    RUN_TEST(test_H_lua_str_html_escape_installed);
    return UNITY_END();
}
