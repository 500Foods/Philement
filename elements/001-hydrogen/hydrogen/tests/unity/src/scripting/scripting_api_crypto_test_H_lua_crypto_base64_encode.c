/*
 * Unity Test File: H_lua_crypto_base64_encode
 *
 * Absent or false is standard Base64 with padding. true is base64url
 * and omits padding. An empty string is "".
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_crypto_base64_encode_null_state(void);
void test_H_lua_crypto_base64_encode_bad_type(void);
void test_H_lua_crypto_base64_encode_bad_flag(void);
void test_H_lua_crypto_base64_encode_vectors(void);

static lua_State* L = NULL;

static void push_flag_absent(const char* in, size_t in_len) {
    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
}

static void push_flag(const char* in, size_t in_len, int url_safe) {
    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
    lua_pushboolean(L, url_safe);
}

static void assert_out(const char* expect, size_t expect_len) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    n = H_lua_crypto_base64_encode(L);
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
    lua_settop(L, 0);
}

void tearDown(void) {
    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void test_H_lua_crypto_base64_encode_null_state(void) {
    size_t n = 7;
    const unsigned char raw[] = {'f'};

    TEST_ASSERT_EQUAL_INT(0, H_lua_crypto_base64_encode(NULL));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_crypto_url_flag(NULL, NULL));
    TEST_ASSERT_NULL(H_crypto_base64_encode(NULL, 1u, false, &n));
    TEST_ASSERT_EQUAL_UINT64(0u, (uint64_t)n);
    TEST_ASSERT_NULL(H_crypto_base64_encode(raw, 1u, false, NULL));
    TEST_ASSERT_EQUAL_INT(62, H_crypto_b64_value((unsigned char)'+', false));
    TEST_ASSERT_EQUAL_INT(62, H_crypto_b64_value((unsigned char)'-', true));
    TEST_ASSERT_EQUAL_INT(-1, H_crypto_b64_value((unsigned char)'-', false));
    TEST_ASSERT_EQUAL_INT(-1, H_crypto_b64_value((unsigned char)'+', true));
}

void test_H_lua_crypto_base64_encode_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_crypto_base64_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_STRING, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    n = H_lua_crypto_base64_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_crypto_base64_encode_bad_flag(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, "f", 1u);
    lua_pushnil(L);
    n = H_lua_crypto_base64_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_FLAG, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushlstring(L, "f", 1u);
    lua_pushinteger(L, 1);
    n = H_lua_crypto_base64_encode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_FLAG, lua_tostring(L, -1));
}

void test_H_lua_crypto_base64_encode_vectors(void) {
    const unsigned char mixed[] = {0xFBu, 0xFFu, 0xBFu};
    const char nul[] = {'a', '\0', 'b'};

    push_flag_absent("", 0u);
    assert_out("", 0u);
    push_flag_absent("hello", 5u);
    assert_out("aGVsbG8=", 8u);
    push_flag("hello", 5u, 0);
    assert_out("aGVsbG8=", 8u);
    push_flag("hello", 5u, 1);
    assert_out("aGVsbG8", 7u);
    push_flag_absent("f", 1u);
    assert_out("Zg==", 4u);
    push_flag("f", 1u, 1);
    assert_out("Zg", 2u);
    push_flag_absent((const char*)mixed, 3u);
    assert_out("+/+/", 4u);
    push_flag((const char*)mixed, 3u, 1);
    assert_out("-_-_", 4u);
    push_flag_absent(nul, 3u);
    assert_out("YQBi", 4u);
    push_flag(nul, 3u, 1);
    assert_out("YQBi", 4u);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_crypto_base64_encode_null_state);
    RUN_TEST(test_H_lua_crypto_base64_encode_bad_type);
    RUN_TEST(test_H_lua_crypto_base64_encode_bad_flag);
    RUN_TEST(test_H_lua_crypto_base64_encode_vectors);
    return UNITY_END();
}
