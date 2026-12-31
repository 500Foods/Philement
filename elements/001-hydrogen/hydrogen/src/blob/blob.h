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
#include <stdint.h>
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
/* cell 0 is the legacy layout directly under root. A positive cell is
 * <root>/<cell>/, rendered as a canonical decimal. The unlock file stays
 * at <root>/.blob-unlock and is not cell-scoped. */
bool blob_cell_name(int32_t cell, char *buf, size_t buflen);
bool blob_cell_dirname_ok(const char *name, int32_t *out);
bool blob_dir_slot_ok(const char *path);
bool blob_cell_root(const char *root, int32_t cell, char *buf, size_t buflen);
bool blob_path_under_cell(const char *root, int32_t cell, const char *rel,
                          char *buf, size_t buflen);
bool blob_cell_object_path(const char *root, int32_t cell, const char *id,
                           char *buf, size_t buflen);
bool blob_cell_temp_path(const char *root, int32_t cell, const char *uuid,
                         char *buf, size_t buflen);
bool blob_cell_quarantine_path(const char *root, int32_t cell, const char *uuid,
                               char *buf, size_t buflen);
bool blob_object_path(const char *root, const char *id, char *buf, size_t buflen);
bool blob_temp_path(const char *root, const char *uuid, char *buf, size_t buflen);
bool blob_quarantine_path(const char *root, const char *uuid, char *buf, size_t buflen);
bool blob_unlock_path(const char *root, char *buf, size_t buflen);
bool blob_id_format(const unsigned char digest[32], char *id, size_t id_len);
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
bool blob_sweep_temp_dir(const BlobStoreConfig *store, const char *dirpath,
                         time_t now, bool missing_ok);
bool blob_sweep_cell_temps(const BlobStoreConfig *store, time_t now);
bool blob_sweep_temp(const BlobStoreConfig *store, time_t now);
void blob_stores_open(const BlobsConfig *blobs);
bool blob_store_is_ready(size_t index);

#include <src/blob/blob_repo.h>

typedef enum BlobCellKind {
    BLOB_CELL_OFF = 0,
    BLOB_CELL_READY,
    BLOB_CELL_DENIED
} BlobCellKind;

void blob_cell_reject(const char *store, int user_id, const char *claim_name);
BlobCellKind blob_cell_from_session(const json_t *session, const char *claim_name,
                                    int user_id, const char *store, int32_t *cell_out);
BlobCellKind blob_cell_for_database(const char *database, const json_t *session,
                                    int user_id, const char *store, int32_t *cell_out);
bool blob_cell_mount(const BlobStoreConfig *store, int32_t cell, bool create,
                     char *root_buf, size_t root_len, BlobStoreConfig *view,
                     const BlobStoreConfig **io);

#define BLOB_CONTENT_TYPE_MAX 500
#define BLOB_CREATED_AT_MAX 128
#define BLOB_TOKEN_TTL_SEC 900

typedef enum BlobStatus {
    BLOB_STATUS_ERROR = 0,
    BLOB_STATUS_OK,
    BLOB_STATUS_NOT_FOUND,
    BLOB_STATUS_CONFLICT,
    BLOB_STATUS_TOO_LARGE,
    BLOB_STATUS_LOW_SPACE,
    BLOB_STATUS_BUSY,
    BLOB_STATUS_DOWN,
    BLOB_STATUS_QUOTA
} BlobStatus;

#define BLOB_QUOTA_ERROR "quota exceeded"
#define BLOB_QUOTA_CODE "blob_cell_quota_exceeded"
#define BLOB_CELL_LEASE_SEC 30
#define BLOB_CELL_LOCK_WAIT_SEC 2
#define BLOB_QUOTA_LABEL_MAX 32

/* Operator quota query: bind INTEGER CELL_ID, one row, column quota_bytes.
 * The application supplies the SQL. Hydrogen does not ship that query. */
typedef struct BlobUsage {
    int64_t files;
    int64_t bytes;
    int64_t stored_bytes;
    bool has_quota;
    int64_t quota_bytes;
    char quota[BLOB_QUOTA_LABEL_MAX];
} BlobUsage;

/* -1 means no override. A value of 0 or more overrides the wait as
 * seconds times 1000. Any other negative is also no override.
 * Tests set 0 so the loop tries once. */
extern time_t blob_cell_lock_wait_sec;

int blob_cell_lock_lease_seconds(void);
int blob_cell_lock_wait_ms(void);
long long blob_cell_lock_now_ms(void);
void blob_cell_lock_sleep_ms(int ms);
extern long long (*blob_cell_lock_test_now_ms)(void);
extern void (*blob_cell_lock_test_sleep_ms)(int ms);

bool blob_format_binary_units(int64_t bytes, char *buf, size_t buflen);
bool blob_cell_usage(const BlobStoreConfig *store, int32_t cell, BlobUsage *out);
BlobStatus blob_cell_report(size_t store_index, const BlobStoreConfig *store,
                            const char *database, int32_t cell, BlobUsage *out);
BlobStatus blob_cell_lock_run(const char *database, int32_t cell,
                              char *owner, size_t owner_len,
                              bool monotonic, time_t deadline, int wait_ms);
BlobStatus blob_cell_lock_acquire(const char *database, int32_t cell,
                                  char *owner, size_t owner_len, time_t deadline);
BlobStatus blob_cell_lock_take(const char *database, int32_t cell,
                               char *owner, size_t owner_len);
bool blob_cell_lock_release(const char *database, int32_t cell, const char *owner);
BlobStatus blob_cell_lock_confirm(const char *database, int32_t cell, const char *owner);
BlobStatus blob_cell_quota_allow(const BlobStoreConfig *store, const char *database,
                                 int32_t cell, const char *id,
                                 const unsigned char *plain, size_t plain_len);
