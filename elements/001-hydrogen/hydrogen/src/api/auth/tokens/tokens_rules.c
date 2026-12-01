/*
 * Personal access token checks that do not touch the database.
 */

#include <src/hydrogen.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tokens.h"

int access_token_lifetime_seconds(const char *lifetime) {
    if (!lifetime) return 0;
    if (strcmp(lifetime, "1d") == 0) return 86400;
    if (strcmp(lifetime, "30d") == 0) return 30 * 86400;
    if (strcmp(lifetime, "1y") == 0) return 365 * 86400;
    return 0;
}

bool access_token_name_ok(const char *name) {
    size_t n;
    size_t i;
    bool word = false;

    if (!name) return false;
    n = strlen(name);
    if (n < 1 || n > 64) return false;
    if (name[0] == ' ' || name[n - 1] == ' ') return false;

    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)name[i];
        if (isalnum(c) || c == '.' || c == '_' || c == '-') {
            word = true;
            continue;
        }
        if (c == ' ') continue;
        return false;
    }
    return word;
}

bool access_token_database_ok(const char *database) {
    size_t n;
    size_t i;

    if (!database) return false;
    n = strlen(database);
    if (n < 1 || n > 64) return false;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)database[i];
        if (isalnum(c) || c == '_' || c == '-') continue;
        return false;
    }
    return true;
}

const char *access_token_timezone(const char *tz) {
    size_t n;
    size_t i;

    if (!tz || tz[0] == '\0') return "UTC";
    n = strlen(tz);
    if (n > 64) return "UTC";
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)tz[i];
        if (isalnum(c) || c == '/' || c == '_' || c == '+' || c == '-') continue;
        return "UTC";
    }
    return tz;
}

bool access_token_body_ok(const char *body) {
    size_t i;

    if (!body || strlen(body) != ACCESS_TOKEN_BODY_LEN) return false;
    for (i = 0; i < ACCESS_TOKEN_BODY_LEN; i++) {
        unsigned char c = (unsigned char)body[i];
        if (isalnum(c) || c == '_' || c == '-') continue;
        return false;
    }
    return true;
}

char *access_token_format(const char *database, const char *body) {
    char *secret = NULL;

    if (!access_token_database_ok(database) || !access_token_body_ok(body)) return NULL;
    if (asprintf(&secret, "pat_%s_%s", database, body) < 0) return NULL;
    return secret;
}

bool access_token_split(const char *secret, char *database, size_t database_cap) {
    const char *rest;
    const char *body;
    size_t rest_len;
    size_t db_len;

    if (!secret || !database || database_cap < 2) return false;
    if (strncmp(secret, "pat_", 4) != 0) return false;
    rest = secret + 4;
    rest_len = strlen(rest);
    if (rest_len < 1 + 1 + ACCESS_TOKEN_BODY_LEN) return false;

    body = rest + rest_len - ACCESS_TOKEN_BODY_LEN;
    if (body[-1] != '_') return false;
    if (!access_token_body_ok(body)) return false;

    db_len = (size_t)(body - rest) - 1;
    if (db_len < 1 || db_len > 64 || db_len >= database_cap) return false;
    memcpy(database, rest, db_len);
    database[db_len] = '\0';
    return access_token_database_ok(database);
}

bool access_token_hint(const char *body, char *out, size_t out_cap) {
    if (!out || out_cap <= ACCESS_TOKEN_HINT_LEN || !access_token_body_ok(body)) return false;
    memcpy(out, body, ACCESS_TOKEN_HINT_LEN);
    out[ACCESS_TOKEN_HINT_LEN] = '\0';
    return true;
}

int access_token_parse_roles(const char *csv, int *ids, size_t cap, size_t *count) {
    size_t i = 0;

    if (!count || (!ids && cap > 0)) return 0;
    *count = 0;
    if (!csv || csv[0] == '\0') return 1;

    while (csv[i] != '\0') {
        int value = 0;
        int digits = 0;

        while (csv[i] == ' ') i++;
        if (csv[i] == '\0') break;
        if (csv[i] == ',') return 0;

        while (csv[i] >= '0' && csv[i] <= '9') {
            int digit = csv[i] - '0';
            if (value > (2147483647 - digit) / 10) return 0;
            value = value * 10 + digit;
            digits++;
            i++;
        }
        if (digits == 0 || value <= 0) return 0;
        while (csv[i] == ' ') i++;
        if (csv[i] == ',') {
            i++;
        } else if (csv[i] != '\0') {
            return 0;
        }
        if (*count >= cap) return 0;
        ids[*count] = value;
        (*count)++;
    }
    return 1;
}

