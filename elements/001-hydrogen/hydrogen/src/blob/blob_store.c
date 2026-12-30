/*
 * Blob publish and unlock.
 *
 * Publish writes <Root>/tmp/<uuid>.part, fsyncs, and links it into the
 * hash path. A same-length file with a valid tag is left in place. A
 * different length is a conflict. A bad tag is renamed into quarantine
 * and the new plaintext is published. The root directory is never created.
 * Startup decrypts <Root>/.blob-unlock once and does not rewrite a failure.
 */

#include <src/hydrogen.h>

#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include <src/blob/blob.h>
#include <src/utils/utils_uuid.h>

static bool g_blob_ready[BLOBS_MAX_STORES];

const char *blob_store_label(const BlobStoreConfig *store) {
    if (store && store->Name && store->Name[0] != '\0') {
        return store->Name;
    }
    return "(unnamed)";
}

bool blob_fsync_fd(int fd) {
    int rc;

    if (fd < 0) {
        return false;
    }
    do {
        rc = fsync(fd);
    } while (rc != 0 && errno == EINTR);
    return rc == 0;
}

bool blob_mkdir_mode(const char *path, mode_t mode) {
    struct stat st;
    bool created = false;

    if (!path || path[0] == '\0') {
        return false;
    }
    if (mkdir(path, 0777) == 0) {
        created = true;
    } else if (errno != EEXIST) {
        log_this(SR_BLOB, "Blobs mkdir %s failed: %s", LOG_LEVEL_ERROR, 2, path, strerror(errno));
        return false;
    }
    if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        log_this(SR_BLOB, "Blobs mkdir %s failed: %s", LOG_LEVEL_ERROR, 2, path, "not a directory");
        return false;
    }
    if (created) {
        int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        bool ok;

        if (fd < 0) {
            log_this(SR_BLOB, "Blobs mkdir %s failed: %s", LOG_LEVEL_ERROR, 2, path, strerror(errno));
            return false;
        }
        ok = fchmod(fd, mode) == 0;
        if (!ok) {
            log_this(SR_BLOB, "Blobs mkdir %s failed: %s", LOG_LEVEL_ERROR, 2, path, strerror(errno));
        }
        if (close(fd) != 0) {
            ok = false;
        }
        return ok;
    }
    return true;
}

bool blob_ensure_store_dirs(const BlobStoreConfig *store) {
    char path[PATH_MAX];
    struct stat st;

    if (!store || !store->Root || store->Root[0] != '/') {
        return false;
    }
    if (lstat(store->Root, &st) != 0 || !S_ISDIR(st.st_mode)) {
        log_this(SR_BLOB, "Blobs store \"%s\" root is not a directory", LOG_LEVEL_ERROR, 1,
                 blob_store_label(store));
        return false;
    }
    if (!blob_join(path, sizeof(path), store->Root, "sha256") ||
        !blob_mkdir_mode(path, store->DirMode)) {
        return false;
    }
    if (!blob_join(path, sizeof(path), store->Root, "tmp") ||
        !blob_mkdir_mode(path, store->DirMode)) {
        return false;
    }
    if (!blob_join(path, sizeof(path), store->Root, "quarantine") ||
        !blob_mkdir_mode(path, store->DirMode)) {
        return false;
    }
    return true;
}

bool blob_mkdir_fanout(const BlobStoreConfig *store, const char *id) {
    char rel[32];
    char path[PATH_MAX];
    const char *hex;
    int n;

    if (!store || !blob_id_ok(id)) {
        return false;
    }
    hex = id + (sizeof(BLOB_ID_PREFIX) - 1);
    n = snprintf(rel, sizeof(rel), "sha256/%c%c", hex[0], hex[1]);
    if (n < 0 || (size_t)n >= sizeof(rel) ||
        !blob_join(path, sizeof(path), store->Root, rel) ||
        !blob_mkdir_mode(path, store->DirMode)) {
        return false;
    }
    n = snprintf(rel, sizeof(rel), "sha256/%c%c/%c%c", hex[0], hex[1], hex[2], hex[3]);
    if (n < 0 || (size_t)n >= sizeof(rel) ||
        !blob_join(path, sizeof(path), store->Root, rel) ||
        !blob_mkdir_mode(path, store->DirMode)) {
        return false;
    }
    return true;
}

