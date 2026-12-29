/*
 * IANA zone lookup for H.time.format_tz.
 *
 * Names are relative paths under /usr/share/zoneinfo. The offset is
 * the one in effect at the epoch, from the TZif transitions. After
 * the last transition the POSIX TZ string at the end of a version 2
 * file is used. A missing or unreadable file is UTC. setenv and
 * tzset are not called.
 */

#include <src/hydrogen.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/stat.h>

#include "scripting_api_internal.h"

static const char H_TIME_ZONEINFO_ROOT[] = "/usr/share/zoneinfo";

void H_time_zone_set_utc(long* gmtoff, int* isdst, char* abbr, size_t abbr_cap) {
    if (gmtoff) {
        *gmtoff = 0L;
    }
    if (isdst) {
        *isdst = 0;
    }
    if (abbr && abbr_cap > 0u) {
        snprintf(abbr, abbr_cap, "UTC");
    }
}

bool H_time_name_ok(const char* name, size_t len) {
    size_t i = 0;
    size_t start = 0;

    if (!name || len == 0u || len > H_LUA_TIME_ZONE_NAME_MAX) {
        return false;
    }
    for (i = 0; i <= len; i++) {
        char c = (i == len) ? '/' : name[i];
        if (c == '/') {
            size_t n = i - start;
            if (n == 0u) {
                return false;
            }
            if (n == 1u && name[start] == '.') {
                return false;
            }
            if (n == 2u && name[start] == '.' && name[start + 1u] == '.') {
                return false;
            }
            start = i + 1u;
        } else if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                     (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                     c == '+')) {
            return false;
        }
    }
    return true;
}

bool H_time_path_inside(const char* resolved) {
    static const char prefix[] = "/usr/share/zoneinfo/";
    size_t n = sizeof prefix - 1u;

    if (!resolved || strncmp(resolved, prefix, n) != 0 || resolved[n] == '\0') {
        return false;
    }
    return true;
}

bool H_time_read_all(int fd, unsigned char* buf, size_t len) {
    size_t off = 0;

    if (fd < 0 || !buf) {
        return false;
    }
    while (off < len) {
        ssize_t got = read(fd, buf + off, len - off);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (got == 0) {
            return false;
        }
        off += (size_t)got;
    }
    return true;
}

int32_t H_time_be_i32(const unsigned char* p) {
    uint32_t u = 0;
    int32_t s = 0;

    if (!p) {
        return 0;
    }
    u = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
        ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    memcpy(&s, &u, sizeof s);
    return s;
}

int64_t H_time_be_i64(const unsigned char* p) {
    uint64_t u = 0;
    int64_t s = 0;
    int i = 0;

    if (!p) {
        return 0;
    }
    for (i = 0; i < 8; i++) {
        u = (u << 8) | (uint64_t)p[i];
    }
    memcpy(&s, &u, sizeof s);
    return s;
}

bool H_time_copy_abbr(const unsigned char* chars, uint32_t charcnt,
                      uint32_t index, char* abbr, size_t abbr_cap) {
    size_t n = 0;

    if (!chars || !abbr || abbr_cap < 2u || index >= charcnt) {
        return false;
    }
    while (index + (uint32_t)n < charcnt && chars[index + (uint32_t)n] != 0) {
        if (n + 1u >= abbr_cap) {
            return false;
        }
        abbr[n] = (char)chars[index + (uint32_t)n];
        n++;
    }
    if (index + (uint32_t)n >= charcnt || n == 0u) {
        return false;
    }
    abbr[n] = '\0';
    return true;
}

bool H_time_section(const unsigned char* data, size_t len, size_t base,
                    int wide, HTimeSection* out) {
    size_t ci = 0;
    uint32_t counts[6];

    if (!data || !out) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (base > len || 44u > len - base) {
        return false;
    }
    for (ci = 0; ci < 6u; ci++) {
        const unsigned char* cp = data + base + 20u + ci * 4u;
        counts[ci] = ((uint32_t)cp[0] << 24) | ((uint32_t)cp[1] << 16) |
                     ((uint32_t)cp[2] << 8) | (uint32_t)cp[3];
    }
    out->utcnt = counts[0];
    out->stdcnt = counts[1];
    out->leapcnt = counts[2];
    out->timecnt = counts[3];
    out->typecnt = counts[4];
    out->charcnt = counts[5];
    if (out->timecnt > 2000u || out->typecnt == 0u || out->typecnt > 256u ||
        out->charcnt > 512u || out->leapcnt > 64u || out->stdcnt > 256u ||
        out->utcnt > 256u) {
        return false;
    }
    out->data_off = base + 44u;
    out->span = (size_t)out->timecnt * (wide ? 8u : 4u);
    out->span += (size_t)out->timecnt;
    out->span += (size_t)out->typecnt * 6u;
    out->span += (size_t)out->charcnt;
    out->span += (size_t)out->leapcnt * (wide ? 12u : 8u);
    out->span += (size_t)out->stdcnt;
    out->span += (size_t)out->utcnt;
    if (len - out->data_off < out->span) {
        return false;
    }
    return true;
}

