/*
 * Unity Test File: H_lua_time_parse_iso
 *
 * UTC epoch seconds. A date-only value is midnight. A space may omit the
 * zone. T requires Z or an offset. A fraction is truncated.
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

void test_H_lua_time_parse_iso_null_state(void);
void test_H_lua_time_parse_iso_bad_type(void);
void test_H_lua_time_parse_iso_epochs(void);
void test_H_lua_time_parse_iso_bad_iso(void);
void test_H_lua_time_parse_iso_calendar(void);

static lua_State* L = NULL;

static void assert_epoch(const char* text, int64_t expect) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushstring(L, text);
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, n, text);
    TEST_ASSERT_TRUE(lua_isinteger(L, -1));
    TEST_ASSERT_EQUAL_INT64_MESSAGE(expect, (int64_t)lua_tointeger(L, -1), text);
}

static void assert_bad_text(const char* text, const char* err) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushstring(L, text);
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT_MESSAGE(2, n, text);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING_MESSAGE(err, lua_tostring(L, -1), text);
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

void test_H_lua_time_parse_iso_null_state(void) {
    int64_t epoch = 0;
    size_t index = 0;
    int offset = 0;
    int digits = 0;

    TEST_ASSERT_EQUAL_INT(0, H_lua_time_parse_iso(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_time_fail(NULL, H_LUA_TIME_ERR_BAD_ISO));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_time_epoch_at(NULL, 1, NULL));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_time_epoch_at(L, 1, NULL));
    TEST_ASSERT_EQUAL_INT(0, lua_gettop(L));

    lua_settop(L, 0);
    TEST_ASSERT_EQUAL_INT(2, H_lua_time_fail(L, NULL));
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_TIME_ERR_BAD_ISO, lua_tostring(L, -1));

    TEST_ASSERT_FALSE(H_time_parse_text(NULL, 1u, &epoch));
    TEST_ASSERT_FALSE(H_time_parse_text("", 0u, &epoch));
    TEST_ASSERT_FALSE(H_time_utc_from_fields(1970, 1, 1, 0, 0, 0, 0, NULL));
    TEST_ASSERT_FALSE(H_time_take_char(NULL, 1u, &index, '-'));
    TEST_ASSERT_FALSE(H_time_take_digits(NULL, 1u, &index, 2, &digits));
    TEST_ASSERT_FALSE(H_time_parse_zone(NULL, 1u, &index, &offset));
}

void test_H_lua_time_parse_iso_bad_type(void) {
    int n = 0;
    const char raw[] = {'2', '0', '2', '0', '-', '0', '1', '-', '1', '5', '\0', 'Z'};

    lua_settop(L, 0);
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_TIME_ERR_BAD_STRING, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_TIME_ERR_BAD_STRING, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushnil(L);
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_TIME_ERR_BAD_STRING, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushlstring(L, raw, sizeof raw);
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_TIME_ERR_BAD_ISO, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushstring(L, "1970-01-01T00:00:00Z");
    lua_pushinteger(L, 9);
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_INT64(0, (int64_t)lua_tointeger(L, -1));
}

void test_H_lua_time_parse_iso_epochs(void) {
    const char* zform = "2020-01-15T00:00:00ZTRAILING";
    int64_t epoch = 0;

    assert_epoch("1970-01-01T00:00:00Z", 0);
    assert_epoch("1970-01-01t00:00:00z", 0);
    assert_epoch("1969-12-31T23:59:59Z", -1);
    assert_epoch("2020-01-15", 1579046400);
    assert_epoch("2020-01-15 12:00:00", 1579089600);
    assert_epoch("2020-01-15 12:00:00Z", 1579089600);
    assert_epoch("2020-01-15 12:00:00-08:00", 1579118400);
    assert_epoch("2020-01-15T12:00:00-08:00", 1579118400);
    assert_epoch("2020-01-15T12:00:00-0800", 1579118400);
    assert_epoch("2020-01-15T12:00:00-08", 1579118400);
    assert_epoch("2020-01-15T12:00:00+05:30", 1579069800);
    assert_epoch("2020-01-15T12:00:00+0530", 1579069800);
    assert_epoch("2020-01-15T12:00:00+05:00", 1579071600);
    assert_epoch("2020-01-15T12:00:00+05", 1579071600);
    assert_epoch("2020-01-15T12:00:00.123456789-08:00", 1579118400);
    assert_epoch("2020-01-15T12:00:00.9Z", 1579089600);
    assert_epoch("2020-02-29T00:00:00Z", 1582934400);
    assert_epoch("2000-02-29T00:00:00Z", 951782400);

    TEST_ASSERT_TRUE(H_time_parse_text(zform, 20u, &epoch));
    TEST_ASSERT_EQUAL_INT64(1579046400, epoch);
}

void test_H_lua_time_parse_iso_bad_iso(void) {
    static const char* bad[] = {
        "",
        "2020-01-15Z",
        "2020-01-15T12:00:00",
        "2020-01-15  12:00:00",
        "2020-01-15 ",
        "2020-1-15T00:00:00Z",
        "2019-02-29T00:00:00Z",
        "1900-02-29T00:00:00Z",
        "2020-04-31T00:00:00Z",
        "2020-00-10T00:00:00Z",
        "2020-13-01T00:00:00Z",
        "2020-01-00T00:00:00Z",
        "2020-01-15T24:00:00Z",
        "2020-01-15T12:60:00Z",
        "2020-01-15T12:00:60Z",
        "2020-01-15T12:00:00+0530Z",
        "2020-01-15T12:00:00+08:60",
        "2020-01-15T12:00:00.",
        "2020-01-15T12:00:00.Z",
        "2020-01-15T12:00:00.1234567890Z",
        "2020-01-15T00:00:00Zjunk",
        "2020-01-15T00:00:00+05:30:00",
        NULL
    };
    size_t i = 0;

    for (i = 0; bad[i] != NULL; i++) {
        assert_bad_text(bad[i], H_LUA_TIME_ERR_BAD_ISO);
    }
}

void test_H_lua_time_parse_iso_calendar(void) {
    static const int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int month = 0;
    int n = 0;
    const char* got = NULL;

    TEST_ASSERT_TRUE(H_time_is_leap(2020));
    TEST_ASSERT_TRUE(H_time_is_leap(2000));
    TEST_ASSERT_FALSE(H_time_is_leap(2019));
    TEST_ASSERT_FALSE(H_time_is_leap(1900));
    TEST_ASSERT_EQUAL_INT(29, H_time_days_in_month(2020, 2));
    TEST_ASSERT_EQUAL_INT(28, H_time_days_in_month(2019, 2));
    TEST_ASSERT_EQUAL_INT(0, H_time_days_in_month(2020, 0));
    TEST_ASSERT_EQUAL_INT(0, H_time_days_in_month(2020, 13));
    for (month = 1; month <= 12; month++) {
        int expect = days[month];
        if (month == 2) {
            expect = 29;
        }
        TEST_ASSERT_EQUAL_INT(expect, H_time_days_in_month(2020, month));
    }

    lua_settop(L, 0);
    lua_pushstring(L, "2000-02-29T00:00:00Z");
    n = H_lua_time_parse_iso(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    lua_settop(L, 0);
    lua_pushinteger(L, (lua_Integer)951782400);
    lua_pushstring(L, "%Y-%m-%dT%H:%M:%SZ");
    n = H_lua_time_format_utc(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tostring(L, -1);
    TEST_ASSERT_EQUAL_STRING("2000-02-29T00:00:00Z", got);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_time_parse_iso_null_state);
    RUN_TEST(test_H_lua_time_parse_iso_bad_type);
    RUN_TEST(test_H_lua_time_parse_iso_epochs);
    RUN_TEST(test_H_lua_time_parse_iso_bad_iso);
    RUN_TEST(test_H_lua_time_parse_iso_calendar);
    return UNITY_END();
}
