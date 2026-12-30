/*
 * Blob put, probe, and get.
 *
 * Put hashes the body as the bytes arrive and stops at MaxBytes.
 * The plaintext stays in a heap buffer. It is not written to tmp,
 * because a crash would leave those bytes on disk. blob_publish
 * encrypts the buffer, links the ciphertext, and only then inserts
 * the row.
 * A failed insert leaves the file in place. Probe verifies the tag
 * before it tells the caller to skip, and a writer inserts on a hit.
 * Get returns plaintext only when this database has the row and the
 * tag verifies. A bad tag on get is not quarantined: get has no
 * replacement bytes, and deleting the file would drop the only copy.
 * Reconcile lists this database's rows, stats each file, and decrypts
 * only when the length is byte_len plus the overhead. It does not
 * rename, unlink, or quarantine.
 * The token fields are not signed here. HTTP signing is src/api/blob/.
 */

#include <src/hydrogen.h>

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>

#include <openssl/evp.h>

#include <src/blob/blob.h>

static int g_blob_inflight[BLOBS_MAX_STORES];
static pthread_mutex_t g_blob_slots = PTHREAD_MUTEX_INITIALIZER;
static blob_inflight_hook_fn g_blob_hook;
static void *g_blob_hook_user;
static blob_free_space_fn g_blob_free_space;

bool blob_copy_text(char *dst, size_t dst_len, const char *src) {
    size_t n;

    if (!dst || dst_len == 0) {
        return false;
    }
    dst[0] = '\0';
    if (!src) {
        return false;
    }
    n = strlen(src);
    if (n >= dst_len) {
        return false;
    }
    memcpy(dst, src, n + 1);
    return true;
}

const char *blob_sniff_content_type(const unsigned char *plain, size_t plain_len) {
    size_t limit;
    bool text = true;

    if (!plain || plain_len == 0) {
        return "application/octet-stream";
    }
    if (plain_len >= 5 && memcmp(plain, "%PDF-", 5) == 0) {
        return "application/pdf";
    }
    if (plain_len >= 8 && memcmp(plain, "\x89PNG\r\n\x1a\n", 8) == 0) {
        return "image/png";
    }
    if (plain_len >= 3 && plain[0] == 0xFF && plain[1] == 0xD8 && plain[2] == 0xFF) {
        return "image/jpeg";
    }
    if (plain_len >= 6 &&
        (memcmp(plain, "GIF87a", 6) == 0 || memcmp(plain, "GIF89a", 6) == 0)) {
        return "image/gif";
    }
    if (plain_len >= 4 && memcmp(plain, "PK\x03\x04", 4) == 0) {
        return "application/zip";
    }
    limit = plain_len < 512 ? plain_len : 512;
    for (size_t i = 0; i < limit; i++) {
        unsigned char c = plain[i];

        if (c == '\t' || c == '\n' || c == '\r') {
            continue;
        }
        if (c < 0x20 || c > 0x7E) {
            text = false;
            break;
        }
    }
    if (text) {
        return "text/plain";
    }
    return "application/octet-stream";
}

