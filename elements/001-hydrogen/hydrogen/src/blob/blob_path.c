/*
 * Blob paths.
 *
 * Object files live at <Root>/sha256/ab/cd/<60 hex>. A positive cell
 * inserts <cell>/ in front of sha256, tmp, and quarantine. Cell 0 keeps
 * the legacy layout. The unlock file stays beside the store root.
 * The root itself is not created. A missing cell directory is a valid
 * path. A symlink, or a non-directory, at the cell or its sha256, tmp,
 * or quarantine slot is refused.
 */

#include <src/hydrogen.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <openssl/sha.h>

#include <src/blob/blob.h>

bool blob_id_ok(const char *id) {
    if (!id || strncmp(id, BLOB_ID_PREFIX, sizeof(BLOB_ID_PREFIX) - 1) != 0) {
        return false;
    }
    if (strlen(id) != BLOB_ID_TEXT_LEN) {
        return false;
    }
    for (size_t i = sizeof(BLOB_ID_PREFIX) - 1; i < BLOB_ID_TEXT_LEN; i++) {
        char c = id[i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool blob_uuid_ok(const char *uuid) {
    size_t n;

    if (!uuid) {
        return false;
    }
    n = strlen(uuid);
    if (n < 1 || n > 36) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = uuid[i];
        bool hex = (c >= '0' && c <= '9') ||
                   (c >= 'a' && c <= 'f') ||
                   (c >= 'A' && c <= 'F');

        if (!hex && c != '-') {
            return false;
        }
    }
    return true;
}

bool blob_join(char *buf, size_t buflen, const char *root, const char *rel) {
    size_t rlen;
    int n;

    if (!buf || buflen == 0 || !root || root[0] != '/' || !rel ||
        rel[0] == '\0' || rel[0] == '/') {
        return false;
    }
    rlen = strlen(root);
    if (rlen > (size_t)INT_MAX) {
        return false;
    }
    while (rlen > 1 && root[rlen - 1] == '/') {
        rlen--;
    }
    if (rlen == 1) {
        n = snprintf(buf, buflen, "/%s", rel);
    } else {
        n = snprintf(buf, buflen, "%.*s/%s", (int)rlen, root, rel);
    }
    return n > 0 && (size_t)n < buflen;
}

bool blob_cell_name(int32_t cell, char *buf, size_t buflen) {
    int n;

    if (!buf || buflen == 0 || cell <= 0) {
        return false;
    }
    n = snprintf(buf, buflen, "%d", (int)cell);
    return n > 0 && (size_t)n < buflen;
}

bool blob_cell_dirname_ok(const char *name, int32_t *out) {
    char rendered[16];
    char *end = NULL;
    long long value;
    size_t n;

    if (!name || name[0] < '1' || name[0] > '9') {
        return false;
    }
    n = strlen(name);
    if (n > 10) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (name[i] < '0' || name[i] > '9') {
            return false;
        }
    }
    errno = 0;
    value = strtoll(name, &end, 10);
    if (errno != 0 || !end || *end != '\0') {
        return false;
    }
    if (value < 1 || value > (long long)INT32_MAX) {
        return false;
    }
    if (!blob_cell_name((int32_t)value, rendered, sizeof(rendered))) {
        return false;
    }
    if (strcmp(rendered, name) != 0) {
        return false;
    }
    if (out) {
        *out = (int32_t)value;
    }
    return true;
}

bool blob_dir_slot_ok(const char *path) {
    struct stat st;

    if (!path) {
        return false;
    }
    if (lstat(path, &st) != 0) {
        return errno == ENOENT;
    }
    if (S_ISLNK(st.st_mode)) {
        return false;
    }
    return S_ISDIR(st.st_mode);
}

bool blob_cell_root(const char *root, int32_t cell, char *buf, size_t buflen) {
    char name[16];
    char child[PATH_MAX];
    struct stat st;
    const char *slots[] = {"sha256", "tmp", "quarantine"};

    if (!blob_cell_name(cell, name, sizeof(name))) {
        return false;
    }
    if (!blob_join(buf, buflen, root, name)) {
        return false;
    }
    if (!blob_dir_slot_ok(buf)) {
        return false;
    }
    if (lstat(buf, &st) != 0) {
        return errno == ENOENT;
    }
    for (size_t i = 0; i < 3; i++) {
        if (!blob_join(child, sizeof(child), buf, slots[i]) ||
            !blob_dir_slot_ok(child)) {
            return false;
        }
    }
    return true;
}

bool blob_path_under_cell(const char *root, int32_t cell, const char *rel,
                          char *buf, size_t buflen) {
    char base[PATH_MAX];
    const char *use = root;

    if (cell < 0) {
        return false;
    }
    if (cell > 0) {
        if (!blob_cell_root(root, cell, base, sizeof(base))) {
            return false;
        }
        use = base;
    }
    return blob_join(buf, buflen, use, rel);
}

bool blob_cell_object_path(const char *root, int32_t cell, const char *id,
                           char *buf, size_t buflen) {
    char rel[80];
    const char *hex;
    int n;

    if (!blob_id_ok(id)) {
        return false;
    }
    hex = id + (sizeof(BLOB_ID_PREFIX) - 1);
    n = snprintf(rel, sizeof(rel), "sha256/%c%c/%c%c/%s",
                 hex[0], hex[1], hex[2], hex[3], hex + 4);
    if (n < 0 || (size_t)n >= sizeof(rel)) {
        return false;
    }
    return blob_path_under_cell(root, cell, rel, buf, buflen);
}

bool blob_object_path(const char *root, const char *id, char *buf, size_t buflen) {
    return blob_cell_object_path(root, 0, id, buf, buflen);
}

bool blob_cell_temp_path(const char *root, int32_t cell, const char *uuid,
                         char *buf, size_t buflen) {
    char rel[64];
    int n;

    if (!blob_uuid_ok(uuid)) {
        return false;
    }
    n = snprintf(rel, sizeof(rel), "tmp/%s.part", uuid);
    if (n < 0 || (size_t)n >= sizeof(rel)) {
        return false;
    }
    return blob_path_under_cell(root, cell, rel, buf, buflen);
}

bool blob_temp_path(const char *root, const char *uuid, char *buf, size_t buflen) {
    return blob_cell_temp_path(root, 0, uuid, buf, buflen);
}

bool blob_cell_quarantine_path(const char *root, int32_t cell, const char *uuid,
                               char *buf, size_t buflen) {
    char rel[64];
    int n;

    if (!blob_uuid_ok(uuid)) {
        return false;
    }
    n = snprintf(rel, sizeof(rel), "quarantine/%s", uuid);
    if (n < 0 || (size_t)n >= sizeof(rel)) {
        return false;
    }
    return blob_path_under_cell(root, cell, rel, buf, buflen);
}

bool blob_quarantine_path(const char *root, const char *uuid, char *buf, size_t buflen) {
    return blob_cell_quarantine_path(root, 0, uuid, buf, buflen);
}

bool blob_unlock_path(const char *root, char *buf, size_t buflen) {
    return blob_join(buf, buflen, root, BLOB_UNLOCK_NAME);
}

bool blob_id_format(const unsigned char digest[SHA256_DIGEST_LENGTH],
                    char *id, size_t id_len) {
    size_t off;

    if (!digest || !id || id_len < BLOB_ID_TEXT_LEN + 1) {
        return false;
    }
    memcpy(id, BLOB_ID_PREFIX, sizeof(BLOB_ID_PREFIX) - 1);
    off = sizeof(BLOB_ID_PREFIX) - 1;
    for (size_t i = 0; i < SHA256_DIGEST_LENGTH; i++) {
        int n = snprintf(id + off, id_len - off, "%02x", digest[i]);

        if (n != 2) {
            return false;
        }
        off += 2;
    }
    id[BLOB_ID_TEXT_LEN] = '\0';
    return blob_id_ok(id);
}

bool blob_plaintext_id(const unsigned char *plain, size_t plain_len,
                       char *id, size_t id_len) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    const unsigned char *data = plain ? plain : (const unsigned char *)"";
    bool ok;

    if (!id || id_len < BLOB_ID_TEXT_LEN + 1) {
        return false;
    }
    if (plain_len > 0 && !plain) {
        return false;
    }
    if (plain_len > (size_t)BLOBS_MAX_BYTES_CEILING) {
        return false;
    }
    if (SHA256(data, plain_len, hash) == NULL) {
        return false;
    }
    ok = blob_id_format(hash, id, id_len);
    explicit_bzero(hash, sizeof(hash));
    return ok;
}
