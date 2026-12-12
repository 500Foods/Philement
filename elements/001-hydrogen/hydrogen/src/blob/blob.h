/*
 * Content-addressed blob archive.
 *
 * Path, AES-256-GCM, publish, and the startup unlock file.
 * No HTTP and no database. The root is not created here.
 * The key is never logged.
 */

#ifndef HYDROGEN_BLOB_H
#define HYDROGEN_BLOB_H

#include <src/config/config_blobs.h>

#include <stddef.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#define BLOB_MAGIC "HBL1"
#define BLOB_MAGIC_LEN 4
#define BLOB_KEY_ID_LEN 4
#define BLOB_NONCE_LEN 12
#define BLOB_TAG_LEN 16
#define BLOB_HEADER_LEN (BLOB_MAGIC_LEN + BLOB_KEY_ID_LEN + BLOB_NONCE_LEN)
#define BLOB_OVERHEAD (BLOB_HEADER_LEN + BLOB_TAG_LEN)
#define BLOB_ID_PREFIX "sha256:"
#define BLOB_ID_HEX_LEN 64
#define BLOB_ID_TEXT_LEN (sizeof(BLOB_ID_PREFIX) - 1 + BLOB_ID_HEX_LEN)
#define BLOB_UNLOCK_NAME ".blob-unlock"
#define BLOB_UNLOCK_PLAINTEXT "hydrogen-blob-unlock-v1"

typedef enum BlobPublishStatus {
    BLOB_PUBLISH_ERROR = 0,
    BLOB_PUBLISH_STORED = 1,
    BLOB_PUBLISH_PRESENT = 2,
    BLOB_PUBLISH_CONFLICT = 3
} BlobPublishStatus;

typedef enum BlobUnlockStatus {
    BLOB_UNLOCK_DOWN = 0,
    BLOB_UNLOCK_OPEN = 1
} BlobUnlockStatus;

typedef enum BlobExistingKind {
    BLOB_EXISTING_ERROR = 0,
    BLOB_EXISTING_PRESENT = 1,
    BLOB_EXISTING_CONFLICT = 2,
    BLOB_EXISTING_MOVED = 3
} BlobExistingKind;

bool blob_id_ok(const char *id);
bool blob_uuid_ok(const char *uuid);
bool blob_join(char *buf, size_t buflen, const char *root, const char *rel);
bool blob_object_path(const char *root, const char *id, char *buf, size_t buflen);
bool blob_temp_path(const char *root, const char *uuid, char *buf, size_t buflen);
bool blob_quarantine_path(const char *root, const char *uuid, char *buf, size_t buflen);
bool blob_unlock_path(const char *root, char *buf, size_t buflen);
bool blob_plaintext_id(const unsigned char *plain, size_t plain_len,
                       char *id, size_t id_len);

bool blob_key_id(const unsigned char key[BLOBS_KEY_LEN],
                 unsigned char out[BLOB_KEY_ID_LEN]);
bool blob_encrypt(const unsigned char key[BLOBS_KEY_LEN],
                  const unsigned char *plain, size_t plain_len,
                  unsigned char *out, size_t out_cap, size_t *out_len);
bool blob_decrypt(const unsigned char key[BLOBS_KEY_LEN],
                  const unsigned char *in, size_t in_len,
                  unsigned char *out, size_t out_cap, size_t *out_len);

const char *blob_store_label(const BlobStoreConfig *store);
bool blob_fsync_fd(int fd);
bool blob_mkdir_mode(const char *path, mode_t mode);
bool blob_ensure_store_dirs(const BlobStoreConfig *store);
bool blob_mkdir_fanout(const BlobStoreConfig *store, const char *id);
bool blob_write_ciphertext_file(const char *path, const unsigned char *bytes,
                                size_t len, mode_t file_mode);
bool blob_read_exact(const char *path, size_t expect, unsigned char **out);
bool blob_quarantine_move(const BlobStoreConfig *store, const char *object);
BlobExistingKind blob_classify_existing(const BlobStoreConfig *store,
                                        const char *object, const struct stat *st,
                                        const unsigned char *plain, size_t plain_len);
bool blob_fsync_parent(const char *object);
BlobPublishStatus blob_commit(const BlobStoreConfig *store, const char *temp,
                              const char *object, const unsigned char *plain,
                              size_t plain_len);
bool blob_create_unlock(const BlobStoreConfig *store, const char *path);
bool blob_unlock_matches(const BlobStoreConfig *store, const char *path);

BlobPublishStatus blob_publish(const BlobStoreConfig *store, const char *id,
                               const unsigned char *plain, size_t plain_len);
BlobUnlockStatus blob_unlock(const BlobStoreConfig *store);
bool blob_sweep_temp(const BlobStoreConfig *store, time_t now);
void blob_stores_open(const BlobsConfig *blobs);
bool blob_store_is_ready(size_t index);

#endif /* HYDROGEN_BLOB_H */
