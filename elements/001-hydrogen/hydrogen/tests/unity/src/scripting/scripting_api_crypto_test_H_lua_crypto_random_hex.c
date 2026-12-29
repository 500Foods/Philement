/*
 * Unity Test File: H_lua_crypto_random_hex
 *
 * n_bytes is a Lua integer from 1 through 4096. The result is
 * 2 * n_bytes lowercase hex characters.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_crypto_random_hex_null_state(void);
void test_H_lua_crypto_random_hex_bad_count(void);
void test_H_lua_crypto_random_hex_lengths(void);

static lua_State* L = NULL;

static int hex_ok(const char* s, size_t n) {
    size_t i = 0;

    for (i = 0; i < n; i++) {
        char c = s[i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return 0;
        }
    }
    return 1;
}

static void assert_len(lua_Integer n_bytes, size_t expect) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushinteger(L, n_bytes);
    n = H_lua_crypto_random_hex(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64((uint64_t)expect, (uint64_t)got_len);
    TEST_ASSERT_TRUE(hex_ok(got, got_len));
}

static void assert_bad(void) {
    int n = 0;

    n = H_lua_crypto_random_hex(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_COUNT, lua_tostring(L, -1));
}

void setUp(void) {
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    lua_settop(L, 0);
}

void tearDown(void) {
    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void test_H_lua_crypto_random_hex_null_state(void) {
    size_t count = 9;

    TEST_ASSERT_EQUAL_INT(0, H_lua_crypto_random_hex(NULL));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_crypto_count(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_crypto_count(NULL, &count));
    TEST_ASSERT_EQUAL_UINT64(9u, (uint64_t)count);
}

void test_H_lua_crypto_random_hex_bad_count(void) {
    lua_settop(L, 0);
    assert_bad();

    lua_settop(L, 0);
    lua_pushinteger(L, 0);
    assert_bad();

    lua_settop(L, 0);
    lua_pushinteger(L, -1);
    assert_bad();

    lua_settop(L, 0);
    lua_pushinteger(L, (lua_Integer)H_LUA_CRYPTO_MAX_RANDOM + 1);
    assert_bad();

    lua_settop(L, 0);
    lua_pushnumber(L, 1.5);
    assert_bad();

    lua_settop(L, 0);
    lua_pushlstring(L, "16", 2u);
    assert_bad();
}

void test_H_lua_crypto_random_hex_lengths(void) {
    char saved[32];
    const char* first = NULL;
    const char* second = NULL;
    size_t first_len = 0;
    size_t second_len = 0;

    assert_len(1, 2u);
    assert_len(16, 32u);
    assert_len((lua_Integer)H_LUA_CRYPTO_MAX_RANDOM, 8192u);

    lua_settop(L, 0);
    lua_pushinteger(L, 16);
    TEST_ASSERT_EQUAL_INT(1, H_lua_crypto_random_hex(L));
    first = lua_tolstring(L, -1, &first_len);
    TEST_ASSERT_NOT_NULL(first);
    TEST_ASSERT_EQUAL_UINT64(32u, (uint64_t)first_len);
    memcpy(saved, first, sizeof(saved));
    lua_settop(L, 0);
    lua_pushinteger(L, 16);
    TEST_ASSERT_EQUAL_INT(1, H_lua_crypto_random_hex(L));
    second = lua_tolstring(L, -1, &second_len);
    TEST_ASSERT_NOT_NULL(second);
    TEST_ASSERT_EQUAL_UINT64(32u, (uint64_t)second_len);
    TEST_ASSERT_TRUE(memcmp(saved, second, sizeof(saved)) != 0);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_crypto_random_hex_null_state);
    RUN_TEST(test_H_lua_crypto_random_hex_bad_count);
    RUN_TEST(test_H_lua_crypto_random_hex_lengths);
    return UNITY_END();
}
