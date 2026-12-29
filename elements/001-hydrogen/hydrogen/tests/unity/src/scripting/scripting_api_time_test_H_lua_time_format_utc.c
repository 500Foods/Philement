/*
 * Unity Test File: H_lua_time_format_utc
 *
 * Integral epoch, strftime, empty format is "", result cap 4096.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <stdint.h>
#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_time_format_utc_null_state(void);
void test_H_lua_time_format_utc_bad_input(void);
void test_H_lua_time_format_utc_vectors(void);
void test_H_lua_time_format_utc_caps(void);

static lua_State* L = NULL;

static void assert_utc(int64_t epoch, const char* fmt, const char* expect) {
    int n = 0;
    const char* got = NULL;

    lua_settop(L, 0);
    lua_pushinteger(L, (lua_Integer)epoch);
    lua_pushstring(L, fmt);
    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, n, fmt);
    got = lua_tostring(L, -1);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expect, got, fmt);
}

static void assert_utc_err(const char* err) {
    int n = 0;

    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(err, lua_tostring(L, -1));
}

void setUp(void) {
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    lua_newtable(L);
    lua_setglobal(L, "H");
    H_lua_install_time(L);
    lua_settop(L, 0);
}

void tearDown(void) {
    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void test_H_lua_time_format_utc_null_state(void) {
    const char* fmt = NULL;
    size_t len = 0;
    int n = 0;

    TEST_ASSERT_EQUAL_INT(0, H_lua_time_format_utc(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_time_push_format(NULL, 0, 0L, 0, "UTC", "%Y", 2u));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_time_format_text(NULL, 1, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_time_format_text(L, 1, NULL, &len));
    TEST_ASSERT_EQUAL_INT(0, lua_gettop(L));

    lua_settop(L, 0);
    n = H_lua_time_push_format(L, 0, 0L, 0, NULL, "%Y", 2u);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_TIME_ERR_BAD_FORMAT, lua_tostring(L, -1));

    lua_settop(L, 0);
    n = H_lua_time_push_format(L, 0, 0L, 0, "UTC", "", 0u);
    TEST_ASSERT_EQUAL_INT(1, n);
    fmt = lua_tolstring(L, -1, &len);
    TEST_ASSERT_NOT_NULL(fmt);
    TEST_ASSERT_EQUAL_UINT64(0u, (uint64_t)len);
}

void test_H_lua_time_format_utc_bad_input(void) {
    char big[8193];
    const char raw[] = {'%', 'Y', '\0', 'm'};

    lua_settop(L, 0);
    assert_utc_err(H_LUA_TIME_ERR_BAD_EPOCH);

    lua_settop(L, 0);
    lua_pushnumber(L, 1.5);
    lua_pushstring(L, "%Y");
    assert_utc_err(H_LUA_TIME_ERR_BAD_EPOCH);

    lua_settop(L, 0);
    lua_pushstring(L, "123");
    lua_pushstring(L, "%Y");
    assert_utc_err(H_LUA_TIME_ERR_BAD_EPOCH);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    assert_utc_err(H_LUA_TIME_ERR_BAD_FORMAT);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushinteger(L, 1);
    assert_utc_err(H_LUA_TIME_ERR_BAD_FORMAT);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushlstring(L, raw, sizeof raw);
    assert_utc_err(H_LUA_TIME_ERR_BAD_FORMAT);

    memset(big, 'A', sizeof big);
    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushlstring(L, big, 8193u);
    assert_utc_err(H_LUA_TIME_ERR_BAD_FORMAT);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushlstring(L, big, 4097u);
    assert_utc_err(H_LUA_TIME_ERR_BAD_FORMAT);
}

void test_H_lua_time_format_utc_vectors(void) {
    int n = 0;
    const char* got = NULL;

    assert_utc(0, "%Y-%m-%dT%H:%M:%SZ", "1970-01-01T00:00:00Z");
    assert_utc(-1, "%Y-%m-%dT%H:%M:%SZ", "1969-12-31T23:59:59Z");
    assert_utc(0, "%z %Z", "+0000 UTC");
    assert_utc(0, "%%", "%");
    assert_utc(1579118400, "%Y-%m-%d %H:%M:%S", "2020-01-15 20:00:00");

    lua_settop(L, 0);
    lua_pushnumber(L, 0.0);
    lua_pushstring(L, "%Y-%m-%dT%H:%M:%SZ");
    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tostring(L, -1);
    TEST_ASSERT_EQUAL_STRING("1970-01-01T00:00:00Z", got);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "");
    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, NULL);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_STRING("", got);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "%Y");
    lua_pushinteger(L, 7);
    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_STRING("1970", lua_tostring(L, -1));
}

void test_H_lua_time_format_utc_caps(void) {
    char fit[4096];
    char over[8192];
    int n = 0;
    size_t len = 0;
    const char* got = NULL;

    memset(fit, 'A', sizeof fit);
    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushlstring(L, fit, sizeof fit);
    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64(4096u, (uint64_t)len);
    TEST_ASSERT_EQUAL_INT('A', got[0]);
    TEST_ASSERT_EQUAL_INT('A', got[4095]);

    memset(over, 'B', sizeof over);
    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushlstring(L, over, sizeof over);
    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_TIME_ERR_BAD_FORMAT, lua_tostring(L, -1));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_time_format_utc_null_state);
    RUN_TEST(test_H_lua_time_format_utc_bad_input);
    RUN_TEST(test_H_lua_time_format_utc_vectors);
    RUN_TEST(test_H_lua_time_format_utc_caps);
    return UNITY_END();
}
