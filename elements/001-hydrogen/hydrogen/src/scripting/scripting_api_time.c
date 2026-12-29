/*
 * Lua host API for H.time.parse_iso, H.time.format_utc, and
 * H.time.format_tz.
 *
 * parse_iso returns whole UTC seconds. A date alone is midnight UTC.
 * T requires Z or a numeric offset. A space may omit the zone.
 * A fraction is truncated. format_utc and format_tz pass the format
 * to strftime. The epoch is an integral Lua number. The format is at
 * most 8192 bytes and the result at most 4096. format_tz reads
 * /usr/share/zoneinfo and does not change the process TZ.
 */

#include <src/hydrogen.h>

#include <stdint.h>
#include <string.h>

#include <lua.h>

#include "scripting_api.h"
#include "scripting_api_internal.h"

static const int H_TIME_MONTH_DAYS[] = {
    0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
};

int H_lua_time_fail(lua_State* L, const char* err) {
    if (!L) {
        return 0;
    }
    lua_pushnil(L);
    lua_pushstring(L, err != NULL ? err : H_LUA_TIME_ERR_BAD_ISO);
    return 2;
}

int H_lua_time_epoch_at(lua_State* L, int idx, int64_t* epoch) {
    int ok = 0;
    lua_Integer value = 0;

    if (!L || !epoch) {
        return -1;
    }
    if (lua_type(L, idx) != LUA_TNUMBER) {
        H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_EPOCH);
        return -1;
    }
    value = lua_tointegerx(L, idx, &ok);
    if (!ok) {
        H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_EPOCH);
        return -1;
    }
    *epoch = (int64_t)value;
    return 0;
}

int H_lua_time_format_text(lua_State* L, int idx, const char** fmt, size_t* len) {
    const char* text = NULL;
    size_t n = 0;

    if (!L || !fmt || !len) {
        return -1;
    }
    if (lua_type(L, idx) != LUA_TSTRING) {
        H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_FORMAT);
        return -1;
    }
    text = lua_tolstring(L, idx, &n);
    if (!text || n > H_LUA_TIME_FORMAT_SRC_MAX || memchr(text, '\0', n) != NULL) {
        H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_FORMAT);
        return -1;
    }
    *fmt = text;
    *len = n;
    return 0;
}

bool H_time_is_leap(int year) {
    if (year % 4 != 0) {
        return false;
    }
    if (year % 100 != 0) {
        return true;
    }
    return (year % 400) == 0;
}

int H_time_days_in_month(int year, int month) {
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && H_time_is_leap(year)) {
        return 29;
    }
    return H_TIME_MONTH_DAYS[month];
}

bool H_time_take_char(const char* text, size_t len, size_t* index, char expect) {
    if (!text || !index || *index >= len || text[*index] != expect) {
        return false;
    }
    *index += 1u;
    return true;
}

bool H_time_take_digits(const char* text, size_t len, size_t* index,
                        int width, int* out) {
    size_t i = 0;
    int value = 0;
    int k = 0;

    if (!text || !index || !out || width <= 0) {
        return false;
    }
    if (*index + (size_t)width > len) {
        return false;
    }
    i = *index;
    for (k = 0; k < width; k++) {
        char c = text[i + (size_t)k];
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + (c - '0');
    }
    *index = i + (size_t)width;
    *out = value;
    return true;
}

bool H_time_parse_zone(const char* text, size_t len, size_t* index,
                       int* offset_east) {
    size_t i = 0;
    int sign = 1;
    int hh = 0;
    int mm = 0;

    if (!text || !index || !offset_east || *index >= len) {
        return false;
    }
    i = *index;
    if (text[i] == 'Z' || text[i] == 'z') {
        *index = i + 1u;
        *offset_east = 0;
        return true;
    }
    if (text[i] != '+' && text[i] != '-') {
        return false;
    }
    sign = (text[i] == '+') ? 1 : -1;
    i++;
    if (!H_time_take_digits(text, len, &i, 2, &hh) || hh > 23) {
        return false;
    }
    if (i < len && text[i] == ':') {
        i++;
        if (!H_time_take_digits(text, len, &i, 2, &mm) || mm > 59) {
            return false;
        }
    } else if (i + 2u == len) {
        if (!H_time_take_digits(text, len, &i, 2, &mm) || mm > 59) {
            return false;
        }
    } else if (i != len) {
        return false;
    }
    *index = i;
    *offset_east = sign * (hh * 3600 + mm * 60);
    return true;
}