BlobStatus blob_accept_body(const BlobReader *body, int max_bytes,
                            unsigned char **out, size_t *out_len,
                            char id[BLOB_ID_TEXT_LEN + 1]) {
    unsigned char *buf = NULL;
    unsigned char chunk[4096];
    unsigned char hash[EVP_MAX_MD_SIZE];
    EVP_MD_CTX *ctx;
    size_t len = 0;
    size_t cap = 0;
    unsigned int hlen = 0;
    BlobStatus status = BLOB_STATUS_ERROR;

    if (out) {
        *out = NULL;
    }
    if (out_len) {
        *out_len = 0;
    }
    if (id) {
        id[0] = '\0';
    }
    if (!body || !body->read || !out || !out_len || !id ||
        max_bytes < 1 || max_bytes > BLOBS_MAX_BYTES_CEILING) {
        return BLOB_STATUS_ERROR;
    }
    ctx = EVP_MD_CTX_new();
    if (!ctx || EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1) {
        EVP_MD_CTX_free(ctx);
        return BLOB_STATUS_ERROR;
    }
    for (;;) {
        size_t room = (size_t)max_bytes - len;
        size_t ask = sizeof(chunk);
        ssize_t n;

        if (room == 0) {
            n = body->read(body->user, chunk, 1);
            if (n < 0) {
                status = BLOB_STATUS_ERROR;
            } else if (n > 0) {
                status = BLOB_STATUS_TOO_LARGE;
            } else {
                status = BLOB_STATUS_OK;
            }
            break;
        }
        if (ask > room) {
            ask = room;
        }
        n = body->read(body->user, chunk, ask);
        if (n < 0 || (size_t)n > ask) {
            status = BLOB_STATUS_ERROR;
            break;
        }
        if (n == 0) {
            status = len == 0 ? BLOB_STATUS_ERROR : BLOB_STATUS_OK;
            break;
        }
        if (EVP_DigestUpdate(ctx, chunk, (size_t)n) != 1) {
            status = BLOB_STATUS_ERROR;
            break;
        }
        if (len + (size_t)n > cap) {
            size_t next = cap == 0 ? 4096 : cap * 2;
            unsigned char *grown;

            if (next < len + (size_t)n) {
                next = len + (size_t)n;
            }
            if (next > (size_t)max_bytes) {
                next = (size_t)max_bytes;
            }
            grown = realloc(buf, next);
            if (!grown) {
                status = BLOB_STATUS_ERROR;
                break;
            }
            buf = grown;
            cap = next;
        }
        memcpy(buf + len, chunk, (size_t)n);
        len += (size_t)n;
    }
    if (status == BLOB_STATUS_OK &&
        (EVP_DigestFinal_ex(ctx, hash, &hlen) != 1 || hlen != SHA256_DIGEST_LENGTH ||
         !blob_id_format(hash, id, BLOB_ID_TEXT_LEN + 1))) {
        status = BLOB_STATUS_ERROR;
    }
    EVP_MD_CTX_free(ctx);
    explicit_bzero(chunk, sizeof(chunk));
    explicit_bzero(hash, sizeof(hash));
    if (status != BLOB_STATUS_OK) {
        if (buf && len > 0) {
            explicit_bzero(buf, len);
        }
        free(buf);
        id[0] = '\0';
        return status;
    }
    *out = buf;
    *out_len = len;
    return BLOB_STATUS_OK;
}

int64_t blob_free_space(const char *root) {
    struct statvfs st;

    if (!root || root[0] == '\0' || statvfs(root, &st) != 0) {
        return -1;
    }
    if (st.f_frsize == 0) {
        return 0;
    }
    if ((uint64_t)st.f_bavail > (uint64_t)INT64_MAX / (uint64_t)st.f_frsize) {
        return INT64_MAX;
    }
    return (int64_t)st.f_frsize * (int64_t)st.f_bavail;
}

void blob_set_free_space_fn(blob_free_space_fn fn) {
    g_blob_free_space = fn;
}

void blob_set_inflight_hook(blob_inflight_hook_fn hook, void *user) {
    pthread_mutex_lock(&g_blob_slots);
    g_blob_hook = hook;
    g_blob_hook_user = user;
    pthread_mutex_unlock(&g_blob_slots);
}

bool blob_inflight_acquire(size_t index, int max_concurrent) {
    bool ok = false;

    if (index >= BLOBS_MAX_STORES || max_concurrent < 1) {
        return false;
    }
    pthread_mutex_lock(&g_blob_slots);
    if (g_blob_inflight[index] < max_concurrent) {
        g_blob_inflight[index]++;
        ok = true;
    }
    pthread_mutex_unlock(&g_blob_slots);
    return ok;
}

void blob_inflight_release(size_t index) {
    if (index >= BLOBS_MAX_STORES) {
        return;
    }
    pthread_mutex_lock(&g_blob_slots);
    if (g_blob_inflight[index] > 0) {
        g_blob_inflight[index]--;
    }
    pthread_mutex_unlock(&g_blob_slots);
}

void blob_inflight_note(size_t index) {
    blob_inflight_hook_fn hook;
    void *user;

    pthread_mutex_lock(&g_blob_slots);
    hook = g_blob_hook;
    user = g_blob_hook_user;
    pthread_mutex_unlock(&g_blob_slots);
    if (hook) {
        hook(index, user);
    }
}