const char* H_time_posix_name(const char* p, const char* end,
                              char* out, size_t cap) {
    size_t n = 0;

    if (!p || !end || !out || cap < 2u || p >= end) {
        return NULL;
    }
    if (*p == '<') {
        p++;
        while (p < end && *p != '>') {
            if (n + 1u >= cap) {
                return NULL;
            }
            out[n] = *p;
            n++;
            p++;
        }
        if (p >= end || *p != '>' || n == 0u) {
            return NULL;
        }
        p++;
    } else {
        while (p < end &&
               ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))) {
            if (n + 1u >= cap) {
                return NULL;
            }
            out[n] = *p;
            n++;
            p++;
        }
        if (n < 3u) {
            return NULL;
        }
    }
    out[n] = '\0';
    return p;
}

const char* H_time_posix_west(const char* p, const char* end, long* west) {
    int sign = 1;
    int hh = 0;
    int mm = 0;
    int ss = 0;

    if (!p || !end || !west || p >= end) {
        return NULL;
    }
    if (*p == '+') {
        p++;
    } else if (*p == '-') {
        sign = -1;
        p++;
    }
    if (p >= end || *p < '0' || *p > '9') {
        return NULL;
    }
    while (p < end && *p >= '0' && *p <= '9') {
        hh = hh * 10 + (*p - '0');
        if (hh > 24) {
            return NULL;
        }
        p++;
    }
    if (p < end && *p == ':') {
        p++;
        if (p + 1u >= end || p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9') {
            return NULL;
        }
        mm = (p[0] - '0') * 10 + (p[1] - '0');
        p += 2;
        if (mm > 59) {
            return NULL;
        }
        if (p < end && *p == ':') {
            p++;
            if (p + 1u >= end || p[0] < '0' || p[0] > '9' ||
                p[1] < '0' || p[1] > '9') {
                return NULL;
            }
            ss = (p[0] - '0') * 10 + (p[1] - '0');
            p += 2;
            if (ss > 59) {
                return NULL;
            }
        }
    }
    *west = (long)sign * ((long)hh * 3600L + (long)mm * 60L + (long)ss);
    return p;
}

const char* H_time_posix_int(const char* p, const char* end, int* out) {
    int value = 0;

    if (!p || !end || !out || p >= end || *p < '0' || *p > '9') {
        return NULL;
    }
    while (p < end && *p >= '0' && *p <= '9') {
        value = value * 10 + (*p - '0');
        if (value > 365) {
            return NULL;
        }
        p++;
    }
    *out = value;
    return p;
}

const char* H_time_posix_rule(const char* p, const char* end, HTimeRule* rule) {
    int sec = 7200;

    if (!p || !end || !rule || p >= end) {
        return NULL;
    }
    memset(rule, 0, sizeof *rule);
    if (*p == 'J') {
        rule->kind = 'J';
        p++;
        p = H_time_posix_int(p, end, &rule->a);
        if (!p || rule->a < 1 || rule->a > 365) {
            return NULL;
        }
    } else if (*p == 'M') {
        rule->kind = 'M';
        p++;
        p = H_time_posix_int(p, end, &rule->a);
        if (!p || p >= end || *p != '.' || rule->a < 1 || rule->a > 12) {
            return NULL;
        }
        p++;
        p = H_time_posix_int(p, end, &rule->b);
        if (!p || p >= end || *p != '.' || rule->b < 1 || rule->b > 5) {
            return NULL;
        }
        p++;
        p = H_time_posix_int(p, end, &rule->c);
        if (!p || rule->c > 6) {
            return NULL;
        }
    } else if (*p >= '0' && *p <= '9') {
        rule->kind = 'D';
        p = H_time_posix_int(p, end, &rule->a);
        if (!p || rule->a > 365) {
            return NULL;
        }
    } else {
        return NULL;
    }
    if (p < end && *p == '/') {
        int sign = 1;
        int hh = 0;
        int mm = 0;
        int ss = 0;

        p++;
        if (p < end && *p == '+') {
            p++;
        } else if (p < end && *p == '-') {
            sign = -1;
            p++;
        }
        p = H_time_posix_int(p, end, &hh);
        if (!p || hh > 167) {
            return NULL;
        }
        if (p < end && *p == ':') {
            p++;
            if (p + 1u >= end || p[0] < '0' || p[0] > '9' ||
                p[1] < '0' || p[1] > '9') {
                return NULL;
            }
            mm = (p[0] - '0') * 10 + (p[1] - '0');
            p += 2;
            if (mm > 59) {
                return NULL;
            }
            if (p < end && *p == ':') {
                p++;
                if (p + 1u >= end || p[0] < '0' || p[0] > '9' ||
                    p[1] < '0' || p[1] > '9') {
                    return NULL;
                }
                ss = (p[0] - '0') * 10 + (p[1] - '0');
                p += 2;
                if (ss > 59) {
                    return NULL;
                }
            }
        }
        sec = sign * (hh * 3600 + mm * 60 + ss);
    }
    rule->sec = sec;
    return p;
}