bool blob_write_ciphertext_file(const char *path, const unsigned char *bytes,
                                size_t len, mode_t file_mode) {
    int fd;
    size_t wrote = 0;
    bool ok = false;

    if (!path || (len > 0 && !bytes)) {
        return false;
    }
    fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0660);
    if (fd < 0) {
        log_this(SR_BLOB, "Blobs could not create %s: %s", LOG_LEVEL_ERROR, 2, path, strerror(errno));
        return false;
    }
    while (wrote < len) {
        ssize_t n = write(fd, bytes + wrote, len - wrote);

        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        wrote += (size_t)n;
    }
    if (wrote == len && blob_fsync_fd(fd) && fchmod(fd, file_mode) == 0) {
        ok = true;
    }
    if (close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        unlink(path);
        log_this(SR_BLOB, "Blobs could not finish %s", LOG_LEVEL_ERROR, 1, path);
    }
    return ok;
}

bool blob_read_exact(const char *path, size_t expect, unsigned char **out) {
    struct stat st;
    int fd;
    unsigned char *buf;
    size_t got = 0;

    if (out) {
        *out = NULL;
    }
    if (!path || !out || expect == 0) {
        return false;
    }
    if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        return false;
    }
    if ((uintmax_t)st.st_size != (uintmax_t)expect) {
        return false;
    }
    fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    buf = malloc(expect);
    if (!buf) {
        close(fd);
        return false;
    }
    while (got < expect) {
        ssize_t n = read(fd, buf + got, expect - got);

        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            free(buf);
            close(fd);
            return false;
        }
        got += (size_t)n;
    }
    if (close(fd) != 0) {
        free(buf);
        return false;
    }
    *out = buf;
    return true;
}

bool blob_quarantine_move(const BlobStoreConfig *store, const char *object) {
    char uuid[UUID_STR_LEN];
    char dest[PATH_MAX];

    if (!store || !store->Root || !object) {
        return false;
    }
    generate_uuid(uuid);
    if (!blob_quarantine_path(store->Root, uuid, dest, sizeof(dest))) {
        return false;
    }
    if (rename(object, dest) != 0) {
        log_this(SR_BLOB, "Blobs store \"%s\" could not quarantine %s: %s",
                 LOG_LEVEL_ERROR, 3, blob_store_label(store), object, strerror(errno));
        return false;
    }
    log_this(SR_BLOB, "Blobs store \"%s\" quarantined a bad file to %s",
             LOG_LEVEL_ALERT, 2, blob_store_label(store), dest);
    return true;
}

BlobExistingKind blob_classify_existing(const BlobStoreConfig *store, const char *object,
                                        const struct stat *st, const unsigned char *plain,
                                        size_t plain_len) {
    unsigned char *cipher = NULL;
    unsigned char *got = NULL;
    size_t got_len = 0;
    bool match = false;
    off_t expect;

    if (!store || !store->KeySet || !object || !st || !plain || plain_len == 0) {
        return BLOB_EXISTING_ERROR;
    }
    if (!S_ISREG(st->st_mode)) {
        if (!blob_quarantine_move(store, object)) {
            return BLOB_EXISTING_ERROR;
        }
        return BLOB_EXISTING_MOVED;
    }
    expect = (off_t)plain_len + (off_t)BLOB_OVERHEAD;
    if (st->st_size != expect) {
        return BLOB_EXISTING_CONFLICT;
    }
    if (!blob_read_exact(object, plain_len + BLOB_OVERHEAD, &cipher)) {
        return BLOB_EXISTING_ERROR;
    }
    got = malloc(plain_len);
    if (!got) {
        free(cipher);
        return BLOB_EXISTING_ERROR;
    }
    if (blob_decrypt(store->Key, cipher, plain_len + BLOB_OVERHEAD, got, plain_len, &got_len) &&
        got_len == plain_len && memcmp(got, plain, plain_len) == 0) {
        match = true;
    }
    explicit_bzero(got, plain_len);
    free(got);
    free(cipher);
    if (match) {
        return BLOB_EXISTING_PRESENT;
    }
    if (!blob_quarantine_move(store, object)) {
        return BLOB_EXISTING_ERROR;
    }
    return BLOB_EXISTING_MOVED;
}

bool blob_fsync_parent(const char *object) {
    char dir[PATH_MAX];
    char *slash;
    int fd;
    int n;
    bool ok;

    if (!object) {
        return false;
    }
    n = snprintf(dir, sizeof(dir), "%s", object);
    if (n < 0 || (size_t)n >= sizeof(dir)) {
        return false;
    }
    slash = strrchr(dir, '/');
    if (!slash || slash == dir) {
        return false;
    }
    *slash = '\0';
    fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    ok = blob_fsync_fd(fd);
    if (close(fd) != 0) {
        ok = false;
    }
    return ok;
}

