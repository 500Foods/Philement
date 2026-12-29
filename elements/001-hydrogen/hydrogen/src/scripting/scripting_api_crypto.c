/*
 * Lua host API for crypto and UUIDs.
 *
 * H.crypto.sha256_hex, hmac_sha256_hex, random_hex, base64_encode,
 * base64_decode, and H.uuid.v4.
 *
 * Digests are 64 lowercase hex characters. HMAC calls
 * utils_hmac_sha256 and then hex-encodes the raw bytes.
 * utils_sha256_hash stays base64url and is not used here.
 *
 * random_hex takes a Lua integer from 1 through 4096 and returns
 * twice that many hex characters from RAND_bytes. H.uuid.v4 is a
 * separate RAND_bytes path. generate_uuid is left on its callers.
 *
 * Base64 encode with no flag or false is RFC 4648 with padding.
 * true is base64url and omits padding. Decode accepts optional
 * padding on both alphabets, rejects the other alphabet, rejects
 * whitespace, and rejects non-zero unused bits. An empty string
 * encodes and decodes as "".
 */

#include <src/hydrogen.h>

#include <limits.h>
#include <stdlib.h>

#include <lua.h>
#include <openssl/sha.h>

#include <src/utils/utils_crypto.h>

#include "scripting_api.h"
#include "scripting_api_internal.h"

static const char H_CRYPTO_HEX[] = "0123456789abcdef";
static const char H_CRYPTO_B64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static const char H_CRYPTO_B64URL[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

int H_lua_crypto_fail(lua_State* L, const char* err) {
    if (!L) {
        return 0;
    }
    lua_pushnil(L);
    lua_pushstring(L, err != NULL ? err : H_LUA_CRYPTO_ERR_BAD_STRING);
    return 2;
}

int H_lua_crypto_string_at(lua_State* L, int idx, const char** text,
                           size_t* len) {
    if (!L || !text || !len) {
        return -1;
    }
    if (lua_type(L, idx) != LUA_TSTRING) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_CRYPTO_ERR_BAD_STRING);
        return -1;
    }
    *text = lua_tolstring(L, idx, len);
    if (!*text) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_CRYPTO_ERR_BAD_STRING);
        return -1;
    }
    return 0;
}

int H_lua_crypto_url_flag(lua_State* L, bool* url_safe) {
    if (!L || !url_safe) {
        return -1;
    }
    if (lua_gettop(L) < 2) {
        *url_safe = false;
        return 0;
    }
    if (lua_type(L, 2) != LUA_TBOOLEAN) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_CRYPTO_ERR_BAD_FLAG);
        return -1;
    }
    *url_safe = lua_toboolean(L, 2) ? true : false;
    return 0;
}

int H_lua_crypto_count(lua_State* L, size_t* count) {
    lua_Integer n = 0;

    if (!L || !count) {
        return -1;
    }
    if (lua_gettop(L) < 1 || !lua_isinteger(L, 1)) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_CRYPTO_ERR_BAD_COUNT);
        return -1;
    }
    n = lua_tointeger(L, 1);
    if (n < 1 || n > (lua_Integer)H_LUA_CRYPTO_MAX_RANDOM) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_CRYPTO_ERR_BAD_COUNT);
        return -1;
    }
    *count = (size_t)n;
    return 0;
}

void H_crypto_hex_write(const unsigned char* in, size_t n, char* out) {
    size_t i = 0;

    if (!in || !out) {
        return;
    }
    for (i = 0; i < n; i++) {
        out[i * 2u] = H_CRYPTO_HEX[(in[i] >> 4) & 0x0F];
        out[i * 2u + 1u] = H_CRYPTO_HEX[in[i] & 0x0F];
    }
}

int H_lua_crypto_push_hex(lua_State* L, const unsigned char* in, size_t n) {
    char* out = NULL;

    if (!L || (n > 0u && !in)) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    if (n > (SIZE_MAX - 1u) / 2u) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    out = malloc(n * 2u + 1u);
    if (!out) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    H_crypto_hex_write(in, n, out);
    out[n * 2u] = 0;
    lua_pushlstring(L, out, n * 2u);
    free(out);
    return 1;
}

