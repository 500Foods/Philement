/*
 * Unity Test File: H_lua_uuid_v4
 *
 * 36 lowercase hex characters with hyphens. Version nibble 4.
 * Variant nibble is 8, 9, a, or b. Extra arguments are ignored.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <src/scripting/scripting_api.h>
#include <src/scripting/scripting_api_internal.h>

void test_H_lua_uuid_v4_null_state(void);
void test_H_lua_uuid_v4_shape(void);
void test_H_lua_uuid_v4_ignores_extra(void);
void test_H_crypto_uuid_format_null(void);

static lua_State* L = NULL;

static int is_hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

static void assert_uuid(const char* text, size_t len) {
    size_t i = 0;
    char variant = 0;

    TEST_ASSERT_EQUAL_UINT64(36u, (uint64_t)len);
    TEST_ASSERT_NOT_NULL(text);
    for (i = 0; i < 36u; i++) {
        if (i == 8u || i == 13u || i == 18u || i == 23u) {
            TEST_ASSERT_EQUAL_CHAR('-', text[i]);
        } else {
            TEST_ASSERT_TRUE(is_hex(text[i]));
        }
    }
    TEST_ASSERT_EQUAL_CHAR('4', text[14]);
    variant = text[19];
    TEST_ASSERT_TRUE(variant == '8' || variant == '9' ||
                     variant == 'a' || variant == 'b');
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

void test_H_lua_uuid_v4_null_state(void) {
    TEST_ASSERT_EQUAL_INT(0, H_lua_uuid_v4(NULL));
}

void test_H_lua_uuid_v4_shape(void) {
    char saved[36];
    const char* first = NULL;
    const char* second = NULL;
    size_t first_len = 0;
    size_t second_len = 0;
    int n = 0;

    lua_settop(L, 0);
    n = H_lua_uuid_v4(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    first = lua_tolstring(L, -1, &first_len);
    assert_uuid(first, first_len);
    memcpy(saved, first, sizeof(saved));

    lua_settop(L, 0);
    n = H_lua_uuid_v4(L);
    TEST_ASSERT_EQUAL_INT(1, n);
    second = lua_tolstring(L, -1, &second_len);
    assert_uuid(second, second_len);
    TEST_ASSERT_TRUE(memcmp(saved, second, sizeof(saved)) != 0);
}

void test_H_lua_uuid_v4_ignores_extra(void) {
    const char* got = NULL;
    size_t got_len = 0;
    lua_CFunction fn = NULL;

    lua_settop(L, 0);
    lua_pushinteger(L, 1);
    lua_pushlstring(L, "extra", 5u);
    TEST_ASSERT_EQUAL_INT(1, H_lua_uuid_v4(L));
    got = lua_tolstring(L, -1, &got_len);
    assert_uuid(got, got_len);

    lua_getglobal(L, "H");
    lua_getfield(L, -1, "uuid");
    lua_getfield(L, -1, "v4");
    fn = lua_tocfunction(L, -1);
    TEST_ASSERT_TRUE(fn == H_lua_uuid_v4);
}

void test_H_crypto_uuid_format_null(void) {
    unsigned char b[16];
    char out[37];
    size_t i = 0;

    memset(b, 0, sizeof(b));
    memset(out, 0, sizeof(out));
    H_crypto_uuid_format(NULL, out);
    H_crypto_hex_write(NULL, 4u, out);
    H_crypto_hex_write(b, 4u, NULL);
    for (i = 0; i < sizeof(b); i++) {
        b[i] = (unsigned char)i;
    }
    b[6] = (unsigned char)((b[6] & 0x0Fu) | 0x40u);
    b[8] = (unsigned char)((b[8] & 0x3Fu) | 0x80u);
    H_crypto_uuid_format(b, out);
    TEST_ASSERT_EQUAL_CHAR('4', out[14]);
    TEST_ASSERT_EQUAL_CHAR('-', out[8]);
    TEST_ASSERT_EQUAL_CHAR(0, out[36]);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_H_lua_uuid_v4_null_state);
    RUN_TEST(test_H_lua_uuid_v4_shape);
    RUN_TEST(test_H_lua_uuid_v4_ignores_extra);
    RUN_TEST(test_H_crypto_uuid_format_null);
    return UNITY_END();
}
