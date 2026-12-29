/*
 * Unity Test File: H_lua_str_trim
 *
 * Leading and trailing Unicode White_Space. Interior whitespace stays.
 * Invalid UTF-8 is nil, "bad utf8". A non-string is nil, "bad string".
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_str_trim_null_state(void);
void test_H_lua_str_trim_bad_type(void);
void test_H_lua_str_trim_empty_and_ascii(void);
void test_H_lua_str_trim_unicode_whitespace(void);
void test_H_lua_str_trim_keeps_non_whitespace(void);
void test_H_lua_str_trim_bad_utf8(void);
void test_H_lua_install_str_fields(void);
void test_H_lua_install_str_missing_h(void);

static lua_State* L = NULL;

static void assert_bytes(const char* in, size_t in_len,
                          const char* expect, size_t expect_len) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
    n = H_lua_str_trim(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64((uint64_t)expect_len, (uint64_t)got_len);
    if (expect_len > 0u) {
        TEST_ASSERT_EQUAL_MEMORY(expect, got, expect_len);
    }
}

static void assert_err(const char* err) {
    int n = H_lua_str_trim(L);

    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(err, lua_tostring(L, -1));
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

void test_H_lua_str_trim_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_str_trim(NULL));
}

void test_H_lua_str_trim_bad_type(void) {
    lua_settop(L, 0);
    assert_err(H_LUA_STR_ERR_BAD_STRING);

    lua_settop(L, 0);
    lua_pushnil(L);
    assert_err(H_LUA_STR_ERR_BAD_STRING);

    lua_settop(L, 0);
    lua_pushinteger(L, 65);
    assert_err(H_LUA_STR_ERR_BAD_STRING);

    lua_settop(L, 0);
    lua_pushboolean(L, 1);
    assert_err(H_LUA_STR_ERR_BAD_STRING);

    lua_settop(L, 0);
    lua_newtable(L);
    assert_err(H_LUA_STR_ERR_BAD_STRING);
}

void test_H_lua_str_trim_empty_and_ascii(void) {
    assert_bytes("", 0u, "", 0u);
    assert_bytes("  \t\r\n\v\f", 7u, "", 0u);
    assert_bytes("  A  B  ", 8u, "A  B", 4u);
    assert_bytes("A", 1u, "A", 1u);
    assert_bytes(" \xC3\x89mile ", 8u, "\xC3\x89mile", 6u);
}

void test_H_lua_str_trim_unicode_whitespace(void) {
    static const char* pads[] = {
        "\t", "\n", "\v", "\f", "\r", " ",
        "\xC2\x85", "\xC2\xA0", "\xE1\x9A\x80",
        "\xE2\x80\x80", "\xE2\x80\x81", "\xE2\x80\x82",
        "\xE2\x80\x83", "\xE2\x80\x84", "\xE2\x80\x85",
        "\xE2\x80\x86", "\xE2\x80\x87", "\xE2\x80\x88",
        "\xE2\x80\x89", "\xE2\x80\x8A",
        "\xE2\x80\xA8", "\xE2\x80\xA9", "\xE2\x80\xAF",
        "\xE2\x81\x9F", "\xE3\x80\x80",
        NULL
    };
    size_t i = 0;

    for (i = 0; pads[i] != NULL; i++) {
        char buf[16];
        size_t n = strlen(pads[i]);

        TEST_ASSERT_TRUE(n + 1u + n < sizeof(buf));
        memcpy(buf, pads[i], n);
        buf[n] = 'A';
        memcpy(buf + n + 1u, pads[i], n);
        assert_bytes(buf, n + 1u + n, "A", 1u);
    }
}

void test_H_lua_str_trim_keeps_non_whitespace(void) {
    assert_bytes("\xE2\x80\x8B" "A", 4u, "\xE2\x80\x8B" "A", 4u);
    assert_bytes("\xEF\xBB\xBF" "A", 4u, "\xEF\xBB\xBF" "A", 4u);
    assert_bytes("A" "\xC2\xA0" "B", 4u, "A" "\xC2\xA0" "B", 4u);
}

void test_H_lua_str_trim_bad_utf8(void) {
    static const char* bad[] = {
        "\x80", "\xC3", "\xC3\x28", "\xC0\x80",
        "\xED\xA0\x80", "\xF5\x80\x80\x80", "a\x80" "b",
        NULL
    };
    size_t i = 0;

    for (i = 0; bad[i] != NULL; i++) {
        lua_settop(L, 0);
        lua_pushlstring(L, bad[i], strlen(bad[i]));
        assert_err(H_LUA_STR_ERR_BAD_UTF8);
    }
}

void test_H_lua_install_str_fields(void) {
    static const char* names[] = {
        "trim", "lower_utf8", "upper_utf8", "fold_accents",
        "html_escape", "url_encode", "url_decode", NULL
    };
    static const lua_CFunction fns[] = {
        H_lua_str_trim, H_lua_str_lower_utf8, H_lua_str_upper_utf8,
        H_lua_str_fold_accents, H_lua_str_html_escape,
        H_lua_str_url_encode, H_lua_str_url_decode
    };
    int top = 0;
    size_t i = 0;

    top = lua_gettop(L);
    H_lua_install_str(L);
    TEST_ASSERT_EQUAL_INT(top, lua_gettop(L));

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "str");
    TEST_ASSERT_TRUE(lua_istable(L, -1));
    for (i = 0; names[i] != NULL; i++) {
        lua_CFunction got = NULL;

        lua_getfield(L, -1, names[i]);
        got = lua_tocfunction(L, -1);
        TEST_ASSERT_TRUE(got == fns[i]);
        lua_pop(L, 1);
    }
}

void test_H_lua_install_str_missing_h(void) {
    int top = 0;

    lua_pushnil(L);
    lua_setglobal(L, "H");
    top = lua_gettop(L);
    H_lua_install_str(L);
    TEST_ASSERT_EQUAL_INT(top, lua_gettop(L));
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));

    lua_pushinteger(L, 1);
    lua_setglobal(L, "H");
    H_lua_install_str(L);
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnumber(L, -1));

    TEST_ASSERT_EQUAL_INT(-1, H_lua_str_require(NULL, NULL, NULL));
    H_lua_install_str(NULL);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_str_trim_null_state);
    RUN_TEST(test_H_lua_str_trim_bad_type);
    RUN_TEST(test_H_lua_str_trim_empty_and_ascii);
    RUN_TEST(test_H_lua_str_trim_unicode_whitespace);
    RUN_TEST(test_H_lua_str_trim_keeps_non_whitespace);
    RUN_TEST(test_H_lua_str_trim_bad_utf8);
    RUN_TEST(test_H_lua_install_str_fields);
    RUN_TEST(test_H_lua_install_str_missing_h);
    return UNITY_END();
}
