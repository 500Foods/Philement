/*
 * Unity Test File: H_lua_crypto_sha256_hex
 *
 * 64 lowercase hex characters. The empty string is the empty digest.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_crypto_sha256_hex_null_state(void);
void test_H_lua_crypto_sha256_hex_bad_type(void);
void test_H_lua_crypto_sha256_hex_vectors(void);
void test_H_lua_install_crypto_fields(void);
void test_H_lua_install_crypto_missing_h(void);

static lua_State* L = NULL;

static void assert_hex(const char* in, size_t in_len, const char* expect) {
    size_t got_len = 0;
    const char* got = NULL;
    int n = 0;

    lua_settop(L, 0);
    lua_pushlstring(L, in, in_len);
    n = H_lua_crypto_sha256_hex(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    got = lua_tolstring(L, -1, &got_len);
    TEST_ASSERT_NOT_NULL(got);
    TEST_ASSERT_EQUAL_UINT64(64u, (uint64_t)got_len);
    TEST_ASSERT_EQUAL_STRING(expect, got);
}

static void assert_err(const char* err) {
    int n = 0;

    n = H_lua_crypto_sha256_hex(L);
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_TRUE(lua_isnil(L, -2));
    TEST_ASSERT_EQUAL_STRING(err, lua_tostring(L, -1));
}

void setUp(void) {
    L = luaL_newstate();
    TEST_ASSERT_NOT_NULL(L);
    lua_newtable(L);
    lua_setglobal(L, "H");
    H_lua_install_crypto(L);
    lua_settop(L, 0);
}

void tearDown(void) {
    if (L) {
        lua_close(L);
        L = NULL;
    }
}

void test_H_lua_crypto_sha256_hex_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_crypto_sha256_hex(NULL));
    TEST_ASSERT_EQUAL_INT(0, H_lua_crypto_fail(NULL, H_LUA_CRYPTO_ERR_BAD_STRING));
    TEST_ASSERT_EQUAL_INT(-1, H_lua_crypto_string_at(NULL, 1, NULL, NULL));
}

void test_H_lua_crypto_sha256_hex_bad_type(void) {
    lua_settop(L, 0);
    assert_err(H_LUA_CRYPTO_ERR_BAD_STRING);

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    assert_err(H_LUA_CRYPTO_ERR_BAD_STRING);

    lua_settop(L, 0);
    lua_pushnil(L);
    assert_err(H_LUA_CRYPTO_ERR_BAD_STRING);
}

void test_H_lua_crypto_sha256_hex_vectors(void) {
    const char raw[] = {'a', '\0', 'b'};

    assert_hex("", 0u,
               "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    assert_hex("abc", 3u,
               "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    assert_hex(raw, 3u,
               "59b271ae1bbcb1d31d41929817f4b16fb439eb4f31520b5ad1d5ce98920a7138");
}

void test_H_lua_install_crypto_fields(void) {
    static const char* names[] = {
        "sha256_hex", "hmac_sha256_hex", "random_hex",
        "base64_encode", "base64_decode", NULL
    };
    static const lua_CFunction fns[] = {
        H_lua_crypto_sha256_hex, H_lua_crypto_hmac_sha256_hex,
        H_lua_crypto_random_hex, H_lua_crypto_base64_encode,
        H_lua_crypto_base64_decode
    };
    int top = 0;
    size_t i = 0;
    lua_CFunction got = NULL;

    top = lua_gettop(L);
    H_lua_install_crypto(L);
    TEST_ASSERT_EQUAL_INT(top, lua_gettop(L));

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "crypto");
    TEST_ASSERT_TRUE(lua_istable(L, -1));
    for (i = 0; names[i] != NULL; i++) {
        lua_getfield(L, -1, names[i]);
        got = lua_tocfunction(L, -1);
        TEST_ASSERT_TRUE(got == fns[i]);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    lua_getfield(L, -1, "uuid");
    TEST_ASSERT_TRUE(lua_istable(L, -1));
    lua_getfield(L, -1, "v4");
    got = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(got == H_lua_uuid_v4);
}

void test_H_lua_install_crypto_missing_h(void) {
    int top = 0;

    lua_pushnil(L);
    lua_setglobal(L, "H");
    top = lua_gettop(L);
    H_lua_install_crypto(L);
    TEST_ASSERT_EQUAL_INT(top, lua_gettop(L));
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnil(L, -1));

    lua_pushinteger(L, 1);
    lua_setglobal(L, "H");
    H_lua_install_crypto(L);
    lua_getglobal(L, "H");
    TEST_ASSERT_TRUE(lua_isnumber(L, -1));

    H_lua_install_crypto(NULL);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_crypto_sha256_hex_null_state);
    RUN_TEST(test_H_lua_crypto_sha256_hex_bad_type);
    RUN_TEST(test_H_lua_crypto_sha256_hex_vectors);
    RUN_TEST(test_H_lua_install_crypto_fields);
    RUN_TEST(test_H_lua_install_crypto_missing_h);
    return UNITY_END();
}
