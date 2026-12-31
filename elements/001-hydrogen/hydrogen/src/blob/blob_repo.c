/*
 * Blob registry seam.
 *
 * Register and get build the typed JSON parameters and hand them to
 * the executor. The default executor submits QueryRef 181, 182, or
 * 183 to the caller's database queue. A unique-violation from the DB2 or
 * Firebird MERGE is success with created false, not a failed put.
 * The key is never logged. Query text is not logged.
 */

#include <src/hydrogen.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <src/api/conduit/query/query.h>
#include <src/blob/blob.h>

#define BLOB_REPO_TIMEOUT_SECONDS 30
#define BLOB_REPO_TYPE_MAX 500

static blob_repo_execute_fn g_blob_executor;
static BlobRepoHooks g_blob_hooks;

void blob_repo_set_executor(blob_repo_execute_fn executor) {
    g_blob_executor = executor;
}

blob_repo_execute_fn blob_repo_get_executor(void) {
    if (!g_blob_executor) {
        return blob_repo_default_execute;
    }
    return g_blob_executor;
}

void blob_repo_set_hooks(const BlobRepoHooks *hooks) {
    if (!hooks) {
        memset(&g_blob_hooks, 0, sizeof(g_blob_hooks));
        return;
    }
    g_blob_hooks = *hooks;
}

void blob_repo_invoke(blob_repo_callback_fn callback, void *user_data,
                      BlobRepoStatus status, const char *error_message,
                      json_t *data, int affected_rows) {
    BlobRepoResult result;

    result.status = status;
    result.error_message = error_message;
    result.data = data;
    result.affected_rows = affected_rows;
    if (callback) {
        callback(&result, user_data);
    }
}

void blob_repo_capture(const BlobRepoResult *result, void *user_data) {
    BlobRepoCapture *got = user_data;

    if (!got || !result) {
        return;
    }
    if (got->data) {
        json_decref(got->data);
        got->data = NULL;
    }
    got->called = true;
    got->status = result->status;
    got->affected_rows = result->affected_rows;
    if (result->data) {
        got->data = json_incref(result->data);
    }
}

void blob_repo_raw_clear(BlobRepoRaw *raw) {
    if (!raw) {
        return;
    }
    free(raw->error_message);
    free(raw->data_json);
    raw->error_message = NULL;
    raw->data_json = NULL;
    raw->status = BLOB_REPO_OK;
    raw->affected_rows = 0;
}