int H_crypto_b64_value(unsigned char c, bool url_safe) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (int)(c - (unsigned char)'A');
    }
    if (c >= (unsigned char)'a' && c <= (unsigned char)'z') {
        return (int)(c - (unsigned char)'a') + 26;
    }
    if (c >= (unsigned char)'0' && c <= (unsigned char)'9') {
        return (int)(c - (unsigned char)'0') + 52;
    }
    if (!url_safe) {
        if (c == (unsigned char)'+') {
            return 62;
        }
        if (c == (unsigned char)'/') {
            return 63;
        }
        return -1;
    }
    if (c == (unsigned char)'-') {
        return 62;
    }
    if (c == (unsigned char)'_') {
        return 63;
    }
    return -1;
}

char* H_crypto_base64_encode(const unsigned char* data, size_t len,
                             bool url_safe, size_t* out_len) {
    const char* table = NULL;
    char* encoded = NULL;
    size_t need = 0;
    size_t i = 0;
    size_t j = 0;

    if (!out_len) {
        return NULL;
    }
    *out_len = 0;
    if (!data || len == 0u || len > (SIZE_MAX - 2u) / 4u) {
        return NULL;
    }
    table = url_safe ? H_CRYPTO_B64URL : H_CRYPTO_B64;
    if (url_safe) {
        need = (len * 4u + 2u) / 3u;
    } else {
        need = ((len + 2u) / 3u) * 4u;
    }
    encoded = malloc(need + 1u);
    if (!encoded) {
        return NULL;
    }
    while (i < len && j < need) {
        uint32_t a = data[i];
        uint32_t b = 0;
        uint32_t c = 0;
        uint32_t triple = 0;
        size_t left = len - i;

        if (left > 1u) {
            b = data[i + 1u];
        }
        if (left > 2u) {
            c = data[i + 2u];
        }
        triple = (a << 16) | (b << 8) | c;
        encoded[j++] = table[(triple >> 18) & 0x3Fu];
        if (j < need) {
            encoded[j++] = table[(triple >> 12) & 0x3Fu];
        }
        if (j < need) {
            if (left == 1u && !url_safe) {
                encoded[j++] = '=';
            } else if (left > 1u) {
                encoded[j++] = table[(triple >> 6) & 0x3Fu];
            }
        }
        if (j < need) {
            if (left < 3u && !url_safe) {
                encoded[j++] = '=';
            } else if (left > 2u) {
                encoded[j++] = table[triple & 0x3Fu];
            }
        }
        if (left < 3u) {
            break;
        }
        i += 3u;
    }
    if (j != need) {
        free(encoded);
        return NULL;
    }
    encoded[need] = 0;
    *out_len = need;
    return encoded;
}

