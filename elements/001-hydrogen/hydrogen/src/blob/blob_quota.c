/*
 * Blob cell usage, quotas, and the cross-replica lease.
 *
 * Usage walks <root>/<cell>/sha256 and counts regular files. Plaintext
 * bytes are the file size minus the 36-byte encryption overhead.
 * A configured BlobCellQuotaQueryRef binds CELL_ID and must return one
 * JSON row whose integer column is quota_bytes. Zero is a real limit.
 * The lease is QueryRefs 188 through 191. Cell 0 does not take it.
 */

#include <src/hydrogen.h>

#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <src/blob/blob.h>
#include <src/config/config_databases.h>
#include <src/scripting/scripting_session.h>
#include <src/utils/utils_uuid.h>

time_t blob_cell_lock_wait_sec = -1;
long long (*blob_cell_lock_test_now_ms)(void) = NULL;
void (*blob_cell_lock_test_sleep_ms)(int ms) = NULL;

bool blob_usage_add(BlobUsage *out, off_t size);
bool blob_usage_walk(const char *dir, int depth, BlobUsage *out);
bool blob_usage_of_root(const char *root, int32_t cell, BlobUsage *out);
bool blob_usage_sum(const BlobStoreConfig *current, int32_t cell, int64_t *total);
bool blob_lock_run(const char *database, int query_ref, json_t *params, BlobRepoCapture *cap);
json_t *blob_lock_params(int32_t cell, const char *owner, time_t expires, time_t now_unix,
                         bool with_owner, bool with_time);
bool blob_lock_ensure(const char *database, int32_t cell);
bool blob_lock_owner_is(const json_t *data, const char *owner);
BlobStatus blob_cell_lock_once(const char *database, int32_t cell, const char *owner,
                               time_t now_unix);
bool blob_quota_take(const json_t *data, int64_t *out);
bool blob_quota_fetch(const char *database, int query_ref, int32_t cell, int64_t *out);
BlobStatus blob_cell_plain_state(const BlobStoreConfig *store, int32_t cell, const char *id,
                                 const unsigned char *plain, size_t plain_len, bool *present);
bool blob_usage_attach_quota(const char *database, int32_t cell, BlobUsage *usage);

bool blob_format_binary_units(int64_t bytes, char *buf, size_t buflen) {
    const int64_t gb = 1073741824LL;
    const int64_t mb = 1048576LL;
    int wrote;

    if (!buf || buflen == 0) {
        return false;
    }
    buf[0] = '\0';
    if (bytes < 0) {
        return false;
    }
    if (bytes == 0) {
        wrote = snprintf(buf, buflen, "0 MB");
    } else if (bytes >= gb && bytes % gb == 0) {
        wrote = snprintf(buf, buflen, "%lld GB", (long long)(bytes / gb));
    } else if (bytes % mb == 0) {
        wrote = snprintf(buf, buflen, "%lld MB", (long long)(bytes / mb));
    } else {
        return false;
    }
    return wrote > 0 && (size_t)wrote < buflen;
}

bool blob_usage_add(BlobUsage *out, off_t size) {
    int64_t stored;
    int64_t plain;

    if (!out || size < (off_t)BLOB_OVERHEAD) {
        return out != NULL;
    }
    if ((uintmax_t)size > (uintmax_t)INT64_MAX) {
        return false;
    }
    stored = (int64_t)size;
    plain = stored - (int64_t)BLOB_OVERHEAD;
    if (out->files == INT64_MAX || out->stored_bytes > INT64_MAX - stored ||
        out->bytes > INT64_MAX - plain) {
        return false;
    }
    out->files++;
    out->stored_bytes += stored;
    out->bytes += plain;
    return true;
}