BlobPublishStatus blob_commit(const BlobStoreConfig *store, const char *temp,
                              const char *object, const unsigned char *plain,
                              size_t plain_len) {
    BlobPublishStatus status = BLOB_PUBLISH_ERROR;

    if (!store || !temp || !object || !plain) {
        return BLOB_PUBLISH_ERROR;
    }
    for (int attempt = 0; attempt < 2; attempt++) {
        struct stat st;

        if (lstat(object, &st) != 0) {
            if (errno != ENOENT) {
                log_this(SR_BLOB, "Blobs store \"%s\" could not stat the object: %s",
                         LOG_LEVEL_ERROR, 2, blob_store_label(store), strerror(errno));
                status = BLOB_PUBLISH_ERROR;
                break;
            }
            if (link(temp, object) == 0) {
                blob_fsync_parent(object);
                status = BLOB_PUBLISH_STORED;
                break;
            }
            if (errno == EEXIST) {
                continue;
            }
            log_this(SR_BLOB, "Blobs store \"%s\" could not link %s: %s",
                     LOG_LEVEL_ERROR, 3, blob_store_label(store), object, strerror(errno));
            status = BLOB_PUBLISH_ERROR;
            break;
        }

        {
            BlobExistingKind existing = blob_classify_existing(store, object, &st, plain, plain_len);

            if (existing == BLOB_EXISTING_PRESENT) {
                status = BLOB_PUBLISH_PRESENT;
                break;
            }
            if (existing == BLOB_EXISTING_CONFLICT) {
                log_this(SR_BLOB, "Blobs store \"%s\" size conflict", LOG_LEVEL_ERROR, 1,
                         blob_store_label(store));
                status = BLOB_PUBLISH_CONFLICT;
                break;
            }
            if (existing == BLOB_EXISTING_MOVED) {
                continue;
            }
        }
        status = BLOB_PUBLISH_ERROR;
        break;
    }
    if (unlink(temp) != 0 && errno != ENOENT) {
        log_this(SR_BLOB, "Blobs store \"%s\" could not remove temp: %s",
                 LOG_LEVEL_ALERT, 2, blob_store_label(store), strerror(errno));
    }
    return status;
}

BlobPublishStatus blob_publish(const BlobStoreConfig *store, const char *id,
                               const unsigned char *plain, size_t plain_len) {
    char expect[BLOB_ID_TEXT_LEN + 1];
    char object[PATH_MAX];
    char temp[PATH_MAX];
    char uuid[UUID_STR_LEN];
    unsigned char *cipher = NULL;
    size_t cipher_len = 0;
    const char *label;

    if (!store || !store->Root || !store->KeySet || !id || (plain_len > 0 && !plain)) {
        return BLOB_PUBLISH_ERROR;
    }
    label = blob_store_label(store);
    if (plain_len == 0 || store->MaxBytes < 1 ||
        plain_len > (size_t)store->MaxBytes ||
        plain_len > (size_t)BLOBS_MAX_BYTES_CEILING) {
        log_this(SR_BLOB, "Blobs store \"%s\" refused %zu bytes", LOG_LEVEL_ERROR, 2, label, plain_len);
        return BLOB_PUBLISH_ERROR;
    }
    if (!blob_plaintext_id(plain, plain_len, expect, sizeof(expect)) || strcmp(expect, id) != 0) {
        log_this(SR_BLOB, "Blobs store \"%s\" id does not match the plaintext", LOG_LEVEL_ERROR, 1, label);
        return BLOB_PUBLISH_ERROR;
    }
    if (!blob_ensure_store_dirs(store) || !blob_mkdir_fanout(store, id) ||
        !blob_object_path(store->Root, id, object, sizeof(object))) {
        log_this(SR_BLOB, "Blobs store \"%s\" publish failed", LOG_LEVEL_ERROR, 1, label);
        return BLOB_PUBLISH_ERROR;
    }
    generate_uuid(uuid);
    if (!blob_temp_path(store->Root, uuid, temp, sizeof(temp))) {
        return BLOB_PUBLISH_ERROR;
    }
    cipher = malloc(plain_len + BLOB_OVERHEAD);
    if (!cipher ||
        !blob_encrypt(store->Key, plain, plain_len, cipher, plain_len + BLOB_OVERHEAD, &cipher_len) ||
        !blob_write_ciphertext_file(temp, cipher, cipher_len, store->FileMode)) {
        if (cipher) {
            explicit_bzero(cipher, plain_len + BLOB_OVERHEAD);
            free(cipher);
        }
        log_this(SR_BLOB, "Blobs store \"%s\" publish failed", LOG_LEVEL_ERROR, 1, label);
        return BLOB_PUBLISH_ERROR;
    }
    explicit_bzero(cipher, plain_len + BLOB_OVERHEAD);
    free(cipher);
    return blob_commit(store, temp, object, plain, plain_len);
}