bool H_time_utc_from_fields(int year, int month, int day, int hour, int minute,
                            int second, int offset_east, int64_t* epoch) {
    struct tm fields;
    struct tm back;
    time_t utc;
    int64_t utc64 = 0;
    int64_t off64 = 0;
    time_t check;

    if (!epoch) {
        return false;
    }
    if (day < 1 || day > H_time_days_in_month(year, month)) {
        return false;
    }
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
        second < 0 || second > 59) {
        return false;
    }
    memset(&fields, 0, sizeof fields);
    fields.tm_year = year - 1900;
    fields.tm_mon = month - 1;
    fields.tm_mday = day;
    fields.tm_hour = hour;
    fields.tm_min = minute;
    fields.tm_sec = second;
    fields.tm_isdst = 0;
    utc = timegm(&fields);
    if (gmtime_r(&utc, &back) == NULL) {
        return false;
    }
    if (back.tm_year != year - 1900 || back.tm_mon != month - 1 ||
        back.tm_mday != day || back.tm_hour != hour ||
        back.tm_min != minute || back.tm_sec != second) {
        return false;
    }
    utc64 = (int64_t)utc;
    off64 = (int64_t)offset_east;
    if ((off64 > 0 && utc64 < INT64_MIN + off64) ||
        (off64 < 0 && utc64 > INT64_MAX + off64)) {
        return false;
    }
    utc64 -= off64;
    check = (time_t)utc64;
    if ((int64_t)check != utc64 || gmtime_r(&check, &back) == NULL) {
        return false;
    }
    *epoch = utc64;
    return true;
}

bool H_time_parse_text(const char* text, size_t len, int64_t* epoch) {
    size_t i = 0;
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int offset = 0;
    char sep = 0;

    if (!text || !epoch || len == 0u) {
        return false;
    }
    if (!H_time_take_digits(text, len, &i, 4, &year) ||
        !H_time_take_char(text, len, &i, '-') ||
        !H_time_take_digits(text, len, &i, 2, &month) ||
        !H_time_take_char(text, len, &i, '-') ||
        !H_time_take_digits(text, len, &i, 2, &day)) {
        return false;
    }
    if (i == len) {
        return H_time_utc_from_fields(year, month, day, 0, 0, 0, 0, epoch);
    }
    sep = text[i];
    if (sep != 'T' && sep != 't' && sep != ' ') {
        return false;
    }
    i++;
    if (!H_time_take_digits(text, len, &i, 2, &hour) ||
        !H_time_take_char(text, len, &i, ':') ||
        !H_time_take_digits(text, len, &i, 2, &minute) ||
        !H_time_take_char(text, len, &i, ':') ||
        !H_time_take_digits(text, len, &i, 2, &second)) {
        return false;
    }
    if (i < len && text[i] == '.') {
        size_t start = 0;
        i++;
        start = i;
        while (i < len && text[i] >= '0' && text[i] <= '9') {
            i++;
            if (i - start > 9u) {
                return false;
            }
        }
        if (i == start) {
            return false;
        }
    }
    if (i == len) {
        if (sep != ' ') {
            return false;
        }
    } else if (!H_time_parse_zone(text, len, &i, &offset) || i != len) {
        return false;
    }
    return H_time_utc_from_fields(year, month, day, hour, minute, second,
                                  offset, epoch);
}

