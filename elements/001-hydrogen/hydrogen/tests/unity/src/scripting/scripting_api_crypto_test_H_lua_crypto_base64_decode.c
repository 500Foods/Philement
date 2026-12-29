/*
 * Unity Test File: H_lua_crypto_base64_decode
 *
 * Optional padding is accepted on both alphabets. The other alphabet,
 * whitespace, and non-zero unused bits are nil, "bad base64".
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_crypto_base64_decode_null_state(void);
void test_H_lua_crypto_base64_decode_bad_type(void);
void test_H_lua_crypto_base64_decode_bad_flag(void);
void test_H_lua_crypto_base64_decode_vectors(void);
void test_H_lua_crypto_base64_decode_bad_payload(void);

static lua_State* L = NULL;

static void push_text(const char* in, size_t in_len, int with_flag, int url_safe) {
    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
    if (with_flag) {
        lua_pushboolean(L, url_safe);
    }
}

static void assert_out(const char* expect, size_t expect_len) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    n = H_lua_crypto_base64_decode(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64((uint64_t)expect_len, (uint64_t)got_len);
    if (expect_len > 0u) {
        TEST_ASSERT_EQUAL_MEMORY(expect, got, expect_len);
    }
}

static void assert_bad(const char* in, size_t in_len, int with_flag, int url_safe) {
    int n = 0;

    push_text(in, in_len, with_flag, url_safe);
    n = H_lua_crypto_base64_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_BASE64, lua_tostring(L, -1));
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

void test_H_lua_crypto_base64_decode_null_state(void) {
    unsigned char* out = NULL;
    size_t n = 3;

    TEST_ASSERT_EQUAL_INT(0, H_lua_crypto_base64_decode(NULL));
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_NOMEM,
                             H_crypto_base64_decode(NULL, 1u, false, NULL, &n));
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_BASE64,
                             H_crypto_base64_decode(NULL, 0u, false, &out, &n));
    TEST_ASSERT_NULL(out);
}

void test_H_lua_crypto_base64_decode_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_crypto_base64_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_crypto_base64_decode_bad_flag(void) {
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, "YQ==", 4u);
    lua_pushlstring(L, "true", 4u);
    n = H_lua_crypto_base64_decode(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_FLAG, lua_tostring(L, -1));
}

void test_H_lua_crypto_base64_decode_vectors(void) {
    const unsigned char mixed[] = {0xFBu, 0xFFu, 0xBFu};
    const char nul[] = {'a', '\0', 'b'};

    push_text("", 0u, 0, 0);
    assert_out("", 0u);
    push_text("aGVsbG8=", 8u, 0, 0);
    assert_out("hello", 5u);
    push_text("aGVsbG8", 7u, 0, 0);
    assert_out("hello", 5u);
    push_text("aGVsbG8=", 8u, 1, 1);
    assert_out("hello", 5u);
    push_text("aGVsbG8", 7u, 1, 1);
    assert_out("hello", 5u);
    push_text("YQ==", 4u, 0, 0);
    assert_out("a", 1u);
    push_text("YQ", 2u, 0, 0);
    assert_out("a", 1u);
    push_text("YQ==", 4u, 1, 1);
    assert_out("a", 1u);
    push_text("+/+/", 4u, 0, 0);
    assert_out((const char*)mixed, 3u);
    push_text("-_-_", 4u, 1, 1);
    assert_out((const char*)mixed, 3u);
    push_text("YQBi", 4u, 0, 0);
    assert_out(nul, 3u);
}

void test_H_lua_crypto_base64_decode_bad_payload(void) {
    const char spaced[] = {'a', 'G', 'V', 's', ' ', 'b', 'G', '8', '='};
    const char nul_in[] = {'Y', 'Q', '\0', '='};

    assert_bad(spaced, sizeof(spaced), 0, 0);
    assert_bad("aGVs\tbG8=", 9u, 0, 0);
    assert_bad("aGVs\nbG8=", 9u, 0, 0);
    assert_bad("aGVs\rbG8=", 9u, 0, 0);
    assert_bad("-_-_", 4u, 0, 0);
    assert_bad("+/+/", 4u, 1, 1);
    assert_bad("YR==", 4u, 0, 0);
    assert_bad("YQ=", 3u, 0, 0);
    assert_bad("====", 4u, 0, 0);
    assert_bad("a", 1u, 0, 0);
    assert_bad(nul_in, 4u, 0, 0);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_crypto_base64_decode_null_state);
    RUN_TEST(test_H_lua_crypto_base64_decode_bad_type);
    RUN_TEST(test_H_lua_crypto_base64_decode_bad_flag);
    RUN_TEST(test_H_lua_crypto_base64_decode_vectors);
    RUN_TEST(test_H_lua_crypto_base64_decode_bad_payload);
    return UNITY_END();
}