bool H_time_posix_rule_epoch(int year, const HTimeRule* rule, long gmtoff_east,
                             int64_t* out) {
    int yday = 0;
    struct tm when;
    struct tm back;
    time_t probe;
    time_t midnight;
    int64_t utc = 0;

    if (!rule || !out) {
        return false;
    }
    if (rule->kind == 'J') {
        if (rule->a < 1 || rule->a > 365) {
            return false;
        }
        yday = rule->a;
        if (H_time_is_leap(year) && yday >= 60) {
            yday++;
        }
    } else if (rule->kind == 'D') {
        if (rule->a < 0 || rule->a > 365) {
            return false;
        }
        yday = rule->a + 1;
    } else if (rule->kind == 'M') {
        int dim = 0;
        int wday = 0;
        int day = 0;
        if (rule->a < 1 || rule->a > 12 || rule->b < 1 || rule->b > 5 ||
            rule->c < 0 || rule->c > 6) {
            return false;
        }
        dim = H_time_days_in_month(year, rule->a);
        if (dim <= 0) {
            return false;
        }
        memset(&when, 0, sizeof when);
        when.tm_year = year - 1900;
        when.tm_mon = rule->a - 1;
        when.tm_mday = 1;
        when.tm_isdst = 0;
        probe = timegm(&when);
        if (gmtime_r(&probe, &back) == NULL || back.tm_year != year - 1900 ||
            back.tm_mon != rule->a - 1 || back.tm_mday != 1) {
            return false;
        }
        wday = back.tm_wday;
        day = 1 + (rule->c - wday + 7) % 7;
        if (rule->b == 5) {
            while (day + 7 <= dim) {
                day += 7;
            }
        } else {
            day += (rule->b - 1) * 7;
            if (day > dim) {
                return false;
            }
        }
        memset(&when, 0, sizeof when);
        when.tm_year = year - 1900;
        when.tm_mon = rule->a - 1;
        when.tm_mday = day;
        when.tm_isdst = 0;
        probe = timegm(&when);
        if (gmtime_r(&probe, &back) == NULL || back.tm_year != year - 1900 ||
            back.tm_mon != rule->a - 1 || back.tm_mday != day) {
            return false;
        }
        yday = back.tm_yday + 1;
    } else {
        return false;
    }
    if (yday < 1) {
        return false;
    }
    memset(&when, 0, sizeof when);
    when.tm_year = year - 1900;
    when.tm_mon = 0;
    when.tm_mday = yday;
    when.tm_isdst = 0;
    midnight = timegm(&when);
    if (gmtime_r(&midnight, &back) == NULL || back.tm_year != year - 1900) {
        return false;
    }
    if ((rule->sec > 0 && (int64_t)midnight > INT64_MAX - (int64_t)rule->sec) ||
        (rule->sec < 0 && (int64_t)midnight < INT64_MIN - (int64_t)rule->sec)) {
        return false;
    }
    utc = (int64_t)midnight + (int64_t)rule->sec;
    if ((gmtoff_east > 0 && utc < INT64_MIN + (int64_t)gmtoff_east) ||
        (gmtoff_east < 0 && utc > INT64_MAX + (int64_t)gmtoff_east)) {
        return false;
    }
    utc -= (int64_t)gmtoff_east;
    *out = utc;
    return true;
}