void access_token_sort_roles(int *ids, size_t *count) {
    size_t i;
    size_t n;
    size_t w = 0;

    if (!ids || !count) return;
    n = *count;
    for (i = 1; i < n; i++) {
        int value = ids[i];
        size_t j = i;
        while (j > 0 && ids[j - 1] > value) {
            ids[j] = ids[j - 1];
            j--;
        }
        ids[j] = value;
    }
    for (i = 0; i < n; i++) {
        if (w > 0 && ids[w - 1] == ids[i]) continue;
        ids[w] = ids[i];
        w++;
    }
    *count = w;
}

int access_token_ceiling(const int *requested, size_t count, const char *held, char **out) {
    int chosen[ACCESS_TOKEN_ROLE_MAX];
    int have[ACCESS_TOKEN_ROLE_MAX];
    size_t have_count = 0;
    size_t n;
    size_t i;
    char buf[256];
    size_t used = 0;

    if (!out) return 0;
    *out = NULL;
    if (!requested || count == 0 || count > ACCESS_TOKEN_ROLE_MAX) return 0;

    for (i = 0; i < count; i++) {
        if (requested[i] <= 0) return 0;
        chosen[i] = requested[i];
    }
    n = count;
    access_token_sort_roles(chosen, &n);
    if (n == 0) return 0;

    if (!access_token_parse_roles(held, have, ACCESS_TOKEN_ROLE_MAX, &have_count)) return 0;
    access_token_sort_roles(have, &have_count);

    for (i = 0; i < n; i++) {
        size_t h;
        bool found = false;
        for (h = 0; h < have_count; h++) {
            if (have[h] == chosen[i]) {
                found = true;
                break;
            }
        }
        if (!found) return 0;
    }

    buf[0] = '\0';
    for (i = 0; i < n; i++) {
        char piece[16];
        int wrote = snprintf(piece, sizeof(piece), "%s%d", (used > 0) ? "," : "", chosen[i]);
        if (wrote < 0 || used + (size_t)wrote > 250) return 0;
        memcpy(buf + used, piece, (size_t)wrote);
        used += (size_t)wrote;
        buf[used] = '\0';
    }
    *out = strdup(buf);
    return *out ? 1 : -1;
}

char *access_token_intersect_roles(const char *ceiling, const char *held) {
    int left[ACCESS_TOKEN_ROLE_MAX];
    int right[ACCESS_TOKEN_ROLE_MAX];
    size_t left_count = 0;
    size_t right_count = 0;
    char buf[256];
    size_t used = 0;
    size_t i;

    if (!access_token_parse_roles(ceiling, left, ACCESS_TOKEN_ROLE_MAX, &left_count)) return strdup("");
    if (!access_token_parse_roles(held, right, ACCESS_TOKEN_ROLE_MAX, &right_count)) return strdup("");
    access_token_sort_roles(left, &left_count);
    access_token_sort_roles(right, &right_count);

    buf[0] = '\0';
    for (i = 0; i < left_count; i++) {
        size_t h;
        bool found = false;
        char piece[16];
        int wrote;

        for (h = 0; h < right_count; h++) {
            if (right[h] == left[i]) {
                found = true;
                break;
            }
        }
        if (!found) continue;
        wrote = snprintf(piece, sizeof(piece), "%s%d", (used > 0) ? "," : "", left[i]);
        if (wrote < 0 || used + (size_t)wrote >= sizeof(buf)) return NULL;
        memcpy(buf + used, piece, (size_t)wrote);
        used += (size_t)wrote;
        buf[used] = '\0';
    }
    return strdup(buf);
}

json_t *access_token_field(json_t *row, const char *name) {
    json_t *value;
    char upper[64];
    size_t n;
    size_t i;

    if (!row || !name) return NULL;
    value = json_object_get(row, name);
    if (value) return value;

    n = strlen(name);
    if (n == 0 || n >= sizeof(upper)) return NULL;
    for (i = 0; i < n; i++) upper[i] = (char)toupper((unsigned char)name[i]);
    upper[n] = '\0';
    return json_object_get(row, upper);
}
