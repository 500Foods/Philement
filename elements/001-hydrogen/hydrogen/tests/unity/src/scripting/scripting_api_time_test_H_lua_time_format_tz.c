/*
 * Unity Test File: H_lua_time_format_tz
 *
 * IANA names come from /usr/share/zoneinfo. An unknown name formats as UTC.
 * A malformed name is an error. The process TZ is not changed.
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

void test_H_lua_time_format_tz_null_state(void);
void test_H_lua_time_format_tz_bad_input(void);
void test_H_lua_time_format_tz_zones(void);
void test_H_lua_install_time_fields(void);
void test_H_lua_install_time_missing_h(void);

static lua_State* L = NULL;

static void assert_tz(int64_t epoch, const char* zone, const char* fmt,
                      const char* expect) {
    int n = 0;
    const char* got = NULL;

    lua_settop(L, 0);
    lua_pushinteger(L, (lua_Integer)epoch);
    lua_pushstring(L, zone);
    lua_pushstring(L, fmt);
    n = H_lua_time_format_tz(L);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, n, zone);
    got = lua_tostring(L, -1);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expect, got, zone);
}

static void assert_tz_err(const char* err) {
    int n = 0;

    n = H_lua_time_format_tz(L);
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

void test_H_lua_time_format_tz_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_time_format_tz(NULL));
    H_lua_install_time(NULL);
}

void test_H_lua_time_format_tz_bad_input(void) {
    char name[66];

    lua_settop(L, 0);
    assert_tz_err(H_LUA_TIME_ERR_BAD_EPOCH);

    lua_settop(L, 0);
    lua_pushnumber(L, 1.5);
    lua_pushstring(L, "UTC");
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_EPOCH);

    lua_settop(L, 0);
    lua_pushstring(L, "123");
    lua_pushstring(L, "UTC");
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_EPOCH);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushinteger(L, 1);
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "");
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "..");
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "/UTC");
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "America/../Vancouver");
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "Bad Zone");
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    memset(name, 'A', sizeof name);
    name[65] = '\0';
    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushlstring(L, name, 65u);
    lua_pushstring(L, "%Y");
    assert_tz_err(H_LUA_TIME_ERR_BAD_TIMEZONE);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "UTC");
    assert_tz_err(H_LUA_TIME_ERR_BAD_FORMAT);

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    lua_pushstring(L, "UTC");
    lua_pushinteger(L, 1);
    assert_tz_err(H_LUA_TIME_ERR_BAD_FORMAT);
}

void test_H_lua_time_format_tz_zones(void) {
    const char* fmt = "%Y-%m-%d %H:%M:%S %Z %z";

    assert_tz(1579118400, "America/Vancouver", fmt, "2020-01-15 12:00:00 PST -0800");
    assert_tz(1593630000, "America/Vancouver", fmt, "2020-07-01 12:00:00 PDT -0700");
    assert_tz(1579118400, "No/SuchZone", fmt, "2020-01-15 20:00:00 UTC +0000");
    assert_tz(0, "UTC", "%z %Z", "+0000 UTC");
    assert_tz(1579118400, "Etc/GMT+8", fmt, "2020-01-15 12:00:00 -08 -0800");
    assert_tz(0, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA",
              "%Y", "1970");
}

void test_H_lua_install_time_fields(void) {
    static const char* names[] = {"parse_iso", "format_utc", "format_tz", NULL};
    static const lua_CFunction fns[] = {
        H_lua_time_parse_iso, H_lua_time_format_utc, H_lua_time_format_tz
    };
    int top = 0;
    size_t i = 0;

    top = lua_gettop(L);
    H_lua_install_time(L);
    TEST_ASSERT_EQUAL_INT(top, lua_gettop(L));

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "time");
    TEST_ASSERT_TRUE(lua_istable(L, -1));
    for (i = 0; names[i] != NULL; i++) {
        lua_getfield(L, -1, names[i]);
        TEST_ASSERT_TRUE(lua_tocfunction(L, -1) == fns[i]);
        lua_pop(L, 1);
    }
}

void test_H_lua_install_time_missing_h(void) {
    int top = 0;

    lua_pushnil(L);
    lua_setglobal(L, "H");
    top = lua_gettop(L);
    H_lua_install_time(L);
    TEST_ASSERT_EQUAL_INT(top, lua_gettop(L));
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));

    lua_pushinteger(L, 1);
    lua_setglobal(L, "H");
    H_lua_install_time(L);
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnumber(L, -1));

    H_lua_install_time(NULL);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_time_format_tz_null_state);
    RUN_TEST(test_H_lua_time_format_tz_bad_input);
    RUN_TEST(test_H_lua_time_format_tz_zones);
    RUN_TEST(test_H_lua_install_time_fields);
    RUN_TEST(test_H_lua_install_time_missing_h);
    return UNITY_END();
}