const char* H_crypto_base64_decode(const unsigned char* in, size_t len,
                                   bool url_safe, unsigned char** out,
                                   size_t* out_len) {
    size_t pad = 0;
    size_t body = 0;
    size_t i = 0;
    size_t j = 0;
    size_t produced = 0;
    size_t rem = 0;
    unsigned char* decoded = NULL;

    if (!out || !out_len) {
        return H_LUA_CRYPTO_ERR_NOMEM;
    }
    *out = NULL;
    *out_len = 0;
    if (!in || len == 0u) {
        return H_LUA_CRYPTO_ERR_BAD_BASE64;
    }
    while (pad < len && in[len - 1u - pad] == (unsigned char)'=') {
        pad++;
        if (pad > 2u) {
            return H_LUA_CRYPTO_ERR_BAD_BASE64;
        }
    }
    if (pad > 0u && (len % 4u) != 0u) {
        return H_LUA_CRYPTO_ERR_BAD_BASE64;
    }
    body = len - pad;
    if ((body % 4u) == 1u) {
        return H_LUA_CRYPTO_ERR_BAD_BASE64;
    }
    for (i = 0; i < body; i++) {
        unsigned char c = in[i];

        if (c == (unsigned char)' ' || c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' || c == (unsigned char)'\r' ||
            H_crypto_b64_value(c, url_safe) < 0) {
            return H_LUA_CRYPTO_ERR_BAD_BASE64;
        }
    }
    rem = body % 4u;
    if (rem == 2u) {
        int b = H_crypto_b64_value(in[body - 1u], url_safe);

        if ((b & 0x0F) != 0) {
            return H_LUA_CRYPTO_ERR_BAD_BASE64;
        }
    } else if (rem == 3u) {
        int c = H_crypto_b64_value(in[body - 1u], url_safe);

        if ((c & 0x03) != 0) {
            return H_LUA_CRYPTO_ERR_BAD_BASE64;
        }
    }
    if (body > SIZE_MAX / 3u) {
        return H_LUA_CRYPTO_ERR_NOMEM;
    }
    produced = (body * 3u) / 4u;
    decoded = malloc(produced + 1u);
    if (!decoded) {
        return H_LUA_CRYPTO_ERR_NOMEM;
    }
    i = 0;
    while (i < body) {
        int a = H_crypto_b64_value(in[i], url_safe);
        int b = 0;
        int c = 0;
        int d = 0;
        uint32_t triple = 0;
        size_t have = body - i;

        if (have > 1u) {
            b = H_crypto_b64_value(in[i + 1u], url_safe);
        }
        if (have > 2u) {
            c = H_crypto_b64_value(in[i + 2u], url_safe);
        }
        if (have > 3u) {
            d = H_crypto_b64_value(in[i + 3u], url_safe);
        }
        triple = ((uint32_t)a << 18) | ((uint32_t)b << 12) |
                 ((uint32_t)c << 6) | (uint32_t)d;
        if (j < produced) {
            decoded[j++] = (unsigned char)((triple >> 16) & 0xFFu);
        }
        if (j < produced) {
            decoded[j++] = (unsigned char)((triple >> 8) & 0xFFu);
        }
        if (j < produced) {
            decoded[j++] = (unsigned char)(triple & 0xFFu);
        }
        if (have < 4u) {
            break;
        }
        i += 4u;
    }
    if (j != produced) {
        free(decoded);
        return H_LUA_CRYPTO_ERR_BAD_BASE64;
    }
    decoded[produced] = 0;
    *out = decoded;
    *out_len = produced;
    return NULL;
}

void H_crypto_uuid_format(const unsigned char* b, char* out) {
    if (!b || !out) {
        return;
    }
    H_crypto_hex_write(b, 4u, out);
    out[8] = '-';
    H_crypto_hex_write(b + 4, 2u, out + 9);
    out[13] = '-';
    H_crypto_hex_write(b + 6, 2u, out + 14);
    out[18] = '-';
    H_crypto_hex_write(b + 8, 2u, out + 19);
    out[23] = '-';
    H_crypto_hex_write(b + 10, 6u, out + 24);
    out[36] = 0;
}

int H_lua_crypto_sha256_hex(lua_State* L) {
    const char* text = NULL;
    unsigned char hash[SHA256_DIGEST_LENGTH];
    size_t len = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_crypto_string_at(L, 1, &text, &len) != 0) {
        return 2;
    }
    if (SHA256((const unsigned char*)text, len, hash) == NULL) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    return H_lua_crypto_push_hex(L, hash, sizeof(hash));
}

int H_lua_crypto_hmac_sha256_hex(lua_State* L) {
    const char* key = NULL;
    const char* msg = NULL;
    unsigned char* mac = NULL;
    unsigned int mac_len = 0;
    size_t key_len = 0;
    size_t msg_len = 0;
    int n = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_crypto_string_at(L, 1, &key, &key_len) != 0) {
        return 2;
    }
    if (H_lua_crypto_string_at(L, 2, &msg, &msg_len) != 0) {
        return 2;
    }
    if (key_len > (size_t)INT_MAX || msg_len > (size_t)INT_MAX) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    mac = utils_hmac_sha256((const unsigned char*)msg, msg_len,
                            key, key_len, &mac_len);
    if (!mac || mac_len != SHA256_DIGEST_LENGTH) {
        free(mac);
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    n = H_lua_crypto_push_hex(L, mac, mac_len);
    free(mac);
    return n;
}