bool blob_usage_walk(const char *dir, int depth, BlobUsage *out) {
    DIR *handle;
    struct dirent *ent;
    int err;

    if (!dir || !out || depth < 0 || depth > 2) {
        return false;
    }
    handle = opendir(dir);
    if (!handle) {
        return false;
    }
    errno = 0;
    while ((ent = readdir(handle)) != NULL) {
        char child[PATH_MAX];
        struct stat st;

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            errno = 0;
            continue;
        }
        if (!blob_join(child, sizeof(child), dir, ent->d_name) || lstat(child, &st) != 0) {
            closedir(handle);
            return false;
        }
        if (S_ISLNK(st.st_mode)) {
            closedir(handle);
            return false;
        }
        if (depth < 2) {
            if (S_ISDIR(st.st_mode) && !blob_usage_walk(child, depth + 1, out)) {
                closedir(handle);
                return false;
            }
            errno = 0;
            continue;
        }
        if (S_ISREG(st.st_mode) && !blob_usage_add(out, st.st_size)) {
            closedir(handle);
            return false;
        }
        errno = 0;
    }
    err = errno;
    if (closedir(handle) != 0) {
        return false;
    }
    return err == 0;
}

bool blob_usage_of_root(const char *root, int32_t cell, BlobUsage *out) {
    char dir[PATH_MAX];
    char base[PATH_MAX];
    const char *use = root;
    struct stat st;

    if (!out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (!root || root[0] == '\0' || cell < 0) {
        return false;
    }
    if (cell > 0) {
        if (!blob_cell_root(root, cell, base, sizeof(base))) {
            return false;
        }
        use = base;
    }
    if (!blob_join(dir, sizeof(dir), use, "sha256") || !blob_dir_slot_ok(dir)) {
        return false;
    }
    if (lstat(dir, &st) != 0) {
        return errno == ENOENT;
    }
    return blob_usage_walk(dir, 0, out);
}

bool blob_cell_usage(const BlobStoreConfig *store, int32_t cell, BlobUsage *out) {
    if (!store) {
        return false;
    }
    return blob_usage_of_root(store->Root, cell, out);
}

bool blob_usage_sum(const BlobStoreConfig *current, int32_t cell, int64_t *total) {
    const char *seen[BLOBS_MAX_STORES];
    size_t seen_n = 0;
    size_t count = 0;
    size_t i;
    bool saw = false;

    if (!total || cell < 0) {
        return false;
    }
    *total = 0;
    if (app_config) {
        count = app_config->blobs.StoreCount;
        if (count > BLOBS_MAX_STORES) {
            count = BLOBS_MAX_STORES;
        }
    }
    for (i = 0; i < count; i++) {
        const char *root = app_config->blobs.Stores[i].Root;
        BlobUsage usage;
        size_t seen_i;
        bool dup = false;

        if (!root || root[0] == '\0') {
            continue;
        }
        for (seen_i = 0; seen_i < seen_n; seen_i++) {
            if (strcmp(seen[seen_i], root) == 0) {
                dup = true;
                break;
            }
        }
        if (current && current->Root && strcmp(current->Root, root) == 0) {
            saw = true;
        }
        if (dup) {
            continue;
        }
        if (seen_n < BLOBS_MAX_STORES) {
            seen[seen_n] = root;
            seen_n++;
        }
        if (!blob_usage_of_root(root, cell, &usage)) {
            return false;
        }
        if (*total > INT64_MAX - usage.bytes) {
            return false;
        }
        *total += usage.bytes;
    }
    if (!saw && current && current->Root && current->Root[0] != '\0') {
        BlobUsage usage;

        if (!blob_usage_of_root(current->Root, cell, &usage)) {
            return false;
        }
        if (*total > INT64_MAX - usage.bytes) {
            return false;
        }
        *total += usage.bytes;
    }
    return true;
}

bool blob_lock_run(const char *database, int query_ref, json_t *params, BlobRepoCapture *cap) {
    if (!cap) {
        json_decref(params);
        return false;
    }
    memset(cap, 0, sizeof(*cap));
    if (!params) {
        return false;
    }
    if (!blob_repo_execute_json(database, query_ref, params, blob_repo_capture, cap)) {
        json_decref(cap->data);
        return false;
    }
    return cap->called;
}

json_t *blob_lock_params(int32_t cell, const char *owner, time_t expires, time_t now_unix,
                         bool with_owner, bool with_time) {
    json_t *params = blob_repo_params();
    json_t *integers;
    json_t *strings;

    if (!params) {
        return NULL;
    }
    integers = json_object_get(params, "INTEGER");
    strings = json_object_get(params, "STRING");
    if (!integers || json_object_set_new(integers, "CELL_ID", json_integer(cell)) != 0) {
        json_decref(params);
        return NULL;
    }
    if (with_owner) {
        if (!owner || !strings ||
            json_object_set_new(strings, "OWNER", json_string(owner)) != 0) {
            json_decref(params);
            return NULL;
        }
    }
    if (with_time &&
        (json_object_set_new(integers, "EXPIRES_UNIX", json_integer((json_int_t)expires)) != 0 ||
         json_object_set_new(integers, "NOW_UNIX", json_integer((json_int_t)now_unix)) != 0)) {
        json_decref(params);
        return NULL;
    }
    return params;
}

bool blob_lock_ensure(const char *database, int32_t cell) {
    BlobRepoCapture cap;
    bool ok;

    if (!blob_lock_run(database, BLOB_QREF_CELL_LOCK_ENSURE,
                       blob_lock_params(cell, NULL, 0, 0, false, false), &cap)) {
        return false;
    }
    ok = cap.status == BLOB_REPO_OK || cap.status == BLOB_REPO_DUPLICATE;
    json_decref(cap.data);
    return ok;
}

bool blob_lock_owner_is(const json_t *data, const char *owner) {
    const json_t *row;
    const json_t *value;
    const char *text;

    if (!owner || owner[0] == '\0' || !json_is_array(data) || json_array_size(data) != 1) {
        return false;
    }
    row = json_array_get(data, 0);
    value = blob_json_field(row, "owner");
    if (!json_is_string(value)) {
        return false;
    }
    text = json_string_value(value);
    return text && strcmp(text, owner) == 0;
}

BlobStatus blob_cell_lock_once(const char *database, int32_t cell, const char *owner,
                               time_t now_unix) {
    BlobRepoCapture cap;
    time_t expires;

    if (!database || database[0] == '\0' || cell < 1 || !owner || now_unix < 0) {
        return BLOB_STATUS_ERROR;
    }
    int lease = blob_cell_lock_lease_seconds();

    if (lease < 0 || now_unix > INT64_MAX - (int64_t)lease) {
        return BLOB_STATUS_ERROR;
    }
    if (!blob_lock_ensure(database, cell)) {
        return BLOB_STATUS_ERROR;
    }
    expires = now_unix + lease;
    if (!blob_lock_run(database, BLOB_QREF_CELL_LOCK_ACQUIRE,
                       blob_lock_params(cell, owner, expires, now_unix, true, true), &cap)) {
        return BLOB_STATUS_ERROR;
    }
    if (cap.status != BLOB_REPO_OK) {
        json_decref(cap.data);
        return BLOB_STATUS_ERROR;
    }
    if (cap.affected_rows > 0) {
        json_decref(cap.data);
        return BLOB_STATUS_OK;
    }
    json_decref(cap.data);
    memset(&cap, 0, sizeof(cap));
    if (!blob_lock_run(database, BLOB_QREF_CELL_LOCK_READ,
                       blob_lock_params(cell, NULL, 0, 0, false, false), &cap) ||
        cap.status != BLOB_REPO_OK) {
        json_decref(cap.data);
        return BLOB_STATUS_ERROR;
    }
    if (blob_lock_owner_is(cap.data, owner)) {
        json_decref(cap.data);
        return BLOB_STATUS_OK;
    }
    json_decref(cap.data);
    return BLOB_STATUS_BUSY;
}

int blob_cell_lock_lease_seconds(void) {
    if (!app_config || !app_config->blobs.CellLockTimingsSet) {
        return BLOB_CELL_LEASE_SEC;
    }
    return app_config->blobs.CellLockLeaseSeconds;
}

int blob_cell_lock_wait_ms(void) {
    if (blob_cell_lock_wait_sec >= 0) {
        if (blob_cell_lock_wait_sec > INT_MAX / 1000) {
            return INT_MAX;
        }
        return (int)blob_cell_lock_wait_sec * 1000;
    }
    if (!app_config || !app_config->blobs.CellLockTimingsSet) {
        return BLOB_CONFIG_CELL_WAIT_DEFAULT_MS;
    }
    return app_config->blobs.CellLockWaitMs;
}

long long blob_cell_lock_now_ms(void) {
    struct timespec ts;

    if (blob_cell_lock_test_now_ms) {
        return blob_cell_lock_test_now_ms();
    }
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
    }
    {
        time_t wall = time(NULL);

        if (wall < 0) {
            return 0;
        }
        return (long long)wall * 1000LL;
    }
}