bool blob_repo_has_text(const char *haystack, const char *needle) {
    size_t nlen;

    if (!haystack || !needle) {
        return false;
    }
    nlen = strlen(needle);
    if (nlen == 0) {
        return false;
    }
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0;

        while (i < nlen) {
            char a = p[i];
            char b = needle[i];

            if (a >= 'A' && a <= 'Z') {
                a = (char)(a - 'A' + 'a');
            }
            if (b >= 'A' && b <= 'Z') {
                b = (char)(b - 'A' + 'a');
            }
            if (a == '\0' || a != b) {
                break;
            }
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

bool blob_repo_error_is_duplicate(const char *message) {
    static const char *const marks[] = {
        "23505",
        "2627",
        "2601",
        "sql0803",
        "duplicate key",
        "duplicate entry",
        "unique constraint",
        "unique key",
        "violation of primary",
        NULL
    };

    if (!message || message[0] == '\0') {
        return false;
    }
    for (size_t i = 0; marks[i] != NULL; i++) {
        if (blob_repo_has_text(message, marks[i])) {
            return true;
        }
    }
    return false;
}

bool blob_repo_execute_json(const char *database, int query_ref, json_t *params,
                            blob_repo_callback_fn callback, void *user_data) {
    char *text;
    bool ok;

    if (!params) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    text = json_dumps(params, JSON_COMPACT);
    json_decref(params);
    if (!text) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to serialize query parameters", NULL, 0);
        return false;
    }
    ok = blob_repo_get_executor()(database, query_ref, text, callback, user_data);
    free(text);
    return ok;
}

json_t *blob_repo_params(void) {
    json_t *root = json_object();
    json_t *strings = json_object();
    json_t *integers = json_object();
    json_t *booleans = json_object();

    if (!root || !strings || !integers || !booleans) {
        json_decref(root);
        json_decref(strings);
        json_decref(integers);
        json_decref(booleans);
        return NULL;
    }
    json_object_set_new(root, "STRING", strings);
    json_object_set_new(root, "INTEGER", integers);
    json_object_set_new(root, "BOOLEAN", booleans);
    return root;
}

bool blob_repo_register(const char *database, const char *id, int byte_len,
                        const char *content_type,
                        blob_repo_callback_fn callback, void *user_data) {
    json_t *params;
    json_t *strings;
    json_t *integers;

    if (!callback || !database || database[0] == '\0' || !blob_id_ok(id) ||
        byte_len < 1 || byte_len > BLOBS_MAX_BYTES_CEILING ||
        !content_type || content_type[0] == '\0' ||
        strlen(content_type) > BLOB_REPO_TYPE_MAX) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Blob register arguments are not usable", NULL, 0);
        return false;
    }
    params = blob_repo_params();
    if (!params) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    strings = json_object_get(params, "STRING");
    integers = json_object_get(params, "INTEGER");
    if (!strings || !integers ||
        json_object_set_new(strings, "ID", json_string(id)) != 0 ||
        json_object_set_new(integers, "BYTE_LEN", json_integer(byte_len)) != 0 ||
        json_object_set_new(strings, "CONTENT_TYPE", json_string(content_type)) != 0) {
        json_decref(params);
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    return blob_repo_execute_json(database, BLOB_QREF_REGISTER, params, callback, user_data);
}

bool blob_repo_get(const char *database, const char *id,
                   blob_repo_callback_fn callback, void *user_data) {
    json_t *params;
    json_t *strings;

    if (!callback || !database || database[0] == '\0' || !blob_id_ok(id)) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Blob get arguments are not usable", NULL, 0);
        return false;
    }
    params = blob_repo_params();
    if (!params) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    strings = json_object_get(params, "STRING");
    if (!strings || json_object_set_new(strings, "ID", json_string(id)) != 0) {
        json_decref(params);
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    return blob_repo_execute_json(database, BLOB_QREF_GET, params, callback, user_data);
}

bool blob_repo_list(const char *database, blob_repo_callback_fn callback,
                    void *user_data) {
    json_t *params;

    if (!callback || !database || database[0] == '\0') {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Blob list arguments are not usable", NULL, 0);
        return false;
    }
    params = blob_repo_params();
    if (!params) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    return blob_repo_execute_json(database, BLOB_QREF_LIST, params, callback, user_data);
}

bool blob_repo_cell_name_ok(const char *store) {
    size_t n;

    if (!store || store[0] == '\0') {
        return false;
    }
    n = strlen(store);
    return n >= 1 && n <= BLOBS_NAME_MAX;
}

bool blob_repo_cell_register(const char *database, const char *store, int32_t cell,
                             const char *id, int byte_len, const char *content_type,
                             blob_repo_callback_fn callback, void *user_data) {
    json_t *params;
    json_t *strings;
    json_t *integers;

    if (!callback || !database || database[0] == '\0' || !blob_repo_cell_name_ok(store) ||
        cell < 1 || !blob_id_ok(id) || byte_len < 1 || byte_len > BLOBS_MAX_BYTES_CEILING ||
        !content_type || content_type[0] == '\0' ||
        strlen(content_type) > BLOB_REPO_TYPE_MAX) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Blob cell register arguments are not usable", NULL, 0);
        return false;
    }
    params = blob_repo_params();
    if (!params) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    strings = json_object_get(params, "STRING");
    integers = json_object_get(params, "INTEGER");
    if (!strings || !integers ||
        json_object_set_new(strings, "STORE", json_string(store)) != 0 ||
        json_object_set_new(integers, "CELL_ID", json_integer(cell)) != 0 ||
        json_object_set_new(strings, "ID", json_string(id)) != 0 ||
        json_object_set_new(integers, "BYTE_LEN", json_integer(byte_len)) != 0 ||
        json_object_set_new(strings, "CONTENT_TYPE", json_string(content_type)) != 0) {
        json_decref(params);
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    return blob_repo_execute_json(database, BLOB_QREF_CELL_REGISTER, params, callback, user_data);
}

bool blob_repo_cell_get(const char *database, const char *store, int32_t cell,
                        const char *id, blob_repo_callback_fn callback, void *user_data) {
    json_t *params;
    json_t *strings;
    json_t *integers;

    if (!callback || !database || database[0] == '\0' || !blob_repo_cell_name_ok(store) ||
        cell < 1 || !blob_id_ok(id)) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Blob cell get arguments are not usable", NULL, 0);
        return false;
    }
    params = blob_repo_params();
    if (!params) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    strings = json_object_get(params, "STRING");
    integers = json_object_get(params, "INTEGER");
    if (!strings || !integers ||
        json_object_set_new(strings, "STORE", json_string(store)) != 0 ||
        json_object_set_new(integers, "CELL_ID", json_integer(cell)) != 0 ||
        json_object_set_new(strings, "ID", json_string(id)) != 0) {
        json_decref(params);
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    return blob_repo_execute_json(database, BLOB_QREF_CELL_GET, params, callback, user_data);
}

bool blob_repo_cell_list(const char *database, const char *store, int32_t cell,
                         blob_repo_callback_fn callback, void *user_data) {
    json_t *params;
    json_t *strings;
    json_t *integers;

    if (!callback || !database || database[0] == '\0' || !blob_repo_cell_name_ok(store) ||
        cell < 1) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Blob cell list arguments are not usable", NULL, 0);
        return false;
    }
    params = blob_repo_params();
    if (!params) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    strings = json_object_get(params, "STRING");
    integers = json_object_get(params, "INTEGER");
    if (!strings || !integers ||
        json_object_set_new(strings, "STORE", json_string(store)) != 0 ||
        json_object_set_new(integers, "CELL_ID", json_integer(cell)) != 0) {
        json_decref(params);
        blob_repo_invoke(callback, user_data, BLOB_REPO_INVALID_ARGS,
                         "Failed to build query parameters", NULL, 0);
        return false;
    }
    return blob_repo_execute_json(database, BLOB_QREF_CELL_LIST, params, callback, user_data);
}

