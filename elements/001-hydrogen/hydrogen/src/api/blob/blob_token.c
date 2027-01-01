/*
 * Blob token, path, and role checks.
 *
 * Cell 0 signs store, id, byte_len, and expiry, one field per line.
 * A positive cell also signs the database and the cell.
 * The header value is the decimal expiry, a dot, and the base64url HMAC.
 */

#include <src/hydrogen.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/crypto.h>
#include <openssl/hmac.h>

#include <src/api/blob/blob_api.h>
#include <src/api/blob/blob_signed.h>
#include <src/utils/utils_crypto.h>

bool blob_api_whole_token(const char *list, const char *token) {
    size_t n;
    const char *p;

    if (!list || !token || token[0] == '\0') {
        return false;
    }
    n = strlen(token);
    p = list;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (strncmp(p, token, n) == 0) {
            char next = p[n];

            if (next == '\0' || next == ',' || next == ' ' || next == '\t') {
                return true;
            }
        }
        while (*p != '\0' && *p != ',') {
            p++;
        }
        if (*p == ',') {
            p++;
        }
    }
    return false;
}

bool blob_api_role_listed(const char *write_roles, const char *jwt_roles) {
    const char *p;

    if (!write_roles || !jwt_roles || jwt_roles[0] == '\0') {
        return false;
    }
    p = write_roles;
    while (*p != '\0') {
        char token[64];
        size_t n = 0;

        while (*p == ' ' || *p == '\t' || *p == ',') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        while (*p != '\0' && *p != ',' && *p != ' ' && *p != '\t') {
            if (n + 1 < sizeof(token)) {
                token[n] = *p;
                n++;
            } else {
                n = sizeof(token);
            }
            p++;
        }
        if (n > 0 && n < sizeof(token)) {
            token[n] = '\0';
            if (blob_api_whole_token(jwt_roles, token)) {
                return true;
            }
        }
    }
    return false;
}