void blob_cell_lock_sleep_ms(int ms) {
    struct timespec pause;

    if (blob_cell_lock_test_sleep_ms) {
        blob_cell_lock_test_sleep_ms(ms);
        return;
    }
    if (ms <= 0) {
        return;
    }
    pause.tv_sec = (time_t)(ms / 1000);
    pause.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&pause, NULL);
}

BlobStatus blob_cell_lock_run(const char *database, int32_t cell,
                              char *owner, size_t owner_len,
                              bool monotonic, time_t deadline, int wait_ms) {
    time_t now_unix;
    long long start_ms = 0;

    if (!owner || owner_len < UUID_STR_LEN) {
        return BLOB_STATUS_ERROR;
    }
    owner[0] = '\0';
    generate_uuid(owner);
    if (!blob_uuid_ok(owner)) {
        owner[0] = '\0';
        return BLOB_STATUS_ERROR;
    }
    now_unix = time(NULL);
    if (now_unix < 0) {
        return BLOB_STATUS_ERROR;
    }
    if (monotonic) {
        start_ms = blob_cell_lock_now_ms();
    }
    for (;;) {
        BlobStatus got = blob_cell_lock_once(database, cell, owner, now_unix);

        if (got != BLOB_STATUS_BUSY) {
            return got;
        }
        if (monotonic) {
            long long elapsed = blob_cell_lock_now_ms() - start_ms;
            long long remain;

            if (elapsed >= (long long)wait_ms) {
                return BLOB_STATUS_BUSY;
            }
            remain = (long long)wait_ms - elapsed;
            if (remain > 50) {
                remain = 50;
            }
            blob_cell_lock_sleep_ms((int)remain);
        } else {
            now_unix = time(NULL);
            if (now_unix < 0) {
                return BLOB_STATUS_ERROR;
            }
            if (now_unix >= deadline) {
                return BLOB_STATUS_BUSY;
            }
            blob_cell_lock_sleep_ms(50);
        }
        now_unix = time(NULL);
        if (now_unix < 0) {
            return BLOB_STATUS_ERROR;
        }
    }
}