bool blob_repo_fetch_live(const char *database, int query_ref,
                          const char *params_json, int timeout_seconds,
                          BlobRepoRaw *raw) {
    DatabaseQueue *queue = NULL;
    QueryCacheEntry *cache_entry = NULL;
    PendingResultManager *pending_mgr = NULL;
    PendingQueryResult *pending = NULL;
    QueryResult *query_result = NULL;
    char *query_id = NULL;
    char *sql = NULL;
    char *params = NULL;
    int timeout = timeout_seconds > 0 ? timeout_seconds : BLOB_REPO_TIMEOUT_SECONDS;
    bool ran = false;

    if (raw) {
        raw->status = BLOB_REPO_QUERY_ERROR;
        raw->error_message = NULL;
        raw->data_json = NULL;
        raw->affected_rows = 0;
    }
    if (!raw || !database || database[0] == '\0') {
        if (raw) {
            raw->status = BLOB_REPO_NO_DATABASE;
        }
        return false;
    }

    /*
     * One cleanup path. break leaves the frees at the bottom. It is
     * not a goto: the queue strings stay owned here until the waiter
     * has finished with them.
     */
    do {
        queue = g_blob_hooks.get_database
                    ? g_blob_hooks.get_database(global_queue_manager, database)
                    : database_queue_manager_get_database(global_queue_manager, database);
        if (!queue) {
            log_this(SR_BLOB, "Blobs registry database \"%s\" is not open", LOG_LEVEL_ERROR, 1, database);
            raw->status = BLOB_REPO_NO_DATABASE;
            break;
        }
        if (!queue->query_cache) {
            raw->status = BLOB_REPO_QUERY_NOT_FOUND;
            break;
        }
        cache_entry = g_blob_hooks.lookup
                          ? g_blob_hooks.lookup(queue->query_cache, query_ref, SR_BLOB)
                          : query_cache_lookup(queue->query_cache, query_ref, SR_BLOB);
        if (!cache_entry || !cache_entry->sql_template) {
            log_this(SR_BLOB, "Blobs QueryRef %d is not in the cache", LOG_LEVEL_ERROR, 1, query_ref);
            raw->status = BLOB_REPO_QUERY_NOT_FOUND;
            break;
        }
        if (cache_entry->timeout_seconds > 0) {
            timeout = cache_entry->timeout_seconds;
        }
        query_id = g_blob_hooks.query_id ? g_blob_hooks.query_id() : generate_query_id();
        sql = strdup(cache_entry->sql_template);
        if (params_json) {
            params = strdup(params_json);
        }
        if (!query_id || !sql || (params_json && !params)) {
            raw->status = BLOB_REPO_SUBMIT_FAILED;
            break;
        }

        pending_mgr = get_pending_result_manager();
        if (!pending_mgr) {
            raw->status = BLOB_REPO_SUBMIT_FAILED;
            break;
        }
        pending = pending_result_register(pending_mgr, query_id, timeout, SR_BLOB);
        if (!pending) {
            raw->status = BLOB_REPO_SUBMIT_FAILED;
            break;
        }

        {
            DatabaseQuery db_query;
            bool submitted;
            int waited;
            const char *queue_type = cache_entry->queue_type ? cache_entry->queue_type : "medium";

            memset(&db_query, 0, sizeof(db_query));
            db_query.query_id = query_id;
            db_query.query_template = sql;
            db_query.parameter_json = params;
            db_query.queue_type_hint = database_queue_type_from_string(queue_type);
            db_query.submitted_at = time(NULL);
            db_query.timeout_seconds = timeout;
            submitted = g_blob_hooks.submit
                            ? g_blob_hooks.submit(queue, &db_query)
                            : database_queue_submit_query(queue, &db_query);
            if (!submitted) {
                log_this(SR_BLOB, "Blobs could not submit QueryRef %d", LOG_LEVEL_ERROR, 1, query_ref);
                raw->status = BLOB_REPO_SUBMIT_FAILED;
                break;
            }
            waited = g_blob_hooks.wait ? g_blob_hooks.wait(pending, SR_BLOB)
                                       : pending_result_wait(pending, SR_BLOB);
            if (waited != 0) {
                log_this(SR_BLOB, "Blobs QueryRef %d timed out", LOG_LEVEL_ERROR, 1, query_ref);
                raw->status = BLOB_REPO_TIMEOUT;
                break;
            }
            query_result = g_blob_hooks.result ? g_blob_hooks.result(pending)
                                               : pending_result_get(pending);
            ran = true;
            raw->status = BLOB_REPO_OK;
            if (query_result) {
                raw->affected_rows = query_result->affected_rows;
                if (query_result->error_message) {
                    raw->error_message = strdup(query_result->error_message);
                }
                if (query_result->data_json && query_result->data_json[0] != '\0') {
                    raw->data_json = strdup(query_result->data_json);
                }
            }
        }
    } while (0);

    if (pending && pending_mgr) {
        pending_result_unregister(pending_mgr, pending, SR_BLOB);
    }
    free(query_id);
    free(sql);
    free(params);
    return ran;
}

