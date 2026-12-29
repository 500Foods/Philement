/*
 * Unity Test File: H_lua_crypto_hmac_sha256_hex
 *
 * Key is the first argument. The digest is 64 lowercase hex characters.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_crypto_hmac_sha256_hex_null_state(void);
void test_H_lua_crypto_hmac_sha256_hex_bad_type(void);
void test_H_lua_crypto_hmac_sha256_hex_vectors(void);

static lua_State* L = NULL;

static void assert_hex(const char* key, size_t key_len,
                       const char* msg, size_t msg_len,
                       const char* expect) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, key, key_len);
    lua_pushlstring(L, msg, msg_len);
    n = H_lua_crypto_hmac_sha256_hex(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64(64u, (uint64_t)got_len);
    TEST_ASSERT_EQUAL_STRING(expect, got);
}

void setUp(void) {
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    luaL_openlibs(L);
    lua_settop(L, 0);
}

void tearDown(void) {
    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void test_H_lua_crypto_hmac_sha256_hex_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_crypto_hmac_sha256_hex(NULL));
}

void test_H_lua_crypto_hmac_sha256_hex_bad_type(void) {
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_crypto_hmac_sha256_hex(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_STRING, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushlstring(L, "key", 3u);
    n = H_lua_crypto_hmac_sha256_hex(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_STRING, lua_tostring(L, -1));

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    lua_pushlstring(L, "msg", 3u);
    n = H_lua_crypto_hmac_sha256_hex(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_STRING(H_LUA_CRYPTO_ERR_BAD_STRING, lua_tostring(L, -1));
}

void test_H_lua_crypto_hmac_sha256_hex_vectors(void) {
    const char key[] = {'a', '\0', 'b'};
    const char* fox = "The quick brown fox jumps over the lazy dog";

    assert_hex("", 0u, "", 0u,
               "b613679a0814d9ec772f95d778c35fc5ff1697c493715653c6c712144292c5ad");
    assert_hex("key", 3u, fox, strlen(fox),
               "f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8");
    assert_hex(key, 3u, "xy", 2u,
               "9de473eeb38f6484a9d358d596743b7e2b190ff90d58f88e8348f0ee695ab395");
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_crypto_hmac_sha256_hex_null_state);
    RUN_TEST(test_H_lua_crypto_hmac_sha256_hex_bad_type);
    RUN_TEST(test_H_lua_crypto_hmac_sha256_hex_vectors);
    return UNITY_END();
}