bool H_time_posix_offset(const char* tz, int64_t epoch, long* gmtoff, int* isdst,
                         char* abbr, size_t abbr_cap) {
    const char* p = NULL;
    const char* end = NULL;
    char std_name[16];
    char dst_name[16];

    std_name[0] = '\0';
    dst_name[0] = '\0';
    long std_west = 0;
    long std_east = 0;
    long dst_east = 0;
    HTimeRule start_rule;
    HTimeRule end_rule;
    int use_dst = 0;
    struct tm tm_now;
    time_t epoch_tt;
    int64_t start_at = 0;
    int64_t end_at = 0;
    const char* picked = NULL;

    if (!tz || !gmtoff || !isdst || !abbr || abbr_cap < 2u) {
        return false;
    }
    end = tz + strlen(tz);
    p = H_time_posix_name(tz, end, std_name, sizeof std_name);
    if (!p) {
        return false;
    }
    p = H_time_posix_west(p, end, &std_west);
    if (!p) {
        return false;
    }
    std_east = -std_west;
    dst_east = std_east;
    if (p != end) {
        p = H_time_posix_name(p, end, dst_name, sizeof dst_name);
        if (!p) {
            return false;
        }
        if (p < end && (*p == '+' || *p == '-' || (*p >= '0' && *p <= '9'))) {
            long dst_west = 0;
            p = H_time_posix_west(p, end, &dst_west);
            if (!p) {
                return false;
            }
            dst_east = -dst_west;
        } else {
            dst_east = std_east + 3600L;
        }
        if (p != end) {
            if (*p != ',') {
                return false;
            }
            p++;
            p = H_time_posix_rule(p, end, &start_rule);
            if (!p || p >= end || *p != ',') {
                return false;
            }
            p++;
            p = H_time_posix_rule(p, end, &end_rule);
            if (!p || p != end) {
                return false;
            }
            epoch_tt = (time_t)epoch;
            if ((int64_t)epoch_tt != epoch || gmtime_r(&epoch_tt, &tm_now) == NULL) {
                return false;
            }
            if (!H_time_posix_rule_epoch(tm_now.tm_year + 1900, &start_rule,
                                         std_east, &start_at) ||
                !H_time_posix_rule_epoch(tm_now.tm_year + 1900, &end_rule,
                                         dst_east, &end_at)) {
                return false;
            }
            if (start_at < end_at) {
                use_dst = (epoch >= start_at && epoch < end_at) ? 1 : 0;
            } else {
                use_dst = (epoch >= start_at || epoch < end_at) ? 1 : 0;
            }
        }
    }
    picked = use_dst ? dst_name : std_name;
    if (strlen(picked) + 1u > abbr_cap) {
        return false;
    }
    memcpy(abbr, picked, strlen(picked) + 1u);
    *gmtoff = use_dst ? dst_east : std_east;
    *isdst = use_dst;
    return true;
}

bool H_time_posix_at(const unsigned char* data, size_t len, size_t pos,
                     int64_t epoch, long* gmtoff, int* isdst,
                     char* abbr, size_t abbr_cap) {
    size_t end = 0;
    char tzbuf[128];

    if (!data || pos >= len || data[pos] != '\n') {
        return false;
    }
    end = pos + 1u;
    while (end < len && data[end] != '\n' && end - pos < sizeof tzbuf) {
        end++;
    }
    if (end >= len || data[end] != '\n' || end <= pos + 1u) {
        return false;
    }
    memcpy(tzbuf, data + pos + 1u, end - (pos + 1u));
    tzbuf[end - (pos + 1u)] = '\0';
    return H_time_posix_offset(tzbuf, epoch, gmtoff, isdst, abbr, abbr_cap);
}