bool blob_api_hex64(const char *text) {
    size_t i;

    if (!text) {
        return false;
    }
    for (i = 0; i < BLOB_ID_HEX_LEN; i++) {
        char c = text[i];

        if (c == '\0') {
            return false;
        }
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool blob_api_parse(const char *path, BlobApiRoute *out) {
    const char *name;
    const char *rest;
    size_t name_len;
    int wrote;

    if (out) {
        memset(out, 0, sizeof(*out));
    }
    if (!path || !out || strncmp(path, "blob/", 5) != 0) {
        return false;
    }
    name = path + 5;
    rest = strchr(name, '/');
    if (!rest || rest == name) {
        return false;
    }
    name_len = (size_t)(rest - name);
    if (name_len > BLOBS_NAME_MAX) {
        return false;
    }
    memcpy(out->store, name, name_len);
    out->store[name_len] = '\0';
    if (!blobs_store_name_ok(out->store)) {
        return false;
    }
    rest++;
    if (strcmp(rest, "probe") == 0) {
        out->kind = BLOB_API_PROBE;
        return true;
    }
    if (strcmp(rest, "reconcile") == 0) {
        out->kind = BLOB_API_RECONCILE;
        return true;
    }
    if (strcmp(rest, "usage") == 0) {
        out->kind = BLOB_API_USAGE;
        return true;
    }
    if (strlen(rest) == BLOB_ID_HEX_LEN && blob_api_hex64(rest)) {
        wrote = snprintf(out->id, sizeof(out->id), "%s%s", BLOB_ID_PREFIX, rest);
        if (wrote < 0 || (size_t)wrote >= sizeof(out->id) || !blob_id_ok(out->id)) {
            memset(out, 0, sizeof(*out));
            return false;
        }
        out->kind = BLOB_API_OBJECT;
        return true;
    }
    if (strlen(rest) == BLOB_ID_HEX_LEN + 5 && blob_api_hex64(rest) &&
        rest[BLOB_ID_HEX_LEN] == '/' && strcmp(rest + BLOB_ID_HEX_LEN + 1, "info") == 0) {
        wrote = snprintf(out->id, sizeof(out->id), "%s%.*s", BLOB_ID_PREFIX, BLOB_ID_HEX_LEN, rest);
        if (wrote < 0 || (size_t)wrote >= sizeof(out->id) || !blob_id_ok(out->id)) {
            memset(out, 0, sizeof(*out));
            return false;
        }
        out->kind = BLOB_API_INFO;
        return true;
    }
    memset(out, 0, sizeof(*out));
    return false;
}

bool blob_api_is_probe_path(const char *path) {
    BlobApiRoute route;

    return blob_api_parse(path, &route) && route.kind == BLOB_API_PROBE;
}

const char *blob_api_path_after_prefix(const char *url, const char *prefix) {
    size_t prefix_len;
    const char *path;

    if (!url || !prefix || prefix[0] == '\0') {
        return NULL;
    }
    prefix_len = strlen(prefix);
    if (prefix[prefix_len - 1] == '/') {
        prefix_len--;
    }
    if (prefix_len == 0 || strncmp(url, prefix, prefix_len) != 0) {
        return NULL;
    }
    if (url[prefix_len] != '\0' && url[prefix_len] != '/') {
        return NULL;
    }
    path = url + prefix_len;
    while (*path == '/') {
        path++;
    }
    return path;
}

bool blob_api_object_put_url(const char *url, const char *prefix) {
    BlobApiRoute route;
    const char *path;

    path = blob_api_path_after_prefix(url, prefix);
    return path != NULL && blob_api_parse(path, &route) && route.kind == BLOB_API_OBJECT;
}

bool blob_api_signed_put_url(const char *url, const char *prefix) {
    const char *path;

    path = blob_api_path_after_prefix(url, prefix);
    return path != NULL && blob_signed_is_upload_path(path);
}

bool blob_api_method_ok(BlobApiKind kind, const char *method) {
    if (!method) {
        return false;
    }
    if (kind == BLOB_API_PROBE || kind == BLOB_API_RECONCILE) {
        return strcmp(method, "POST") == 0;
    }
    if (kind == BLOB_API_INFO || kind == BLOB_API_USAGE) {
        return strcmp(method, "GET") == 0;
    }
    if (kind == BLOB_API_OBJECT) {
        return strcmp(method, "GET") == 0 || strcmp(method, "PUT") == 0;
    }
    return false;
}

bool blob_api_find_store(const BlobsConfig *blobs, const char *name, size_t *index) {
    size_t i;

    if (!blobs || !name || !index) {
        return false;
    }
    for (i = 0; i < blobs->StoreCount && i < BLOBS_MAX_STORES; i++) {
        const char *store_name = blobs->Stores[i].Name;

        if (store_name && strcmp(store_name, name) == 0) {
            *index = i;
            return true;
        }
    }
    return false;
}

bool blob_api_content_length(const char *text, long long *out) {
    char *end = NULL;
    long long n;

    if (!text || text[0] == '\0' || !out) {
        return false;
    }
    errno = 0;
    n = strtoll(text, &end, 10);
    if (errno != 0 || !end || *end != '\0' || n < 0) {
        return false;
    }
    *out = n;
    return true;
}

const char *blob_api_reason(unsigned int status) {
    switch (status) {
        case MHD_HTTP_BAD_REQUEST:
            return "bad request";
        case MHD_HTTP_UNAUTHORIZED:
            return "unauthorized";
        case MHD_HTTP_FORBIDDEN:
            return "forbidden";
        case MHD_HTTP_NOT_FOUND:
            return "not found";
        case MHD_HTTP_METHOD_NOT_ALLOWED:
            return "method";
        case MHD_HTTP_CONFLICT:
            return "conflict";
        case MHD_HTTP_CONTENT_TOO_LARGE:
            return "too large";
        case MHD_HTTP_INSUFFICIENT_STORAGE:
            return "insufficient storage";
        case MHD_HTTP_SERVICE_UNAVAILABLE:
            return "unavailable";
        default:
            return "error";
    }
}

bool blob_api_canonical(const char *store, const char *id, int byte_len,
                        time_t expires_at, char *out, size_t out_len) {
    int wrote;

    if (!store || store[0] == '\0' || !blob_id_ok(id) || byte_len < 1 ||
        expires_at <= 0 || !out || out_len == 0) {
        return false;
    }
    wrote = snprintf(out, out_len, "%s\n%s\n%d\n%lld",
                     store, id, byte_len, (long long)expires_at);
    return wrote > 0 && (size_t)wrote < out_len;
}

bool blob_api_canonical_for(const char *database, int32_t cell, const char *store,
                            const char *id, int byte_len, time_t expires_at,
                            char *out, size_t out_len) {
    int wrote;

    if (cell == 0) {
        return blob_api_canonical(store, id, byte_len, expires_at, out, out_len);
    }
    if (cell < 0 || !database || database[0] == '\0' || !store || store[0] == '\0' ||
        !blob_id_ok(id) || byte_len < 1 || expires_at <= 0 || !out || out_len == 0) {
        return false;
    }
    wrote = snprintf(out, out_len, "%s\n%d\n%s\n%s\n%d\n%lld",
                     database, (int)cell, store, id, byte_len, (long long)expires_at);
    return wrote > 0 && (size_t)wrote < out_len;
}

bool blob_api_token_sign_for(const char *database, int32_t cell, const char *secret,
                             const char *store, const char *id, int byte_len,
                             time_t expires_at, char *out, size_t out_len) {
    char message[1024];
    unsigned char mac[EVP_MAX_MD_SIZE];
    unsigned int mac_len = 0;
    char *encoded;
    int wrote;

    if (!out || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    if (!secret || secret[0] == '\0' || strlen(secret) > (size_t)INT_MAX ||
        !blob_api_canonical_for(database, cell, store, id, byte_len, expires_at,
                                message, sizeof(message))) {
        return false;
    }
    if (HMAC(EVP_sha256(), secret, (int)strlen(secret),
             (const unsigned char *)message, strlen(message), mac, &mac_len) == NULL ||
        mac_len != 32) {
        explicit_bzero(message, sizeof(message));
        explicit_bzero(mac, sizeof(mac));
        return false;
    }
    encoded = utils_base64url_encode(mac, mac_len);
    explicit_bzero(message, sizeof(message));
    explicit_bzero(mac, sizeof(mac));
    if (!encoded) {
        return false;
    }
    wrote = snprintf(out, out_len, "%lld.%s", (long long)expires_at, encoded);
    explicit_bzero(encoded, strlen(encoded));
    free(encoded);
    if (wrote < 1 || (size_t)wrote >= out_len) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool blob_api_token_sign(const char *secret, const char *store, const char *id,
                         int byte_len, time_t expires_at, char *out, size_t out_len) {
    return blob_api_token_sign_for(NULL, 0, secret, store, id, byte_len,
                                   expires_at, out, out_len);
}

bool blob_api_token_accept_for(const char *database, int32_t cell, const char *secret,
                               const char *store, const char *id, int byte_len,
                               const char *token, time_t now) {
    const char *dot;
    char digits[32];
    char rendered[32];
    char expect[BLOB_API_TOKEN_MAX];
    char *end = NULL;
    long long expires;
    size_t expect_len;
    size_t token_len;
    bool match;
    int wrote;

    if (!token || now <= 0) {
        return false;
    }
    dot = strchr(token, '.');
    if (!dot || dot == token || strchr(dot + 1, '.') != NULL) {
        return false;
    }
    if ((size_t)(dot - token) >= sizeof(digits)) {
        return false;
    }
    memcpy(digits, token, (size_t)(dot - token));
    digits[dot - token] = '\0';
    errno = 0;
    expires = strtoll(digits, &end, 10);
    if (errno != 0 || !end || *end != '\0' || expires <= 0) {
        return false;
    }
    wrote = snprintf(rendered, sizeof(rendered), "%lld", expires);
    if (wrote < 1 || strcmp(rendered, digits) != 0) {
        return false;
    }
    if (!blob_api_token_sign_for(database, cell, secret, store, id, byte_len,
                                 (time_t)expires, expect, sizeof(expect))) {
        explicit_bzero(expect, sizeof(expect));
        return false;
    }
    expect_len = strlen(expect);
    token_len = strlen(token);
    if (expect_len != token_len || expect_len == 0) {
        explicit_bzero(expect, sizeof(expect));
        return false;
    }
    match = CRYPTO_memcmp(expect, token, expect_len) == 0;
    explicit_bzero(expect, sizeof(expect));
    if (!match || now >= (time_t)expires) {
        return false;
    }
    return true;
}

bool blob_api_token_accept(const char *secret, const char *store, const char *id,
                           int byte_len, const char *token, time_t now) {
    return blob_api_token_accept_for(NULL, 0, secret, store, id, byte_len, token, now);
}

bool blob_api_read_probe(const unsigned char *body, size_t len,
                         char *id, size_t id_len, int *byte_len) {
    json_error_t error;
    json_t *root;
    json_t *hash;
    json_t *size;
    const char *text;

    if (!id || id_len == 0 || !byte_len) {
        return false;
    }
    id[0] = '\0';
    *byte_len = 0;
    if (!body || len == 0 || len > 65536) {
        return false;
    }
    root = json_loadb((const char *)body, len, 0, &error);
    if (!json_is_object(root)) {
        json_decref(root);
        return false;
    }
    hash = json_object_get(root, "hash");
    size = json_object_get(root, "byte_len");
    text = json_is_string(hash) ? json_string_value(hash) : NULL;
    if (!blob_copy_text(id, id_len, text) || !blob_id_ok(id) ||
        !blob_json_int(size, byte_len) || *byte_len < 1) {
        json_decref(root);
        id[0] = '\0';
        *byte_len = 0;
        return false;
    }
    json_decref(root);
    return true;
}
