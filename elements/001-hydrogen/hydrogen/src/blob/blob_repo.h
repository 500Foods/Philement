/*
 * Blob registry seam.
 *
 * QueryRef 181 inserts a row. QueryRef 182 reads one row.
 * QueryRef 183 lists id and byte_len for reconcile. It has no parameters.
 * The executor is replaceable so Unity does not need a live engine.
 * The database name is the caller's, not a field on the store.
 */

#ifndef HYDROGEN_BLOB_REPO_H
#define HYDROGEN_BLOB_REPO_H

#include <src/database/database.h>
#include <src/database/database_cache.h>
#include <src/database/database_pending.h>
#include <src/database/dbqueue/dbqueue.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <jansson.h>

#define BLOB_QREF_REGISTER 181
#define BLOB_QREF_GET 182
#define BLOB_QREF_LIST 183
#define BLOB_QREF_CELL_REGISTER 185
#define BLOB_QREF_CELL_GET 186
#define BLOB_QREF_CELL_LIST 187
#define BLOB_QREF_CELL_LOCK_ENSURE 188
#define BLOB_QREF_CELL_LOCK_ACQUIRE 189
#define BLOB_QREF_CELL_LOCK_RELEASE 190
#define BLOB_QREF_CELL_LOCK_READ 191

typedef enum BlobRepoStatus {
    BLOB_REPO_OK = 0,
    BLOB_REPO_INVALID_ARGS,
    BLOB_REPO_NO_DATABASE,
    BLOB_REPO_QUERY_NOT_FOUND,
    BLOB_REPO_SUBMIT_FAILED,
    BLOB_REPO_TIMEOUT,
    BLOB_REPO_QUERY_ERROR,
    BLOB_REPO_PARSE_ERROR,
    BLOB_REPO_DUPLICATE
} BlobRepoStatus;

typedef struct BlobRepoResult {
    BlobRepoStatus status;
    const char *error_message;
    json_t *data;
    int affected_rows;
} BlobRepoResult;

typedef struct BlobRepoCapture {
    bool called;
    BlobRepoStatus status;
    int affected_rows;
    json_t *data;
} BlobRepoCapture;

typedef void (*blob_repo_callback_fn)(const BlobRepoResult *result, void *user_data);

/*
 * database is the caller's database name. params_json is the typed
 * parameter object (STRING / INTEGER / BOOLEAN). The callback runs
 * before the executor returns. data is borrowed for that call only.
 */
typedef bool (*blob_repo_execute_fn)(const char *database,
                                    int query_ref,
                                    const char *params_json,
                                    blob_repo_callback_fn callback,
                                    void *user_data);

/*
 * A NULL member uses the real queue function. Unity sets members so
 * the default executor can finish without waiting on an engine.
 * Copy is taken. Pass NULL to clear.
 */
typedef struct BlobRepoHooks {
    DatabaseQueue *(*get_database)(const DatabaseQueueManager *manager, const char *name);
    QueryCacheEntry *(*lookup)(const QueryTableCache *cache, int query_ref, const char *label);
    char *(*query_id)(void);
    bool (*submit)(const DatabaseQueue *queue, const DatabaseQuery *query);
    int (*wait)(const PendingQueryResult *pending, const char *label);
    QueryResult *(*result)(const PendingQueryResult *pending);
} BlobRepoHooks;

void blob_repo_set_executor(blob_repo_execute_fn executor);
blob_repo_execute_fn blob_repo_get_executor(void);
void blob_repo_set_hooks(const BlobRepoHooks *hooks);

void blob_repo_invoke(blob_repo_callback_fn callback, void *user_data,
                      BlobRepoStatus status, const char *error_message,
                      json_t *data, int affected_rows);
void blob_repo_capture(const BlobRepoResult *result, void *user_data);

bool blob_repo_has_text(const char *haystack, const char *needle);
bool blob_repo_error_is_duplicate(const char *message);

typedef struct BlobRepoRaw {
    BlobRepoStatus status;
    char *error_message;
    char *data_json;
    int affected_rows;
} BlobRepoRaw;

void blob_repo_raw_clear(BlobRepoRaw *raw);
bool blob_repo_fetch_live(const char *database, int query_ref,
                          const char *params_json, int timeout_seconds,
                          BlobRepoRaw *raw);
bool blob_repo_default_execute(const char *database, int query_ref,
                               const char *params_json,
                               blob_repo_callback_fn callback, void *user_data);

json_t *blob_repo_params(void);
bool blob_repo_execute_json(const char *database, int query_ref, json_t *params,
                            blob_repo_callback_fn callback, void *user_data);
bool blob_repo_register(const char *database, const char *id, int byte_len,
                        const char *content_type,
                        blob_repo_callback_fn callback, void *user_data);
bool blob_repo_get(const char *database, const char *id,
                   blob_repo_callback_fn callback, void *user_data);
bool blob_repo_list(const char *database, blob_repo_callback_fn callback,
                    void *user_data);
bool blob_repo_cell_name_ok(const char *store);
bool blob_repo_cell_register(const char *database, const char *store, int32_t cell,
                             const char *id, int byte_len, const char *content_type,
                             blob_repo_callback_fn callback, void *user_data);
bool blob_repo_cell_get(const char *database, const char *store, int32_t cell,
                        const char *id, blob_repo_callback_fn callback, void *user_data);
bool blob_repo_cell_list(const char *database, const char *store, int32_t cell,
                         blob_repo_callback_fn callback, void *user_data);

#endif /* HYDROGEN_BLOB_REPO_H */