BlobStatus blob_cell_guard(const BlobStoreConfig *store, const char *database,
                           int32_t cell, const char *id,
                           const unsigned char *plain, size_t plain_len,
                           char *owner, size_t owner_len, bool *held);
BlobStatus blob_cell_register_writer(const char *database, const char *store_name,
                                     int32_t cell, const char *id, int byte_len,
                                     const char *content_type, bool *created);

typedef struct BlobResult {
    BlobStatus status;
    bool created;
    bool has_token;
    char id[BLOB_ID_TEXT_LEN + 1];
    int byte_len;
    char content_type[BLOB_CONTENT_TYPE_MAX + 1];
    char created_at[BLOB_CREATED_AT_MAX + 1];
    char store[BLOBS_NAME_MAX + 1];
    time_t expires_at;
    unsigned char *plain;
    size_t plain_len;
} BlobResult;

typedef struct BlobReader {
    ssize_t (*read)(void *user, void *buf, size_t len);
    void *user;
} BlobReader;

typedef int64_t (*blob_free_space_fn)(const char *root);
typedef void (*blob_inflight_hook_fn)(size_t index, void *user);

typedef enum BlobRowKind {
    BLOB_ROW_NONE = 0,
    BLOB_ROW_OK,
    BLOB_ROW_BAD
} BlobRowKind;

bool blob_magic_is(const unsigned char *plain, size_t plain_len,
                   const void *sig, size_t sig_len);
const char *blob_magic_brand(const unsigned char *plain, size_t plain_len);
const char *blob_magic_mime(const unsigned char *plain, size_t plain_len);
const char *blob_sniff_content_type(const unsigned char *plain, size_t plain_len);
bool blob_copy_text(char *dst, size_t dst_len, const char *src);
bool blob_inflight_acquire(size_t index, int max_concurrent);
void blob_inflight_release(size_t index);
void blob_inflight_note(size_t index);
BlobStatus blob_register_row(const char *database, const char *id, int byte_len,
                             const char *content_type, bool *created);
BlobStatus blob_register_scoped(const char *database, const char *store_name,
                                int32_t cell, const char *id, int byte_len,
                                const char *content_type, bool *created);
BlobStatus blob_load_plain(const BlobStoreConfig *store, const char *id, int byte_len,
                           unsigned char **out, size_t *out_len);
BlobRowKind blob_take_row(const json_t *data, char *id, size_t id_len,
                          int *byte_len, char *content_type, size_t type_len);
bool blob_copy_created_at(const json_t *data, char *dst, size_t dst_len);
BlobStatus blob_check_space(const BlobStoreConfig *store);
BlobStatus blob_accept_body(const BlobReader *body, int max_bytes,
                            unsigned char **out, size_t *out_len,
                            char id[BLOB_ID_TEXT_LEN + 1]);
int64_t blob_free_space(const char *root);
void blob_set_free_space_fn(blob_free_space_fn fn);
void blob_set_inflight_hook(blob_inflight_hook_fn hook, void *user);
void blob_result_free(BlobResult *result);
json_t *blob_json_field(const json_t *object, const char *name);
bool blob_json_int(const json_t *value, int *out);
BlobStatus blob_require_open(size_t index, const BlobStoreConfig *store);
void blob_result_bind(BlobResult *out, const BlobStoreConfig *store,
                      const char *id, int byte_len, const char *content_type,
                      bool created);
void blob_mark_absent(BlobResult *out, const BlobStoreConfig *store,
                      const char *id, int byte_len);

BlobStatus blob_put_in(size_t store_index, const BlobStoreConfig *store,
                       const char *database, const char *expected_id,
                       const BlobReader *body, BlobResult *out, int32_t cell);
BlobStatus blob_put(size_t store_index, const BlobStoreConfig *store,
                    const char *database, const char *expected_id,
                    const BlobReader *body, BlobResult *out);
BlobStatus blob_probe_in(size_t store_index, const BlobStoreConfig *store,
                         const char *database, const char *id, int byte_len,
                         bool writer, BlobResult *out, int32_t cell);
BlobStatus blob_probe(size_t store_index, const BlobStoreConfig *store,
                      const char *database, const char *id, int byte_len,
                      bool writer, BlobResult *out);
BlobStatus blob_get_in(size_t store_index, const BlobStoreConfig *store,
                       const char *database, const char *id, BlobResult *out,
                       int32_t cell);
BlobStatus blob_get(size_t store_index, const BlobStoreConfig *store,
                    const char *database, const char *id, BlobResult *out);

#define BLOB_PROBLEM_MISSING "missing"
#define BLOB_PROBLEM_LENGTH "wrong length"
#define BLOB_PROBLEM_TAG "bad tag"

typedef struct BlobReconcileRow {
    char id[BLOB_ID_TEXT_LEN + 1];
    int byte_len;
    char problem[16];
} BlobReconcileRow;

typedef struct BlobReconcileReport {
    BlobStatus status;
    BlobReconcileRow *rows;
    size_t count;
} BlobReconcileReport;

void blob_reconcile_free(BlobReconcileReport *report);
void blob_reconcile_take_list(const BlobRepoResult *result, void *user_data);
BlobStatus blob_reconcile_in(size_t store_index, const BlobStoreConfig *store,
                             const char *database, BlobReconcileReport *out,
                             int32_t cell);
BlobStatus blob_reconcile(size_t store_index, const BlobStoreConfig *store,
                          const char *database, BlobReconcileReport *out);

#endif /* HYDROGEN_BLOB_H */