BlobStatus blob_cell_lock_acquire(const char *database, int32_t cell,
                                  char *owner, size_t owner_len, time_t deadline) {
    return blob_cell_lock_run(database, cell, owner, owner_len, false, deadline, 0);
}

BlobStatus blob_cell_lock_take(const char *database, int32_t cell,
                               char *owner, size_t owner_len) {
    time_t now_unix = time(NULL);
    int wait_ms;

    if (now_unix < 0) {
        return BLOB_STATUS_ERROR;
    }
    wait_ms = blob_cell_lock_wait_ms();
    return blob_cell_lock_run(database, cell, owner, owner_len, true, 0, wait_ms);
}

bool blob_cell_lock_release(const char *database, int32_t cell, const char *owner) {
    BlobRepoCapture cap;
    bool ok;

    if (!blob_lock_run(database, BLOB_QREF_CELL_LOCK_RELEASE,
                       blob_lock_params(cell, owner, 0, 0, true, false), &cap)) {
        log_this(SR_BLOB, "Blobs cell %d lease release failed", LOG_LEVEL_ERROR, 1, (int)cell);
        return false;
    }
    ok = cap.status == BLOB_REPO_OK || cap.status == BLOB_REPO_DUPLICATE;
    json_decref(cap.data);
    if (!ok) {
        log_this(SR_BLOB, "Blobs cell %d lease release failed", LOG_LEVEL_ERROR, 1, (int)cell);
    }
    return ok;
}

BlobStatus blob_cell_lock_confirm(const char *database, int32_t cell, const char *owner) {
    BlobRepoCapture cap;

    if (!blob_lock_run(database, BLOB_QREF_CELL_LOCK_READ,
                       blob_lock_params(cell, NULL, 0, 0, false, false), &cap) ||
        cap.status != BLOB_REPO_OK ||
        !json_is_array(cap.data) || json_array_size(cap.data) != 1) {
        json_decref(cap.data);
        return BLOB_STATUS_ERROR;
    }
    if (!blob_lock_owner_is(cap.data, owner)) {
        json_decref(cap.data);
        return BLOB_STATUS_BUSY;
    }
    json_decref(cap.data);
    return BLOB_STATUS_OK;
}