void blob_result_free(BlobResult *result) {
    if (!result) {
        return;
    }
    if (result->plain && result->plain_len > 0) {
        explicit_bzero(result->plain, result->plain_len);
    }
    free(result->plain);
    result->plain = NULL;
    result->plain_len = 0;
}

json_t *blob_json_field(const json_t *object, const char *name) {
    void *iter;

    if (!json_is_object(object) || !name) {
        return NULL;
    }
    iter = json_object_iter((json_t *)object);
    while (iter) {
        const char *key = json_object_iter_key(iter);

        if (key && strcasecmp(key, name) == 0) {
            return json_object_iter_value(iter);
        }
        iter = json_object_iter_next((json_t *)object, iter);
    }
    return NULL;
}

bool blob_json_int(const json_t *value, int *out) {
    if (!value || !out) {
        return false;
    }
    if (json_is_integer(value)) {
        json_int_t n = json_integer_value(value);

        if (n < 0 || n > INT_MAX) {
            return false;
        }
        *out = (int)n;
        return true;
    }
    if (json_is_string(value)) {
        const char *text = json_string_value(value);
        char *end = NULL;
        long n;

        if (!text || text[0] < '0' || text[0] > '9') {
            return false;
        }
        errno = 0;
        n = strtol(text, &end, 10);
        if (errno != 0 || !end || *end != '\0' || n < 0 || n > INT_MAX) {
            return false;
        }
        *out = (int)n;
        return true;
    }
    return false;
}

BlobStatus blob_check_space(const BlobStoreConfig *store) {
    blob_free_space_fn fn;
    int64_t avail;

    if (!store || store->MinFreeBytes <= 0) {
        return BLOB_STATUS_OK;
    }
    fn = g_blob_free_space ? g_blob_free_space : blob_free_space;
    avail = fn(store->Root);
    if (avail < 0) {
        return BLOB_STATUS_ERROR;
    }
    if (avail < (int64_t)store->MinFreeBytes) {
        return BLOB_STATUS_LOW_SPACE;
    }
    return BLOB_STATUS_OK;
}

BlobStatus blob_register_row(const char *database, const char *id, int byte_len,
                             const char *content_type, bool *created) {
    return blob_register_scoped(database, NULL, 0, id, byte_len, content_type, created);
}

BlobStatus blob_load_plain(const BlobStoreConfig *store, const char *id, int byte_len,
                           unsigned char **out, size_t *out_len) {
    char path[PATH_MAX];
    unsigned char *cipher = NULL;
    unsigned char *plain = NULL;
    size_t got = 0;
    size_t expect;

    if (out) {
        *out = NULL;
    }
    if (out_len) {
        *out_len = 0;
    }
    if (!store || !store->KeySet || !blob_id_ok(id) || byte_len < 1 ||
        byte_len > BLOBS_MAX_BYTES_CEILING) {
        return BLOB_STATUS_ERROR;
    }
    expect = (size_t)byte_len + BLOB_OVERHEAD;
    if (!blob_object_path(store->Root, id, path, sizeof(path)) ||
        !blob_read_exact(path, expect, &cipher)) {
        return BLOB_STATUS_ERROR;
    }
    plain = malloc((size_t)byte_len);
    if (!plain) {
        free(cipher);
        return BLOB_STATUS_ERROR;
    }
    if (!blob_decrypt(store->Key, cipher, expect, plain, (size_t)byte_len, &got) ||
        got != (size_t)byte_len) {
        explicit_bzero(plain, (size_t)byte_len);
        free(plain);
        free(cipher);
        return BLOB_STATUS_ERROR;
    }
    free(cipher);
    if (out && out_len) {
        *out = plain;
        *out_len = got;
        return BLOB_STATUS_OK;
    }
    explicit_bzero(plain, (size_t)byte_len);
    free(plain);
    return BLOB_STATUS_ERROR;
}