int H_lua_crypto_random_hex(lua_State* L) {
    unsigned char* buf = NULL;
    size_t n = 0;
    int rc = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_crypto_count(L, &n) != 0) {
        return 2;
    }
    buf = malloc(n);
    if (!buf) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    if (!utils_random_bytes(buf, n)) {
        free(buf);
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_RANDOM);
    }
    rc = H_lua_crypto_push_hex(L, buf, n);
    free(buf);
    return rc;
}

int H_lua_crypto_base64_encode(lua_State* L) {
    const char* text = NULL;
    char* encoded = NULL;
    size_t len = 0;
    size_t out_len = 0;
    bool url_safe = false;

    if (!L) {
        return 0;
    }
    if (H_lua_crypto_string_at(L, 1, &text, &len) != 0) {
        return 2;
    }
    if (H_lua_crypto_url_flag(L, &url_safe) != 0) {
        return 2;
    }
    if (len == 0u) {
        lua_pushlstring(L, "", 0u);
        return 1;
    }
    encoded = H_crypto_base64_encode((const unsigned char*)text, len,
                                      url_safe, &out_len);
    if (!encoded) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_NOMEM);
    }
    lua_pushlstring(L, encoded, out_len);
    free(encoded);
    return 1;
}

int H_lua_crypto_base64_decode(lua_State* L) {
    const char* text = NULL;
    const char* err = NULL;
    unsigned char* decoded = NULL;
    size_t len = 0;
    size_t out_len = 0;
    bool url_safe = false;

    if (!L) {
        return 0;
    }
    if (H_lua_crypto_string_at(L, 1, &text, &len) != 0) {
        return 2;
    }
    if (H_lua_crypto_url_flag(L, &url_safe) != 0) {
        return 2;
    }
    if (len == 0u) {
        lua_pushlstring(L, "", 0u);
        return 1;
    }
    err = H_crypto_base64_decode((const unsigned char*)text, len, url_safe,
                                  &decoded, &out_len);
    if (err) {
        free(decoded);
        return H_lua_crypto_fail(L, err);
    }
    lua_pushlstring(L, (const char*)decoded, out_len);
    free(decoded);
    return 1;
}

int H_lua_uuid_v4(lua_State* L) {
    unsigned char b[16];
    char out[37];

    if (!L) {
        return 0;
    }
    if (!utils_random_bytes(b, sizeof(b))) {
        return H_lua_crypto_fail(L, H_LUA_CRYPTO_ERR_RANDOM);
    }
    b[6] = (unsigned char)((b[6] & 0x0Fu) | 0x40u);
    b[8] = (unsigned char)((b[8] & 0x3Fu) | 0x80u);
    H_crypto_uuid_format(b, out);
    lua_pushlstring(L, out, 36u);
    return 1;
}

void H_lua_install_crypto(lua_State* L) {
    if (!L) {
        return;
    }
    lua_getglobal(L, "H");
    if (!lua_istable(L, -1)) {
        log_this(SR_SCRIPTING, "H_lua_install_crypto: H table missing",
                 LOG_LEVEL_ERROR, 0);
        lua_pop(L, 1);
        return;
    }
    lua_newtable(L);
    lua_pushcfunction(L, H_lua_crypto_sha256_hex);
    lua_setfield(L, -2, "sha256_hex");
    lua_pushcfunction(L, H_lua_crypto_hmac_sha256_hex);
    lua_setfield(L, -2, "hmac_sha256_hex");
    lua_pushcfunction(L, H_lua_crypto_random_hex);
    lua_setfield(L, -2, "random_hex");
    lua_pushcfunction(L, H_lua_crypto_base64_encode);
    lua_setfield(L, -2, "base64_encode");
    lua_pushcfunction(L, H_lua_crypto_base64_decode);
    lua_setfield(L, -2, "base64_decode");
    lua_setfield(L, -2, "crypto");

    lua_newtable(L);
    lua_pushcfunction(L, H_lua_uuid_v4);
    lua_setfield(L, -2, "v4");
    lua_setfield(L, -2, "uuid");
    lua_pop(L, 1);
}