int H_lua_time_push_format(lua_State* L, int64_t epoch, long gmtoff, int isdst,
                           const char* zone, const char* fmt, size_t fmt_len) {
    struct tm tm_buf;
    time_t wall;
    int64_t sum = 0;
    char out[H_LUA_TIME_FORMAT_MAX + 1u];
    size_t n = 0;

    if (!L) {
        return 0;
    }
    if (!zone || !fmt) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_FORMAT);
    }
    if (fmt_len == 0u) {
        lua_pushlstring(L, "", 0u);
        return 1;
    }
    if ((gmtoff > 0 && epoch > INT64_MAX - (int64_t)gmtoff) ||
        (gmtoff < 0 && epoch < INT64_MIN - (int64_t)gmtoff)) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_EPOCH);
    }
    sum = epoch + (int64_t)gmtoff;
    wall = (time_t)sum;
    if ((int64_t)wall != sum || gmtime_r(&wall, &tm_buf) == NULL) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_EPOCH);
    }
    tm_buf.tm_gmtoff = gmtoff;
    tm_buf.tm_isdst = isdst;
    tm_buf.tm_zone = zone;
    /* fmt is the caller's strftime pattern, checked for length and NULs above. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
    n = strftime(out, sizeof out, fmt, &tm_buf);
#pragma GCC diagnostic pop
    if (n == 0u) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_FORMAT);
    }
    lua_pushlstring(L, out, n);
    return 1;
}

int H_lua_time_parse_iso(lua_State* L) {
    const char* text = NULL;
    size_t len = 0;
    int64_t epoch = 0;

    if (!L) {
        return 0;
    }
    if (lua_type(L, 1) != LUA_TSTRING) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_STRING);
    }
    text = lua_tolstring(L, 1, &len);
    if (!text || !H_time_parse_text(text, len, &epoch)) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_ISO);
    }
    lua_pushinteger(L, (lua_Integer)epoch);
    return 1;
}

int H_lua_time_format_utc(lua_State* L) {
    int64_t epoch = 0;
    const char* fmt = NULL;
    size_t fmt_len = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_time_epoch_at(L, 1, &epoch) != 0) {
        return 2;
    }
    if (H_lua_time_format_text(L, 2, &fmt, &fmt_len) != 0) {
        return 2;
    }
    return H_lua_time_push_format(L, epoch, 0L, 0, "UTC", fmt, fmt_len);
}

int H_lua_time_format_tz(lua_State* L) {
    int64_t epoch = 0;
    const char* name = NULL;
    size_t name_len = 0;
    const char* fmt = NULL;
    size_t fmt_len = 0;
    long gmtoff = 0;
    int isdst = 0;
    char abbr[16];
    int rc = 0;

    if (!L) {
        return 0;
    }
    if (H_lua_time_epoch_at(L, 1, &epoch) != 0) {
        return 2;
    }
    if (lua_type(L, 2) != LUA_TSTRING) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_TIMEZONE);
    }
    name = lua_tolstring(L, 2, &name_len);
    if (!name) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_TIMEZONE);
    }
    rc = H_time_zone_resolve(name, name_len, epoch, &gmtoff, &isdst,
                             abbr, sizeof abbr);
    if (rc == H_TIME_ZONE_BAD) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_BAD_TIMEZONE);
    }
    if (rc == H_TIME_ZONE_NOMEM) {
        return H_lua_time_fail(L, H_LUA_TIME_ERR_NOMEM);
    }
    if (H_lua_time_format_text(L, 3, &fmt, &fmt_len) != 0) {
        return 2;
    }
    return H_lua_time_push_format(L, epoch, gmtoff, isdst, abbr, fmt, fmt_len);
}

void H_lua_install_time(lua_State* L) {
    if (!L) {
        return;
    }
    lua_getglobal(L, "H");
    if (!lua_istable(L, -1)) {
        log_this(SR_SCRIPTING, "H_lua_install_time: H table missing",
                 LOG_LEVEL_ERROR, 0);
        lua_pop(L, 1);
        return;
    }
    lua_newtable(L);
    lua_pushcfunction(L, H_lua_time_parse_iso);
    lua_setfield(L, -2, "parse_iso");
    lua_pushcfunction(L, H_lua_time_format_utc);
    lua_setfield(L, -2, "format_utc");
    lua_pushcfunction(L, H_lua_time_format_tz);
    lua_setfield(L, -2, "format_tz");
    lua_setfield(L, -2, "time");
    lua_pop(L, 1);
}
