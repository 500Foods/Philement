/*
 * Blob cell claim and per-request store view.
 *
 * Cell 0 is the legacy layout. A positive cell is <root>/<cell>/.
 * The view's Root points at that directory for publish and reads.
 * Unlock and free-space checks stay on the caller's original store.
 * A missing cell is a valid view and is not created unless create is set.
 */

#include <src/hydrogen.h>

#include <limits.h>
#include <string.h>
#include <sys/stat.h>

#include <src/blob/blob.h>
#include <src/config/config_databases.h>
#include <src/scripting/scripting_session.h>

void blob_cell_reject(const char *store, int user_id, const char *claim_name) {
    const char *label = store && store[0] != '\0' ? store : "(none)";
    const char *claim = claim_name && claim_name[0] != '\0' ? claim_name : "(none)";

    log_this(SR_BLOB, "Blobs store \"%s\" account %d claim %s rejected",
             LOG_LEVEL_ALERT, 3, label, user_id, claim);
}

BlobCellKind blob_cell_from_session(const json_t *session, const char *claim_name,
                                    int user_id, const char *store, int32_t *cell_out) {
    json_t *value;
    json_int_t raw;

    if (cell_out) {
        *cell_out = 0;
    }
    if (!claim_name || claim_name[0] == '\0') {
        return BLOB_CELL_OFF;
    }
    if (!json_is_object(session)) {
        blob_cell_reject(store, user_id, claim_name);
        return BLOB_CELL_DENIED;
    }
    value = json_object_get(session, claim_name);
    if (!json_is_integer(value)) {
        blob_cell_reject(store, user_id, claim_name);
        return BLOB_CELL_DENIED;
    }
    raw = json_integer_value(value);
    if (raw < 1 || raw > (json_int_t)INT32_MAX) {
        blob_cell_reject(store, user_id, claim_name);
        return BLOB_CELL_DENIED;
    }
    if (cell_out) {
        *cell_out = (int32_t)raw;
    }
    return BLOB_CELL_READY;
}

BlobCellKind blob_cell_for_database(const char *database, const json_t *session,
                                    int user_id, const char *store, int32_t *cell_out) {
    const DatabaseConnection *conn;

    if (cell_out) {
        *cell_out = 0;
    }
    if (!database || database[0] == '\0') {
        return BLOB_CELL_OFF;
    }
    conn = scripting_claim_connection(database);
    if (!conn || !conn->blob_cell || conn->blob_cell[0] == '\0') {
        return BLOB_CELL_OFF;
    }
    return blob_cell_from_session(session, conn->blob_cell, user_id, store, cell_out);
}

bool blob_cell_mount(const BlobStoreConfig *store, int32_t cell, bool create,
                     char *root_buf, size_t root_len, BlobStoreConfig *view,
                     const BlobStoreConfig **io) {
    char name[16];

    if (!store || !io) {
        return false;
    }
    if (cell == 0) {
        *io = store;
        return true;
    }
    if (cell < 0 || !root_buf || root_len == 0 || !view) {
        return false;
    }
    if (!blob_cell_name(cell, name, sizeof(name)) ||
        !blob_join(root_buf, root_len, store->Root, name)) {
        return false;
    }
    if (create && !blob_mkdir_mode(root_buf, store->DirMode)) {
        return false;
    }
    if (!blob_cell_root(store->Root, cell, root_buf, root_len)) {
        return false;
    }
    *view = *store;
    view->Root = root_buf;
    *io = view;
    return true;
}

BlobStatus blob_register_scoped(const char *database, const char *store_name,
                                int32_t cell, const char *id, int byte_len,
                                const char *content_type, bool *created) {
    BlobRepoCapture cap;

    memset(&cap, 0, sizeof(cap));
    if (created) {
        *created = false;
    }
    if (cell <= 0) {
        blob_repo_register(database, id, byte_len, content_type, blob_repo_capture, &cap);
    } else if (!blob_repo_cell_name_ok(store_name)) {
        return BLOB_STATUS_ERROR;
    } else {
        blob_repo_cell_register(database, store_name, cell, id, byte_len, content_type,
                                blob_repo_capture, &cap);
    }
    if (!cap.called) {
        return BLOB_STATUS_ERROR;
    }
    if (cap.status == BLOB_REPO_DUPLICATE ||
        (cap.status == BLOB_REPO_OK && cap.affected_rows <= 0)) {
        json_decref(cap.data);
        return BLOB_STATUS_OK;
    }
    if (cap.status == BLOB_REPO_OK && cap.affected_rows > 0) {
        json_decref(cap.data);
        if (created) {
            *created = true;
        }
        return BLOB_STATUS_OK;
    }
    json_decref(cap.data);
    return BLOB_STATUS_ERROR;
}