bool blob_quota_take(const json_t *data, int64_t *out) {
    const json_t *row;
    const json_t *value;
    json_int_t raw;

    if (!out || !json_is_array(data) || json_array_size(data) != 1) {
        return false;
    }
    row = json_array_get(data, 0);
    value = blob_json_field(row, "quota_bytes");
    if (!json_is_integer(value)) {
        return false;
    }
    raw = json_integer_value(value);
    if (raw < 0) {
        return false;
    }
    *out = (int64_t)raw;
    return true;
}

bool blob_quota_fetch(const char *database, int query_ref, int32_t cell, int64_t *out) {
    BlobRepoCapture cap;
    bool ok;

    if (!out || query_ref < 1 || query_ref > 999999) {
        return false;
    }
    if (!blob_lock_run(database, query_ref,
                       blob_lock_params(cell, NULL, 0, 0, false, false), &cap) ||
        cap.status != BLOB_REPO_OK) {
        json_decref(cap.data);
        return false;
    }
    ok = blob_quota_take(cap.data, out);
    json_decref(cap.data);
    return ok;
}

BlobStatus blob_cell_plain_state(const BlobStoreConfig *store, int32_t cell, const char *id,
                                 const unsigned char *plain, size_t plain_len, bool *present) {
    char path[PATH_MAX];
    struct stat st;
    unsigned char *cipher = NULL;
    unsigned char *got = NULL;
    size_t got_len = 0;
    bool match = false;

    if (present) {
        *present = false;
    }
    if (!store || !present || cell < 1 || !plain || plain_len == 0 ||
        plain_len > (size_t)INT_MAX) {
        return BLOB_STATUS_ERROR;
    }
    if (!blob_cell_object_path(store->Root, cell, id, path, sizeof(path))) {
        return BLOB_STATUS_ERROR;
    }
    if (lstat(path, &st) != 0) {
        return errno == ENOENT ? BLOB_STATUS_OK : BLOB_STATUS_ERROR;
    }
    if (!S_ISREG(st.st_mode) || st.st_size != (off_t)plain_len + (off_t)BLOB_OVERHEAD) {
        return BLOB_STATUS_OK;
    }
    if (!blob_read_exact(path, plain_len + BLOB_OVERHEAD, &cipher)) {
        return BLOB_STATUS_ERROR;
    }
    got = malloc(plain_len);
    if (!got) {
        free(cipher);
        return BLOB_STATUS_ERROR;
    }
    if (blob_decrypt(store->Key, cipher, plain_len + BLOB_OVERHEAD, got, plain_len, &got_len) &&
        got_len == plain_len && memcmp(got, plain, plain_len) == 0) {
        match = true;
    }
    explicit_bzero(got, plain_len);
    free(got);
    free(cipher);
    *present = match;
    return BLOB_STATUS_OK;
}

BlobStatus blob_cell_quota_allow(const BlobStoreConfig *store, const char *database,
                                 int32_t cell, const char *id,
                                 const unsigned char *plain, size_t plain_len) {
    const DatabaseConnection *conn;
    int query_ref;
    int64_t quota = 0;
    int64_t used = 0;
    bool present = false;
    BlobStatus state;

    if (cell <= 0) {
        return BLOB_STATUS_OK;
    }
    if (!store || !database || database[0] == '\0') {
        return BLOB_STATUS_ERROR;
    }
    conn = scripting_claim_connection(database);
    if (!conn || conn->blob_cell_quota_query_ref <= 0) {
        return BLOB_STATUS_OK;
    }
    query_ref = conn->blob_cell_quota_query_ref;
    state = blob_cell_plain_state(store, cell, id, plain, plain_len, &present);
    if (state != BLOB_STATUS_OK) {
        log_this(SR_BLOB, "Blobs store \"%s\" cell %d quota check failed",
                 LOG_LEVEL_ERROR, 2, blob_store_label(store), (int)cell);
        return BLOB_STATUS_ERROR;
    }
    if (present) {
        return BLOB_STATUS_OK;
    }
    if (!blob_quota_fetch(database, query_ref, cell, &quota) ||
        !blob_usage_sum(store, cell, &used)) {
        log_this(SR_BLOB, "Blobs store \"%s\" cell %d quota query failed",
                 LOG_LEVEL_ERROR, 2, blob_store_label(store), (int)cell);
        return BLOB_STATUS_ERROR;
    }
    if (plain_len > (size_t)INT64_MAX || used > INT64_MAX - (int64_t)plain_len) {
        return BLOB_STATUS_ERROR;
    }
    if (used + (int64_t)plain_len > quota) {
        log_this(SR_BLOB, "Blobs store \"%s\" cell %d quota exceeded",
                 LOG_LEVEL_ERROR, 2, blob_store_label(store), (int)cell);
        return BLOB_STATUS_QUOTA;
    }
    return BLOB_STATUS_OK;
}

