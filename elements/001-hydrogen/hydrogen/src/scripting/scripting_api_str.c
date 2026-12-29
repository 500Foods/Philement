/*
 * Lua host API for strings.
 *
 * H.str.trim, lower_utf8, upper_utf8, fold_accents, html_escape,
 * url_encode, and url_decode.
 *
 * Case is Unicode 17 simple case: one code point in, one code point
 * out. It is not full casefold and it is not locale-sensitive, so
 * U+00DF stays U+00DF and U+0049 becomes U+0069.
 *
 * fold_accents lowercases, applies the canonical decomposition
 * mappings from UnicodeData.txt, and drops combining marks. Hangul
 * syllables are not decomposed. U+00DF, U+00E6, U+0153, U+00F8, and
 * U+0142 stay themselves.
 *
 * trim removes leading and trailing Unicode White_Space only.
 * lower, upper, fold, and trim reject invalid UTF-8. html_escape
 * and the URL functions accept any byte string. url_encode is
 * RFC 3986: space is %20 and '+' is not a space.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>

#include <lua.h>

#include "scripting_api.h"
#include "scripting_api_internal.h"

static const char H_STR_HEX[] = "0123456789ABCDEF";

bool H_str_pair_find(const uint32_t* pairs, size_t npairs, uint32_t cp,
                     uint32_t* value) {
    size_t lo = 0;
    size_t hi = 0;

    if (!pairs || !value) {
        return false;
    }
    hi = npairs;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) / 2u);
        size_t idx = mid * 2u;
        uint32_t key = pairs[idx];

        if (key == cp) {
            *value = pairs[idx + 1u];
            return true;
        }
        if (key < cp) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return false;
}

bool H_str_utf8_decode(const unsigned char* s, size_t len, size_t* used,
                       uint32_t* cp) {
    unsigned char b0 = 0;
    unsigned char b1 = 0;
    unsigned char b2 = 0;
    unsigned char b3 = 0;

    if (!s || !used || !cp || len == 0u) {
        return false;
    }
    b0 = s[0];
    if (b0 <= 0x7Fu) {
        *cp = (uint32_t)b0;
        *used = 1u;
        return true;
    }
    if (b0 < 0xC2u || b0 > 0xF4u) {
        return false;
    }
    if (b0 <= 0xDFu) {
        if (len < 2u || (s[1] & 0xC0u) != 0x80u) {
            return false;
        }
        b1 = s[1];
        *cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
        *used = 2u;
        return true;
    }
    if (b0 <= 0xEFu) {
        if (len < 3u) {
            return false;
        }
        b1 = s[1];
        b2 = s[2];
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) {
            return false;
        }
        if (b0 == 0xE0u && b1 < 0xA0u) {
            return false;
        }
        if (b0 == 0xEDu && b1 >= 0xA0u) {
            return false;
        }
        *cp = ((uint32_t)(b0 & 0x0Fu) << 12) |
              ((uint32_t)(b1 & 0x3Fu) << 6) |
              (uint32_t)(b2 & 0x3Fu);
        *used = 3u;
        return true;
    }
    if (len < 4u) {
        return false;
    }
    b1 = s[1];
    b2 = s[2];
    b3 = s[3];
    if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u ||
        (b3 & 0xC0u) != 0x80u) {
        return false;
    }
    if (b0 == 0xF0u && b1 < 0x90u) {
        return false;
    }
    if (b0 == 0xF4u && b1 >= 0x90u) {
        return false;
    }
    *cp = ((uint32_t)(b0 & 0x07u) << 18) |
          ((uint32_t)(b1 & 0x3Fu) << 12) |
          ((uint32_t)(b2 & 0x3Fu) << 6) |
          (uint32_t)(b3 & 0x3Fu);
    if (*cp > 0x10FFFFu) {
        return false;
    }
    *used = 4u;
    return true;
}

size_t H_str_utf8_encode(uint32_t cp, unsigned char* out) {
    size_t n = 0;

    if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
        return 0;
    }
    if (cp <= 0x7Fu) {
        n = 1u;
    } else if (cp <= 0x7FFu) {
        n = 2u;
    } else if (cp <= 0xFFFFu) {
        n = 3u;
    } else {
        n = 4u;
    }
    if (!out) {
        return n;
    }
    if (n == 1u) {
        out[0] = (unsigned char)cp;
    } else if (n == 2u) {
        out[0] = (unsigned char)(0xC0u | (cp >> 6));
        out[1] = (unsigned char)(0x80u | (cp & 0x3Fu));
    } else if (n == 3u) {
        out[0] = (unsigned char)(0xE0u | (cp >> 12));
        out[1] = (unsigned char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (unsigned char)(0x80u | (cp & 0x3Fu));
    } else {
        out[0] = (unsigned char)(0xF0u | (cp >> 18));
        out[1] = (unsigned char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = (unsigned char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = (unsigned char)(0x80u | (cp & 0x3Fu));
    }
    return n;
}

bool H_str_is_whitespace(uint32_t cp) {
    if (cp == 0x0009u || cp == 0x000Au || cp == 0x000Bu ||
        cp == 0x000Cu || cp == 0x000Du || cp == 0x0020u ||
        cp == 0x0085u || cp == 0x00A0u || cp == 0x1680u ||
        cp == 0x2028u || cp == 0x2029u || cp == 0x202Fu ||
        cp == 0x205Fu || cp == 0x3000u) {
        return true;
    }
    return cp >= 0x2000u && cp <= 0x200Au;
}

int H_str_hex_value(unsigned char c) {
    if (c >= (unsigned char)'0' && c <= (unsigned char)'9') {
        return (int)(c - (unsigned char)'0');
    }
    if (c >= (unsigned char)'A' && c <= (unsigned char)'F') {
        return (int)(c - (unsigned char)'A') + 10;
    }
    if (c >= (unsigned char)'a' && c <= (unsigned char)'f') {
        return (int)(c - (unsigned char)'a') + 10;
    }
    return -1;
}

bool H_str_is_unreserved(unsigned char c) {
    if ((c >= (unsigned char)'A' && c <= (unsigned char)'Z') ||
        (c >= (unsigned char)'a' && c <= (unsigned char)'z') ||
        (c >= (unsigned char)'0' && c <= (unsigned char)'9')) {
        return true;
    }
    return c == (unsigned char)'-' || c == (unsigned char)'_' ||
           c == (unsigned char)'.' || c == (unsigned char)'~';
}

size_t H_str_html_write(unsigned char c, unsigned char* out) {
    if (!out) {
        return 0;
    }
    if (c == (unsigned char)'&') {
        memcpy(out, "&amp;", 5u);
        return 5u;
    }
    if (c == (unsigned char)'<') {
        memcpy(out, "&lt;", 4u);
        return 4u;
    }
    if (c == (unsigned char)'>') {
        memcpy(out, "&gt;", 4u);
        return 4u;
    }
    if (c == (unsigned char)'"') {
        memcpy(out, "&quot;", 6u);
        return 6u;
    }
    if (c == (unsigned char)'\'') {
        memcpy(out, "&#39;", 5u);
        return 5u;
    }
    out[0] = c;
    return 1u;
}

size_t H_str_url_encode_write(unsigned char c, unsigned char* out) {
    unsigned char hi = 0;
    unsigned char lo = 0;

    if (!out) {
        return 0;
    }
    if (H_str_is_unreserved(c)) {
        out[0] = c;
        return 1u;
    }
    hi = (unsigned char)(c >> 4);
    lo = (unsigned char)(c & 0x0Fu);
    out[0] = (unsigned char)'%';
    out[1] = (unsigned char)H_STR_HEX[hi];
    out[2] = (unsigned char)H_STR_HEX[lo];
    return 3u;
}

int H_lua_str_require(lua_State* L, const char** text, size_t* len) {
    if (!L || !text || !len) {
        return -1;
    }
    if (lua_type(L, 1) != LUA_TSTRING) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_STR_ERR_BAD_STRING);
        return -1;
    }
    *text = lua_tolstring(L, 1, len);
    if (!*text) {
        lua_pushnil(L);
        lua_pushstring(L, H_LUA_STR_ERR_BAD_STRING);
        return -1;
    }
    return 0;
}

int H_lua_str_fail(lua_State* L, const char* err) {
    if (!L) {
        return 0;
    }
    lua_pushnil(L);
    lua_pushstring(L, err != NULL ? err : H_LUA_STR_ERR_BAD_STRING);
    return 2;
}

size_t H_str_fold_bytes(uint32_t cp, int depth, bool* ok) {
    uint32_t parts[2] = {0, 0};
    size_t pn = 0;
    size_t i = 0;
    size_t sum = 0;

    if (!ok || !*ok) {
        return 0;
    }
    if (depth > H_STR_FOLD_MAX_DEPTH) {
        *ok = false;
        return 0;
    }
    pn = H_str_canonical_parts(cp, parts);
    if (pn == 0u) {
        size_t n = 0;

        if (H_str_combining_class(cp) != 0) {
            return 0;
        }
        n = H_str_utf8_encode(cp, NULL);
        if (n == 0u) {
            *ok = false;
        }
        return n;
    }
    for (i = 0; i < pn; i++) {
        size_t part = H_str_fold_bytes(parts[i], depth + 1, ok);

        if (!*ok || part > SIZE_MAX - sum) {
            *ok = false;
            return 0;
        }
        sum += part;
    }
    return sum;
}

size_t H_str_fold_write(uint32_t cp, unsigned char* out, size_t cap,
                        int depth, bool* ok) {
    uint32_t parts[2] = {0, 0};
    size_t pn = 0;
    size_t i = 0;
    size_t wrote = 0;

    if (!ok || !*ok || !out) {
        return 0;
    }
    if (depth > H_STR_FOLD_MAX_DEPTH) {
        *ok = false;
        return 0;
    }
    pn = H_str_canonical_parts(cp, parts);
    if (pn == 0u) {
        size_t n = H_str_utf8_encode(cp, NULL);

        if (H_str_combining_class(cp) != 0) {
            return 0;
        }
        if (n == 0u || n > cap) {
            *ok = false;
            return 0;
        }
        return H_str_utf8_encode(cp, out);
    }
    for (i = 0; i < pn; i++) {
        size_t part = 0;

        if (wrote > cap) {
            *ok = false;
            return 0;
        }
        part = H_str_fold_write(parts[i], out + wrote, cap - wrote,
                                depth + 1, ok);
        if (!*ok || part > cap - wrote) {
            *ok = false;
            return 0;
        }
        wrote += part;
    }
    return wrote;
}

int H_lua_str_trim(lua_State* L) {
    const char* text = NULL;
    const unsigned char* s = NULL;
    size_t len = 0;
    size_t i = 0;
    size_t start = 0;
    size_t end = 0;
    bool any = false;

    if (!L) {
        return 0;
    }
    if (H_lua_str_require(L, &text, &len) != 0) {
        return 2;
    }
    s = (const unsigned char*)text;
    while (i < len) {
        uint32_t cp = 0;
        size_t used = 0;

        if (!H_str_utf8_decode(s + i, len - i, &used, &cp)) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        if (!any) {
            if (H_str_is_whitespace(cp)) {
                start = i + used;
            } else {
                any = true;
            }
        }
        i += used;
    }
    if (!any) {
        lua_pushlstring(L, "", 0u);
        return 1;
    }
    end = len;
    while (end > start) {
        size_t j = end - 1u;
        uint32_t cp = 0;
        size_t used = 0;

        while (j > start && (s[j] & 0xC0u) == 0x80u) {
            j--;
        }
        if (!H_str_utf8_decode(s + j, end - j, &used, &cp) ||
            used != end - j) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        if (!H_str_is_whitespace(cp)) {
            break;
        }
        end = j;
    }
    lua_pushlstring(L, text + start, end - start);
    return 1;
}

int H_lua_str_case(lua_State* L, bool upper) {
    const char* text = NULL;
    const unsigned char* s = NULL;
    unsigned char* out = NULL;
    size_t len = 0;
    size_t i = 0;
    size_t need = 0;
    size_t w = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_str_require(L, &text, &len) != 0) {
        return 2;
    }
    s = (const unsigned char*)text;
    while (i < len) {
        uint32_t cp = 0;
        uint32_t mapped = 0;
        size_t used = 0;
        size_t n = 0;

        if (!H_str_utf8_decode(s + i, len - i, &used, &cp)) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        mapped = upper ? H_str_simple_upper(cp) : H_str_simple_lower(cp);
        n = H_str_utf8_encode(mapped, NULL);
        if (n == 0u || n > SIZE_MAX - need) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        need += n;
        i += used;
    }
    if (need == SIZE_MAX) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    out = malloc(need + 1u);
    if (!out) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    i = 0;
    while (i < len) {
        uint32_t cp = 0;
        uint32_t mapped = 0;
        size_t used = 0;
        size_t n = 0;

        if (!H_str_utf8_decode(s + i, len - i, &used, &cp)) {
            free(out);
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        mapped = upper ? H_str_simple_upper(cp) : H_str_simple_lower(cp);
        n = H_str_utf8_encode(mapped, NULL);
        if (n == 0u || n > need - w) {
            free(out);
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        w += H_str_utf8_encode(mapped, out + w);
        i += used;
    }
    out[w] = 0;
    lua_pushlstring(L, (const char*)out, w);
    free(out);
    return 1;
}

int H_lua_str_lower_utf8(lua_State* L) {
    return H_lua_str_case(L, false);
}

int H_lua_str_upper_utf8(lua_State* L) {
    return H_lua_str_case(L, true);
}

int H_lua_str_fold_accents(lua_State* L) {
    const char* text = NULL;
    const unsigned char* s = NULL;
    unsigned char* out = NULL;
    size_t len = 0;
    size_t i = 0;
    size_t need = 0;
    size_t w = 0;
    bool ok = true;

    if (!L) {
        return 0;
    }
    if (H_lua_str_require(L, &text, &len) != 0) {
        return 2;
    }
    s = (const unsigned char*)text;
    while (i < len) {
        uint32_t cp = 0;
        size_t used = 0;
        size_t part = 0;

        if (!H_str_utf8_decode(s + i, len - i, &used, &cp)) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        part = H_str_fold_bytes(H_str_simple_lower(cp), 0, &ok);
        if (!ok || part > SIZE_MAX - need) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
        }
        need += part;
        i += used;
    }
    if (need == SIZE_MAX) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    out = malloc(need + 1u);
    if (!out) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    i = 0;
    ok = true;
    while (i < len) {
        uint32_t cp = 0;
        size_t used = 0;
        size_t part = 0;

        if (!H_str_utf8_decode(s + i, len - i, &used, &cp)) {
            free(out);
            return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_UTF8);
        }
        if (w > need) {
            free(out);
            return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
        }
        part = H_str_fold_write(H_str_simple_lower(cp), out + w, need - w,
                                0, &ok);
        if (!ok) {
            free(out);
            return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
        }
        w += part;
        i += used;
    }
    out[w] = 0;
    lua_pushlstring(L, (const char*)out, w);
    free(out);
    return 1;
}

int H_lua_str_html_escape(lua_State* L) {
    const char* text = NULL;
    const unsigned char* s = NULL;
    unsigned char* out = NULL;
    size_t len = 0;
    size_t i = 0;
    size_t need = 0;
    size_t w = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_str_require(L, &text, &len) != 0) {
        return 2;
    }
    s = (const unsigned char*)text;
    for (i = 0; i < len; i++) {
        unsigned char tmp[8] = {0};
        size_t n = H_str_html_write(s[i], tmp);

        if (n == 0u || n > SIZE_MAX - need) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
        }
        need += n;
    }
    if (need == SIZE_MAX) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    out = malloc(need + 1u);
    if (!out) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    for (i = 0; i < len; i++) {
        size_t n = H_str_html_write(s[i], out + w);

        if (n == 0u || n > need - w) {
            free(out);
            return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
        }
        w += n;
    }
    out[w] = 0;
    lua_pushlstring(L, (const char*)out, w);
    free(out);
    return 1;
}

int H_lua_str_url_encode(lua_State* L) {
    const char* text = NULL;
    const unsigned char* s = NULL;
    unsigned char* out = NULL;
    size_t len = 0;
    size_t i = 0;
    size_t need = 0;
    size_t w = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_str_require(L, &text, &len) != 0) {
        return 2;
    }
    s = (const unsigned char*)text;
    for (i = 0; i < len; i++) {
        unsigned char tmp[4] = {0};
        size_t n = H_str_url_encode_write(s[i], tmp);

        if (n == 0u || n > SIZE_MAX - need) {
            return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
        }
        need += n;
    }
    if (need == SIZE_MAX) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    out = malloc(need + 1u);
    if (!out) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    for (i = 0; i < len; i++) {
        size_t n = H_str_url_encode_write(s[i], out + w);

        if (n == 0u || n > need - w) {
            free(out);
            return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
        }
        w += n;
    }
    out[w] = 0;
    lua_pushlstring(L, (const char*)out, w);
    free(out);
    return 1;
}

int H_lua_str_url_decode(lua_State* L) {
    const char* text = NULL;
    const unsigned char* s = NULL;
    unsigned char* out = NULL;
    size_t len = 0;
    size_t i = 0;
    size_t w = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_str_require(L, &text, &len) != 0) {
        return 2;
    }
    s = (const unsigned char*)text;
    if (len == SIZE_MAX) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    out = malloc(len + 1u);
    if (!out) {
        return H_lua_str_fail(L, H_LUA_STR_ERR_NOMEM);
    }
    while (i < len) {
        unsigned char c = s[i];

        if (c == (unsigned char)'%') {
            int hi = 0;
            int lo = 0;

            if (len - i < 3u) {
                free(out);
                return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_URL);
            }
            hi = H_str_hex_value(s[i + 1u]);
            lo = H_str_hex_value(s[i + 2u]);
            if (hi < 0 || lo < 0) {
                free(out);
                return H_lua_str_fail(L, H_LUA_STR_ERR_BAD_URL);
            }
            out[w] = (unsigned char)((hi << 4) | lo);
            w++;
            i += 3u;
        } else {
            out[w] = c;
            w++;
            i++;
        }
    }
    out[w] = 0;
    lua_pushlstring(L, (const char*)out, w);
    free(out);
    return 1;
}

void H_lua_install_str(lua_State* L) {
    if (!L) {
        return;
    }
    lua_getglobal(L, "H");
    if (!lua_istable(L, -1)) {
        log_this(SR_SCRIPTING, "H_lua_install_str: H table missing",
                 LOG_LEVEL_ERROR, 0);
        lua_pop(L, 1);
        return;
    }
    lua_newtable(L);
    lua_pushcfunction(L, H_lua_str_trim);
    lua_setfield(L, -2, "trim");
    lua_pushcfunction(L, H_lua_str_lower_utf8);
    lua_setfield(L, -2, "lower_utf8");
    lua_pushcfunction(L, H_lua_str_upper_utf8);
    lua_setfield(L, -2, "upper_utf8");
    lua_pushcfunction(L, H_lua_str_fold_accents);
    lua_setfield(L, -2, "fold_accents");
    lua_pushcfunction(L, H_lua_str_html_escape);
    lua_setfield(L, -2, "html_escape");
    lua_pushcfunction(L, H_lua_str_url_encode);
    lua_setfield(L, -2, "url_encode");
    lua_pushcfunction(L, H_lua_str_url_decode);
    lua_setfield(L, -2, "url_decode");
    lua_setfield(L, -2, "str");
    lua_pop(L, 1);
}