BlobRowKind blob_take_row(const json_t *data, char *id, size_t id_len,
                          int *byte_len, char *content_type, size_t type_len) {
    json_t *row;
    json_t *id_value;
    json_t *len_value;
    json_t *type_value;
    const char *id_text;
    const char *type_text;

    if (id && id_len > 0) {
        id[0] = '\0';
    }
    if (content_type && type_len > 0) {
        content_type[0] = '\0';
    }
    if (byte_len) {
        *byte_len = 0;
    }
    if (!data || json_is_null(data)) {
        return BLOB_ROW_NONE;
    }
    if (!json_is_array(data)) {
        return BLOB_ROW_BAD;
    }
    if (json_array_size(data) == 0) {
        return BLOB_ROW_NONE;
    }
    row = json_array_get(data, 0);
    id_value = blob_json_field(row, "id");
    len_value = blob_json_field(row, "byte_len");
    type_value = blob_json_field(row, "content_type");
    if (!json_is_string(id_value) || !json_is_string(type_value) ||
        !id || !byte_len || !content_type) {
        return BLOB_ROW_BAD;
    }
    id_text = json_string_value(id_value);
    type_text = json_string_value(type_value);
    if (!blob_copy_text(id, id_len, id_text) || !blob_id_ok(id) ||
        !blob_json_int(len_value, byte_len) || *byte_len < 1 ||
        !blob_copy_text(content_type, type_len, type_text) || type_text[0] == '\0') {
        return BLOB_ROW_BAD;
    }
    return BLOB_ROW_OK;
}

bool blob_copy_created_at(const json_t *data, char *dst, size_t dst_len) {
    json_t *row;
    json_t *value;
    char text[BLOB_CREATED_AT_MAX + 1];
    int wrote;

    if (!dst || dst_len == 0) {
        return false;
    }
    dst[0] = '\0';
    if (!json_is_array(data) || json_array_size(data) == 0) {
        return false;
    }
    row = json_array_get(data, 0);
    value = blob_json_field(row, "created_at");
    if (json_is_string(value)) {
        return blob_copy_text(dst, dst_len, json_string_value(value));
    }
    if (!json_is_integer(value)) {
        return false;
    }
    wrote = snprintf(text, sizeof(text), "%lld", (long long)json_integer_value(value));
    if (wrote < 1 || (size_t)wrote >= sizeof(text)) {
        return false;
    }
    return blob_copy_text(dst, dst_len, text);
}

BlobStatus blob_require_open(size_t index, const BlobStoreConfig *store) {
    if (!store || !store->Root || store->Root[0] != '/') {
        return BLOB_STATUS_ERROR;
    }
    if (!blob_store_is_ready(index) || !store->KeySet) {
        return BLOB_STATUS_DOWN;
    }
    return BLOB_STATUS_OK;
}

void blob_result_bind(BlobResult *out, const BlobStoreConfig *store, const char *id,
                      int byte_len, const char *content_type, bool created) {
    if (!out) {
        return;
    }
    blob_copy_text(out->id, sizeof(out->id), id);
    blob_copy_text(out->content_type, sizeof(out->content_type), content_type);
    blob_copy_text(out->store, sizeof(out->store), store ? store->Name : NULL);
    out->byte_len = byte_len;
    out->created = created;
}

void blob_mark_absent(BlobResult *out, const BlobStoreConfig *store, const char *id,
                      int byte_len) {
    time_t now;

    if (!out || !store) {
        return;
    }
    out->status = BLOB_STATUS_NOT_FOUND;
    blob_copy_text(out->id, sizeof(out->id), id);
    blob_copy_text(out->store, sizeof(out->store), store->Name);
    out->byte_len = byte_len;
    if (byte_len < store->ProbeMinBytes) {
        return;
    }
    now = time(NULL);
    if (now < 0) {
        return;
    }
    out->has_token = true;
    out->expires_at = now + BLOB_TOKEN_TTL_SEC;
}