bool blob_repo_default_execute(const char *database, int query_ref,
                               const char *params_json,
                               blob_repo_callback_fn callback, void *user_data) {
    BlobRepoRaw raw;
    json_t *data = NULL;
    bool answered;

    memset(&raw, 0, sizeof(raw));
    if (!database || database[0] == '\0') {
        blob_repo_invoke(callback, user_data, BLOB_REPO_NO_DATABASE,
                         "Blob database is not set", NULL, 0);
        return false;
    }
    answered = blob_repo_fetch_live(database, query_ref, params_json,
                                    BLOB_REPO_TIMEOUT_SECONDS, &raw);
    if (!answered) {
        blob_repo_invoke(callback, user_data, raw.status, raw.error_message, NULL, 0);
        blob_repo_raw_clear(&raw);
        return false;
    }
    if (raw.error_message && blob_repo_error_is_duplicate(raw.error_message)) {
        blob_repo_invoke(callback, user_data, BLOB_REPO_DUPLICATE, raw.error_message, NULL, 0);
        blob_repo_raw_clear(&raw);
        return true;
    }
    if (raw.error_message) {
        log_this(SR_BLOB, "Blobs QueryRef %d failed", LOG_LEVEL_ERROR, 1, query_ref);
        blob_repo_invoke(callback, user_data, BLOB_REPO_QUERY_ERROR, raw.error_message, NULL, 0);
        blob_repo_raw_clear(&raw);
        return false;
    }
    if (raw.data_json) {
        json_error_t err;

        data = json_loads(raw.data_json, 0, &err);
        if (!data) {
            log_this(SR_BLOB, "Blobs QueryRef %d returned unreadable JSON", LOG_LEVEL_ERROR, 1, query_ref);
            blob_repo_invoke(callback, user_data, BLOB_REPO_PARSE_ERROR,
                             "Failed to parse query result JSON", NULL, 0);
            blob_repo_raw_clear(&raw);
            return false;
        }
    }
    blob_repo_invoke(callback, user_data, BLOB_REPO_OK, NULL, data, raw.affected_rows);
    json_decref(data);
    blob_repo_raw_clear(&raw);
    return true;
}