bool blob_create_unlock(const BlobStoreConfig *store, const char *path) {
    const unsigned char *marker = (const unsigned char *)BLOB_UNLOCK_PLAINTEXT;
    size_t marker_len = sizeof(BLOB_UNLOCK_PLAINTEXT) - 1;
    unsigned char cipher[sizeof(BLOB_UNLOCK_PLAINTEXT) + BLOB_OVERHEAD];
    size_t cipher_len = 0;
    char uuid[UUID_STR_LEN];
    char temp[PATH_MAX];
    int link_errno = 0;
    bool linked = false;

    if (!store || !store->KeySet || !path) {
        return false;
    }
    if (!blob_encrypt(store->Key, marker, marker_len, cipher, sizeof(cipher), &cipher_len)) {
        return false;
    }
    generate_uuid(uuid);
    if (!blob_temp_path(store->Root, uuid, temp, sizeof(temp)) ||
        !blob_write_ciphertext_file(temp, cipher, cipher_len, store->FileMode)) {
        explicit_bzero(cipher, sizeof(cipher));
        return false;
    }
    explicit_bzero(cipher, sizeof(cipher));
    if (link(temp, path) == 0) {
        linked = true;
    } else {
        link_errno = errno;
        if (link_errno != EEXIST) {
            log_this(SR_BLOB, "Blobs store \"%s\" could not link the unlock file: %s",
                     LOG_LEVEL_ERROR, 2, blob_store_label(store), strerror(link_errno));
            unlink(temp);
            return false;
        }
    }
    if (unlink(temp) != 0 && errno != ENOENT) {
        log_this(SR_BLOB, "Blobs store \"%s\" could not remove temp: %s",
                 LOG_LEVEL_ALERT, 2, blob_store_label(store), strerror(errno));
    }
    return linked || link_errno == EEXIST;
}

bool blob_unlock_matches(const BlobStoreConfig *store, const char *path) {
    size_t marker_len = sizeof(BLOB_UNLOCK_PLAINTEXT) - 1;
    unsigned char *cipher = NULL;
    unsigned char *plain = NULL;
    size_t got_len = 0;
    bool match = false;

    if (!store || !store->KeySet || !path) {
        return false;
    }
    if (!blob_read_exact(path, marker_len + BLOB_OVERHEAD, &cipher)) {
        return false;
    }
    plain = malloc(marker_len);
    if (!plain) {
        free(cipher);
        return false;
    }
    if (blob_decrypt(store->Key, cipher, marker_len + BLOB_OVERHEAD, plain, marker_len, &got_len) &&
        got_len == marker_len &&
        memcmp(plain, BLOB_UNLOCK_PLAINTEXT, marker_len) == 0) {
        match = true;
    }
    explicit_bzero(plain, marker_len);
    free(plain);
    free(cipher);
    return match;
}

BlobUnlockStatus blob_unlock(const BlobStoreConfig *store) {
    char path[PATH_MAX];
    struct stat st;
    const char *label;
    int rc;

    if (!store || !store->Root || store->Root[0] != '/' || !store->KeySet) {
        return BLOB_UNLOCK_DOWN;
    }
    label = blob_store_label(store);
    if (!blob_ensure_store_dirs(store) || !blob_unlock_path(store->Root, path, sizeof(path))) {
        log_this(SR_BLOB, "Blobs store \"%s\" is down", LOG_LEVEL_ERROR, 1, label);
        return BLOB_UNLOCK_DOWN;
    }
    rc = lstat(path, &st);
    if (rc == 0 && !S_ISREG(st.st_mode)) {
        log_this(SR_BLOB, "Blobs store \"%s\" unlock failed", LOG_LEVEL_ERROR, 1, label);
        return BLOB_UNLOCK_DOWN;
    }
    if (rc != 0) {
        if (errno != ENOENT || !blob_create_unlock(store, path)) {
            log_this(SR_BLOB, "Blobs store \"%s\" is down", LOG_LEVEL_ERROR, 1, label);
            return BLOB_UNLOCK_DOWN;
        }
    }
    if (!blob_unlock_matches(store, path)) {
        log_this(SR_BLOB, "Blobs store \"%s\" unlock failed", LOG_LEVEL_ERROR, 1, label);
        return BLOB_UNLOCK_DOWN;
    }
    log_this(SR_BLOB, "Blobs store \"%s\" is open", LOG_LEVEL_STATE, 1, label);
    return BLOB_UNLOCK_OPEN;
}