int H_time_tzif_lookup(const unsigned char* data, size_t len, int64_t epoch,
                       long* gmtoff, int* isdst, char* abbr, size_t abbr_cap) {
    size_t base = 0;
    int wide = 0;
    HTimeSection sec;
    const unsigned char* times = NULL;
    const unsigned char* indices = NULL;
    const unsigned char* types = NULL;
    const unsigned char* chars = NULL;
    size_t step = 4u;
    int use_posix = 0;
    size_t type_index = 0;
    const unsigned char* rec = NULL;
    int32_t off = 0;

    if (!gmtoff || !isdst || !abbr || abbr_cap < 4u) {
        return H_TIME_ZONE_BAD;
    }
    H_time_zone_set_utc(gmtoff, isdst, abbr, abbr_cap);
    if (!data || len < 44u || memcmp(data, "TZif", 4) != 0) {
        return H_TIME_ZONE_FALLBACK;
    }
    if (data[4] == '2' || data[4] == '3' || data[4] == '4') {
        HTimeSection first;
        if (!H_time_section(data, len, 0u, 0, &first)) {
            return H_TIME_ZONE_FALLBACK;
        }
        base = first.data_off + first.span;
        if (base + 4u > len || memcmp(data + base, "TZif", 4) != 0) {
            return H_TIME_ZONE_FALLBACK;
        }
        wide = 1;
    } else if (data[4] != '\0' && data[4] != '1') {
        return H_TIME_ZONE_FALLBACK;
    }
    if (!H_time_section(data, len, base, wide, &sec)) {
        return H_TIME_ZONE_FALLBACK;
    }
    step = wide ? 8u : 4u;
    times = data + sec.data_off;
    indices = times + (size_t)sec.timecnt * step;
    types = indices + sec.timecnt;
    chars = types + (size_t)sec.typecnt * 6u;
    if (sec.timecnt == 0u) {
        use_posix = 1;
    } else {
        const unsigned char* last_p = times + ((size_t)sec.timecnt - 1u) * step;
        int64_t last = wide ? H_time_be_i64(last_p) : (int64_t)H_time_be_i32(last_p);
        if (epoch > last) {
            use_posix = 1;
        }
    }
    if (use_posix &&
        H_time_posix_at(data, len, sec.data_off + sec.span, epoch,
                        gmtoff, isdst, abbr, abbr_cap)) {
        return H_TIME_ZONE_FOUND;
    }
    if (sec.timecnt > 0u) {
        size_t lo = 0;
        size_t hi = sec.timecnt;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2u;
            const unsigned char* mp = times + mid * step;
            int64_t at = wide ? H_time_be_i64(mp) : (int64_t)H_time_be_i32(mp);
            if (at <= epoch) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        if (lo > 0u) {
            type_index = indices[lo - 1u];
            if (type_index >= (size_t)sec.typecnt) {
                H_time_zone_set_utc(gmtoff, isdst, abbr, abbr_cap);
                return H_TIME_ZONE_FALLBACK;
            }
        }
    }
    rec = types + type_index * 6u;
    off = H_time_be_i32(rec);
    if (!H_time_copy_abbr(chars, sec.charcnt, rec[5], abbr, abbr_cap)) {
        H_time_zone_set_utc(gmtoff, isdst, abbr, abbr_cap);
        return H_TIME_ZONE_FALLBACK;
    }
    *gmtoff = (long)off;
    *isdst = rec[4] ? 1 : 0;
    return H_TIME_ZONE_FOUND;
}

int H_time_zone_resolve(const char* name, size_t len, int64_t epoch,
                        long* gmtoff, int* isdst, char* abbr, size_t abbr_cap) {
    char path[96];
    int nw = 0;
    char* resolved = NULL;
    int fd = -1;
    struct stat st;
    unsigned char* buf = NULL;
    int rc = H_TIME_ZONE_FALLBACK;

    if (!gmtoff || !isdst || !abbr || abbr_cap < 4u) {
        return H_TIME_ZONE_BAD;
    }
    H_time_zone_set_utc(gmtoff, isdst, abbr, abbr_cap);
    if (!H_time_name_ok(name, len)) {
        return H_TIME_ZONE_BAD;
    }
    nw = snprintf(path, sizeof path, "%s/%.*s", H_TIME_ZONEINFO_ROOT, (int)len, name);
    if (nw < 0 || (size_t)nw >= sizeof path) {
        return H_TIME_ZONE_BAD;
    }
    errno = 0;
    resolved = realpath(path, NULL);
    if (!resolved) {
        if (errno == ENOMEM) {
            return H_TIME_ZONE_NOMEM;
        }
        return H_TIME_ZONE_FALLBACK;
    }
    if (!H_time_path_inside(resolved)) {
        free(resolved);
        return H_TIME_ZONE_FALLBACK;
    }
    fd = open(resolved, O_RDONLY | O_CLOEXEC);
    free(resolved);
    if (fd < 0) {
        return H_TIME_ZONE_FALLBACK;
    }
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
        st.st_size < 44 || st.st_size > 65536) {
        close(fd);
        return H_TIME_ZONE_FALLBACK;
    }
    buf = malloc((size_t)st.st_size);
    if (!buf) {
        close(fd);
        return H_TIME_ZONE_NOMEM;
    }
    if (!H_time_read_all(fd, buf, (size_t)st.st_size)) {
        free(buf);
        close(fd);
        return H_TIME_ZONE_FALLBACK;
    }
    close(fd);
    rc = H_time_tzif_lookup(buf, (size_t)st.st_size, epoch, gmtoff, isdst,
                            abbr, abbr_cap);
    free(buf);
    return rc;
}