BlobStatus blob_put_in(size_t store_index, const BlobStoreConfig *store,
                       const char *database, const char *expected_id,
                       const BlobReader *body, BlobResult *out, int32_t cell) {
    unsigned char *plain = NULL;
    size_t plain_len = 0;
    char id[BLOB_ID_TEXT_LEN + 1];
    char cell_root[PATH_MAX];
    char owner[UUID_STR_LEN];
    BlobStoreConfig view;
    const BlobStoreConfig *io = store;
    bool created = false;
    bool held = false;
    BlobStatus status;

    if (!out) {
        return BLOB_STATUS_ERROR;
    }
    memset(out, 0, sizeof(*out));
    id[0] = '\0';
    status = blob_require_open(store_index, store);
    if (status != BLOB_STATUS_OK) {
        out->status = status;
        return status;
    }
    if (!database || database[0] == '\0' || !body || !body->read ||
        store->MaxBytes < 1 || store->MaxBytes > BLOBS_MAX_BYTES_CEILING ||
        (expected_id && !blob_id_ok(expected_id))) {
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    if (!blob_inflight_acquire(store_index, store->MaxConcurrent)) {
        out->status = BLOB_STATUS_BUSY;
        return BLOB_STATUS_BUSY;
    }
    blob_inflight_note(store_index);
    status = blob_check_space(store);
    if (status == BLOB_STATUS_OK) {
        status = blob_accept_body(body, store->MaxBytes, &plain, &plain_len, id);
    }
    if (status == BLOB_STATUS_OK && expected_id && strcmp(expected_id, id) != 0) {
        log_this(SR_BLOB, "Blobs store \"%s\" id does not match the plaintext",
                 LOG_LEVEL_ERROR, 1, blob_store_label(store));
        status = BLOB_STATUS_ERROR;
    }
    if (status == BLOB_STATUS_OK &&
        (plain_len > (size_t)INT_MAX || plain_len > (size_t)store->MaxBytes)) {
        status = BLOB_STATUS_TOO_LARGE;
    }
    if (status == BLOB_STATUS_OK && cell > 0) {
        status = blob_cell_guard(store, database, cell, id, plain, plain_len,
                                 owner, sizeof(owner), &held);
    }
    if (status == BLOB_STATUS_OK &&
        !blob_cell_mount(store, cell, true, cell_root, sizeof(cell_root), &view, &io)) {
        status = BLOB_STATUS_ERROR;
    }
    if (status == BLOB_STATUS_OK) {
        const char *content_type = blob_sniff_content_type(plain, plain_len);
        BlobPublishStatus published = blob_publish(io, id, plain, plain_len);
        if (published == BLOB_PUBLISH_CONFLICT) {
            status = BLOB_STATUS_CONFLICT;
        } else if (published != BLOB_PUBLISH_STORED && published != BLOB_PUBLISH_PRESENT) {
            status = BLOB_STATUS_ERROR;
        } else {
            status = cell > 0
                ? blob_register_scoped(database, store->Name, cell, id, (int)plain_len,
                                       content_type, &created)
                : blob_register_row(database, id, (int)plain_len, content_type, &created);
            blob_result_bind(out, store, id, (int)plain_len, content_type, created);
            if (status != BLOB_STATUS_OK) {
                out->created = false;
            }
        }
    }
    if (plain && plain_len > 0) {
        explicit_bzero(plain, plain_len);
    }
    free(plain);
    if (held) {
        blob_cell_lock_release(database, cell, owner);
    }
    blob_inflight_release(store_index);
    out->status = status;
    return status;
}

BlobStatus blob_put(size_t store_index, const BlobStoreConfig *store,
                    const char *database, const char *expected_id,
                    const BlobReader *body, BlobResult *out) {
    return blob_put_in(store_index, store, database, expected_id, body, out, 0);
}

BlobStatus blob_probe_in(size_t store_index, const BlobStoreConfig *store,
                         const char *database, const char *id, int byte_len,
                         bool writer, BlobResult *out, int32_t cell) {
    char path[PATH_MAX];
    char cell_root[PATH_MAX];
    BlobStoreConfig view;
    const BlobStoreConfig *io = store;
    struct stat st;
    unsigned char *plain = NULL;
    size_t plain_len = 0;
    bool created = false;
    BlobStatus status;

    if (!out) {
        return BLOB_STATUS_ERROR;
    }
    memset(out, 0, sizeof(*out));
    status = blob_require_open(store_index, store);
    if (status != BLOB_STATUS_OK) {
        out->status = status;
        return status;
    }
    if (!blob_id_ok(id) || byte_len < 1) {
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    if (byte_len > store->MaxBytes || byte_len > BLOBS_MAX_BYTES_CEILING) {
        out->status = BLOB_STATUS_TOO_LARGE;
        return BLOB_STATUS_TOO_LARGE;
    }
    if (!blob_inflight_acquire(store_index, store->MaxConcurrent)) {
        out->status = BLOB_STATUS_BUSY;
        return BLOB_STATUS_BUSY;
    }
    blob_inflight_note(store_index);
    if (!blob_cell_mount(store, cell, false, cell_root, sizeof(cell_root), &view, &io) ||
        !blob_object_path(io->Root, id, path, sizeof(path))) {
        status = BLOB_STATUS_ERROR;
    } else {
        if (lstat(path, &st) != 0) {
            status = errno == ENOENT ? BLOB_STATUS_NOT_FOUND : BLOB_STATUS_ERROR;
        } else if (!S_ISREG(st.st_mode)) {
            status = blob_quarantine_move(io, path) ? BLOB_STATUS_NOT_FOUND : BLOB_STATUS_ERROR;
        } else if (st.st_size != (off_t)byte_len + (off_t)BLOB_OVERHEAD) {
            status = BLOB_STATUS_CONFLICT;
        } else if (blob_load_plain(io, id, byte_len, &plain, &plain_len) != BLOB_STATUS_OK) {
            status = blob_quarantine_move(io, path) ? BLOB_STATUS_NOT_FOUND : BLOB_STATUS_ERROR;
        } else {
            const char *content_type = blob_sniff_content_type(plain, plain_len);

            if (writer) {
                status = blob_cell_register_writer(database, store->Name, cell, id,
                                                   byte_len, content_type, &created);
            } else {
                status = BLOB_STATUS_OK;
            }
            if (status == BLOB_STATUS_OK) {
                blob_result_bind(out, store, id, byte_len, content_type, created);
            }
        }
    }
    if (plain && plain_len > 0) {
        explicit_bzero(plain, plain_len);
    }
    free(plain);
    if (status == BLOB_STATUS_NOT_FOUND) {
        blob_mark_absent(out, store, id, byte_len);
        status = BLOB_STATUS_NOT_FOUND;
    }
    blob_inflight_release(store_index);
    out->status = status;
    return status;
}

BlobStatus blob_probe(size_t store_index, const BlobStoreConfig *store,
                      const char *database, const char *id, int byte_len,
                      bool writer, BlobResult *out) {
    return blob_probe_in(store_index, store, database, id, byte_len, writer, out, 0);
}

BlobStatus blob_get_in(size_t store_index, const BlobStoreConfig *store,
                       const char *database, const char *id, BlobResult *out,
                       int32_t cell) {
    BlobRepoCapture cap;
    BlobRowKind kind;
    char row_id[BLOB_ID_TEXT_LEN + 1];
    char content_type[BLOB_CONTENT_TYPE_MAX + 1];
    int byte_len = 0;
    unsigned char *plain = NULL;
    size_t plain_len = 0;
    BlobStatus status;

    if (!out) {
        return BLOB_STATUS_ERROR;
    }
    memset(out, 0, sizeof(*out));
    memset(&cap, 0, sizeof(cap));
    status = blob_require_open(store_index, store);
    if (status != BLOB_STATUS_OK) {
        out->status = status;
        return status;
    }
    if (!blob_id_ok(id) || !database || database[0] == '\0' || cell < 0) {
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    if (cell > 0) {
        blob_repo_cell_get(database, store->Name, cell, id, blob_repo_capture, &cap);
    } else {
        blob_repo_get(database, id, blob_repo_capture, &cap);
    }
    if (!cap.called || cap.status != BLOB_REPO_OK) {
        json_decref(cap.data);
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    kind = blob_take_row(cap.data, row_id, sizeof(row_id), &byte_len,
                         content_type, sizeof(content_type));
    if (kind == BLOB_ROW_OK) {
        blob_copy_created_at(cap.data, out->created_at, sizeof(out->created_at));
    }
    json_decref(cap.data);
    if (kind == BLOB_ROW_NONE) {
        out->status = BLOB_STATUS_NOT_FOUND;
        return BLOB_STATUS_NOT_FOUND;
    }
    if (kind != BLOB_ROW_OK || strcmp(row_id, id) != 0 ||
        byte_len > store->MaxBytes || byte_len > BLOBS_MAX_BYTES_CEILING) {
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    if (cell > 0) {
        char path[PATH_MAX];
        char cell_root[PATH_MAX];
        BlobStoreConfig view;
        const BlobStoreConfig *io = store;
        struct stat st;

        if (!blob_cell_mount(store, cell, false, cell_root, sizeof(cell_root), &view, &io) ||
            !blob_object_path(io->Root, id, path, sizeof(path))) {
            out->status = BLOB_STATUS_ERROR;
            return BLOB_STATUS_ERROR;
        }
        if (lstat(path, &st) != 0) {
            if (errno == ENOENT) {
                log_this(SR_BLOB, "Blobs store \"%s\" cell %d registry row has no file",
                         LOG_LEVEL_ERROR, 2, blob_store_label(store), (int)cell);
                out->status = BLOB_STATUS_NOT_FOUND;
                return BLOB_STATUS_NOT_FOUND;
            }
            out->status = BLOB_STATUS_ERROR;
            return BLOB_STATUS_ERROR;
        }
        if (blob_load_plain(io, id, byte_len, &plain, &plain_len) != BLOB_STATUS_OK) {
            out->status = BLOB_STATUS_ERROR;
            return BLOB_STATUS_ERROR;
        }
    } else if (blob_load_plain(store, id, byte_len, &plain, &plain_len) != BLOB_STATUS_OK) {
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    blob_result_bind(out, store, id, byte_len, content_type, false);
    out->plain = plain;
    out->plain_len = plain_len;
    out->status = BLOB_STATUS_OK;
    return BLOB_STATUS_OK;
}

BlobStatus blob_get(size_t store_index, const BlobStoreConfig *store,
                    const char *database, const char *id, BlobResult *out) {
    return blob_get_in(store_index, store, database, id, out, 0);
}

typedef struct BlobReconcileAccum {
    bool called;
    bool bad;
    BlobRepoStatus status;
    BlobReconcileRow *rows;
    size_t count;
    size_t cap;
} BlobReconcileAccum;

void blob_reconcile_free(BlobReconcileReport *report) {
    if (!report) {
        return;
    }
    free(report->rows);
    report->rows = NULL;
    report->count = 0;
}

void blob_reconcile_take_list(BlobRepoResult *result, void *user_data) {
    BlobReconcileAccum *acc = user_data;
    size_t n;
    size_t i;

    if (!acc) {
        return;
    }
    acc->called = true;
    acc->status = BLOB_REPO_QUERY_ERROR;
    if (!result) {
        acc->bad = true;
        return;
    }
    acc->status = result->status;
    if (result->status != BLOB_REPO_OK) {
        acc->bad = true;
        return;
    }
    if (!result->data || json_is_null(result->data)) {
        return;
    }
    if (!json_is_array(result->data)) {
        acc->bad = true;
        return;
    }
    n = json_array_size(result->data);
    for (i = 0; i < n; i++) {
        json_t *row = json_array_get(result->data, i);
        json_t *id_value = blob_json_field(row, "id");
        json_t *len_value = blob_json_field(row, "byte_len");
        const char *id_text;
        int byte_len = 0;

        if (!json_is_string(id_value) || !blob_json_int(len_value, &byte_len) ||
            byte_len < 1 || byte_len > BLOBS_MAX_BYTES_CEILING) {
            acc->bad = true;
            return;
        }
        id_text = json_string_value(id_value);
        if (!blob_id_ok(id_text)) {
            acc->bad = true;
            return;
        }
        if (acc->count == acc->cap) {
            size_t next = acc->cap == 0 ? 8 : acc->cap * 2;
            BlobReconcileRow *grown = realloc(acc->rows, next * sizeof(*grown));

            if (!grown) {
                acc->bad = true;
                return;
            }
            acc->rows = grown;
            acc->cap = next;
        }
        memset(&acc->rows[acc->count], 0, sizeof(acc->rows[acc->count]));
        if (!blob_copy_text(acc->rows[acc->count].id, sizeof(acc->rows[acc->count].id), id_text)) {
            acc->bad = true;
            return;
        }
        acc->rows[acc->count].byte_len = byte_len;
        acc->count++;
    }
}

BlobStatus blob_reconcile_in(size_t store_index, const BlobStoreConfig *store,
                             const char *database, BlobReconcileReport *out,
                             int32_t cell) {
    BlobReconcileAccum acc;
    BlobStoreConfig view;
    const BlobStoreConfig *io = store;
    char cell_root[PATH_MAX];
    BlobStatus open_status;
    size_t i;
    size_t kept = 0;

    if (!out) {
        return BLOB_STATUS_ERROR;
    }
    memset(out, 0, sizeof(*out));
    open_status = blob_require_open(store_index, store);
    if (open_status != BLOB_STATUS_OK) {
        out->status = open_status;
        return open_status;
    }
    if (!database || database[0] == '\0' || cell < 0 ||
        !blob_cell_mount(store, cell, false, cell_root, sizeof(cell_root), &view, &io)) {
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    memset(&acc, 0, sizeof(acc));
    if (cell > 0) {
        blob_repo_cell_list(database, store->Name, cell, blob_reconcile_take_list, &acc);
    } else {
        blob_repo_list(database, blob_reconcile_take_list, &acc);
    }
    if (!acc.called || acc.bad || acc.status != BLOB_REPO_OK) {
        free(acc.rows);
        out->status = BLOB_STATUS_ERROR;
        return BLOB_STATUS_ERROR;
    }
    for (i = 0; i < acc.count; i++) {
        char path[PATH_MAX];
        struct stat st;
        const char *problem = NULL;
        BlobReconcileRow *row = &acc.rows[i];

        if (!blob_object_path(io->Root, row->id, path, sizeof(path))) {
            free(acc.rows);
            out->status = BLOB_STATUS_ERROR;
            return BLOB_STATUS_ERROR;
        }
        if (lstat(path, &st) != 0) {
            if (errno != ENOENT) {
                log_this(SR_BLOB, "Blobs store \"%s\" reconcile could not stat a row",
                         LOG_LEVEL_ERROR, 1, blob_store_label(store));
                free(acc.rows);
                out->status = BLOB_STATUS_ERROR;
                return BLOB_STATUS_ERROR;
            }
            problem = BLOB_PROBLEM_MISSING;
        } else if (!S_ISREG(st.st_mode)) {
            log_this(SR_BLOB, "Blobs store \"%s\" reconcile found a row that is not a file",
                     LOG_LEVEL_ERROR, 1, blob_store_label(store));
            free(acc.rows);
            out->status = BLOB_STATUS_ERROR;
            return BLOB_STATUS_ERROR;
        } else if (st.st_size != (off_t)row->byte_len + (off_t)BLOB_OVERHEAD) {
            problem = BLOB_PROBLEM_LENGTH;
        } else {
            size_t expect = (size_t)row->byte_len + BLOB_OVERHEAD;
            unsigned char *cipher = NULL;
            unsigned char *plain = NULL;
            size_t got = 0;
            bool tag_ok;

            if (!blob_read_exact(path, expect, &cipher)) {
                log_this(SR_BLOB, "Blobs store \"%s\" reconcile could not read a row",
                         LOG_LEVEL_ERROR, 1, blob_store_label(store));
                free(acc.rows);
                out->status = BLOB_STATUS_ERROR;
                return BLOB_STATUS_ERROR;
            }
            plain = malloc((size_t)row->byte_len);
            if (!plain) {
                free(cipher);
                free(acc.rows);
                out->status = BLOB_STATUS_ERROR;
                return BLOB_STATUS_ERROR;
            }
            tag_ok = blob_decrypt(store->Key, cipher, expect, plain, (size_t)row->byte_len, &got) &&
                     got == (size_t)row->byte_len;
            explicit_bzero(plain, (size_t)row->byte_len);
            free(plain);
            free(cipher);
            if (!tag_ok) {
                problem = BLOB_PROBLEM_TAG;
            }
        }
        if (!problem) {
            continue;
        }
        if (!blob_copy_text(row->problem, sizeof(row->problem), problem)) {
            free(acc.rows);
            out->status = BLOB_STATUS_ERROR;
            return BLOB_STATUS_ERROR;
        }
        if (kept != i) {
            acc.rows[kept] = *row;
        }
        kept++;
    }
    if (kept == 0) {
        free(acc.rows);
        out->status = BLOB_STATUS_OK;
        return BLOB_STATUS_OK;
    }
    out->status = BLOB_STATUS_OK;
    out->rows = acc.rows;
    out->count = kept;
    return BLOB_STATUS_OK;
}

BlobStatus blob_reconcile(size_t store_index, const BlobStoreConfig *store,
                          const char *database, BlobReconcileReport *out) {
    return blob_reconcile_in(store_index, store, database, out, 0);
}