bool blob_sweep_temp_dir(const BlobStoreConfig *store, const char *dirpath,
                         time_t now, bool missing_ok) {
    DIR *dir;
    int removed = 0;
    time_t limit;

    if (!store || !dirpath) {
        return false;
    }
    dir = opendir(dirpath);
    if (!dir) {
        if (missing_ok && errno == ENOENT) {
            return true;
        }
        log_this(SR_BLOB, "Blobs store \"%s\" could not read temp: %s", LOG_LEVEL_ERROR, 2,
                 blob_store_label(store), strerror(errno));
        return false;
    }
    limit = (time_t)store->TempMaxAgeHours * 3600;
    for (;;) {
        struct dirent *ent = readdir(dir);
        char path[PATH_MAX];
        struct stat st;
        size_t namelen;
        int n;

        if (!ent) {
            break;
        }
        namelen = strlen(ent->d_name);
        if (namelen < 6 || strcmp(ent->d_name + namelen - 5, ".part") != 0) {
            continue;
        }
        n = snprintf(path, sizeof(path), "%s/%s", dirpath, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(path)) {
            continue;
        }
        if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }
        if (st.st_mtime < now && (now - st.st_mtime) > limit) {
            if (unlink(path) == 0) {
                removed++;
            } else {
                log_this(SR_BLOB, "Blobs store \"%s\" could not remove %s: %s",
                         LOG_LEVEL_ERROR, 3, blob_store_label(store), path, strerror(errno));
            }
        }
    }
    closedir(dir);
    if (removed > 0) {
        log_this(SR_BLOB, "Blobs store \"%s\" removed %d abandoned temp files",
                 LOG_LEVEL_STATE, 2, blob_store_label(store), removed);
    }
    return true;
}

bool blob_sweep_cell_temps(const BlobStoreConfig *store, time_t now) {
    DIR *dir;
    bool ok = true;

    if (!store || !store->Root || store->Root[0] != '/') {
        return false;
    }
    dir = opendir(store->Root);
    if (!dir) {
        log_this(SR_BLOB, "Blobs store \"%s\" could not read cells: %s", LOG_LEVEL_ERROR, 2,
                 blob_store_label(store), strerror(errno));
        return false;
    }
    for (;;) {
        struct dirent *ent = readdir(dir);
        int32_t cell = 0;
        char cell_root[PATH_MAX];
        char tmp[PATH_MAX];

        if (!ent) {
            break;
        }
        if (!blob_cell_dirname_ok(ent->d_name, &cell)) {
            continue;
        }
        if (!blob_cell_root(store->Root, cell, cell_root, sizeof(cell_root))) {
            log_this(SR_BLOB, "Blobs store \"%s\" refused cell %d", LOG_LEVEL_ERROR, 2,
                     blob_store_label(store), (int)cell);
            ok = false;
            continue;
        }
        if (!blob_join(tmp, sizeof(tmp), cell_root, "tmp") ||
            !blob_sweep_temp_dir(store, tmp, now, true)) {
            ok = false;
        }
    }
    closedir(dir);
    return ok;
}

bool blob_sweep_temp(const BlobStoreConfig *store, time_t now) {
    char dirpath[PATH_MAX];

    if (!store || !store->Root || store->Root[0] != '/') {
        return false;
    }
    if (store->TempMaxAgeHours < 1 || store->TempMaxAgeHours > BLOBS_MAX_TEMP_AGE_HOURS) {
        return false;
    }
    if (!blob_join(dirpath, sizeof(dirpath), store->Root, "tmp")) {
        return false;
    }
    if (!blob_sweep_temp_dir(store, dirpath, now, false)) {
        return false;
    }
    return blob_sweep_cell_temps(store, now);
}

bool blob_store_is_ready(size_t index) {
    if (index >= BLOBS_MAX_STORES) {
        return false;
    }
    return g_blob_ready[index];
}

void blob_stores_open(const BlobsConfig *blobs) {
    for (size_t i = 0; i < BLOBS_MAX_STORES; i++) {
        g_blob_ready[i] = false;
    }
    if (!blobs || !blobs->Enabled) {
        return;
    }
    for (size_t i = 0; i < blobs->StoreCount && i < BLOBS_MAX_STORES; i++) {
        const BlobStoreConfig *store = &blobs->Stores[i];

        if (blob_unlock(store) == BLOB_UNLOCK_OPEN) {
            g_blob_ready[i] = true;
            blob_sweep_temp(store, time(NULL));
        }
    }
}