BlobStatus blob_cell_guard(const BlobStoreConfig *store, const char *database,
                           int32_t cell, const char *id,
                           const unsigned char *plain, size_t plain_len,
                           char *owner, size_t owner_len, bool *held) {
    BlobStatus status;

    if (held) {
        *held = false;
    }
    if (!held || cell < 1) {
        return BLOB_STATUS_ERROR;
    }
    status = blob_cell_lock_take(database, cell, owner, owner_len);
    if (status != BLOB_STATUS_OK) {
        return status;
    }
    *held = true;
    status = blob_cell_quota_allow(store, database, cell, id, plain, plain_len);
    if (status != BLOB_STATUS_OK) {
        return status;
    }
    return blob_cell_lock_confirm(database, cell, owner);
}

BlobStatus blob_cell_register_writer(const char *database, const char *store_name,
                                     int32_t cell, const char *id, int byte_len,
                                     const char *content_type, bool *created) {
    char owner[UUID_STR_LEN];
    BlobStatus status;

    if (cell <= 0) {
        return blob_register_row(database, id, byte_len, content_type, created);
    }
    status = blob_cell_lock_take(database, cell, owner, sizeof(owner));
    if (status != BLOB_STATUS_OK) {
        return status;
    }
    status = blob_cell_lock_confirm(database, cell, owner);
    if (status == BLOB_STATUS_OK) {
        status = blob_register_scoped(database, store_name, cell, id, byte_len,
                                      content_type, created);
    }
    blob_cell_lock_release(database, cell, owner);
    return status;
}

bool blob_usage_attach_quota(const char *database, int32_t cell, BlobUsage *usage) {
    const DatabaseConnection *conn;
    int64_t quota = 0;

    if (!usage) {
        return false;
    }
    usage->has_quota = false;
    usage->quota_bytes = 0;
    usage->quota[0] = '\0';
    if (cell <= 0 || !database || database[0] == '\0') {
        return true;
    }
    conn = scripting_claim_connection(database);
    if (!conn || conn->blob_cell_quota_query_ref <= 0) {
        return true;
    }
    if (!blob_quota_fetch(database, conn->blob_cell_quota_query_ref, cell, &quota)) {
        return false;
    }
    usage->has_quota = true;
    usage->quota_bytes = quota;
    if (!blob_format_binary_units(quota, usage->quota, sizeof(usage->quota))) {
        usage->quota[0] = '\0';
    }
    return true;
}

BlobStatus blob_cell_report(size_t store_index, const BlobStoreConfig *store,
                            const char *database, int32_t cell, BlobUsage *out) {
    BlobStatus status;

    if (!out) {
        return BLOB_STATUS_ERROR;
    }
    memset(out, 0, sizeof(*out));
    status = blob_require_open(store_index, store);
    if (status != BLOB_STATUS_OK) {
        return status;
    }
    if (cell < 0 || !blob_cell_usage(store, cell, out)) {
        log_this(SR_BLOB, "Blobs store \"%s\" cell %d usage walk failed",
                 LOG_LEVEL_ERROR, 2, blob_store_label(store), (int)cell);
        return BLOB_STATUS_ERROR;
    }
    if (!blob_usage_attach_quota(database, cell, out)) {
        log_this(SR_BLOB, "Blobs store \"%s\" cell %d quota query failed",
                 LOG_LEVEL_ERROR, 2, blob_store_label(store), (int)cell);
        return BLOB_STATUS_ERROR;
    }
    return BLOB_STATUS_OK;
}
