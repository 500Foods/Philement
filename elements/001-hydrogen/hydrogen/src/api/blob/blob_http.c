/*
 * Blob HTTP adapter.
 *
 * Serve is what Unity calls. The MHD handler only reads the request,
 * checks the JWT, and queues the response. A large put is rejected
 * before blob_put runs when the token does not match.
 */

#include <src/hydrogen.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <src/api/api_utils.h>
#include <src/api/blob/blob_api.h>
#include <src/api/blob/blob_signed.h>
#include <src/api/conduit/helpers/auth_jwt_helper.h>
#include <src/api/conduit/helpers/claim_params.h>

typedef struct BlobApiMem {
    const unsigned char *data;
    size_t len;
    size_t off;
} BlobApiMem;

void blob_api_response_free(BlobApiResponse *response) {
    if (!response) {
        return;
    }
    json_decref(response->json);
    response->json = NULL;
    if (response->bytes && response->nbytes > 0) {
        explicit_bzero(response->bytes, response->nbytes);
    }
    free(response->bytes);
    response->bytes = NULL;
    response->nbytes = 0;
}

void blob_api_fail(BlobApiResponse *out, unsigned int status, const char *reason) {
    json_t *obj;

    if (!out) {
        return;
    }
    blob_api_response_free(out);
    out->status = status;
    obj = json_object();
    if (!obj) {
        return;
    }
    json_object_set_new(obj, "error", json_string(reason ? reason : "error"));
    out->json = obj;
}

void blob_api_fail_mismatch(BlobApiResponse *out) {
    json_t *obj;

    if (!out) {
        return;
    }
    blob_api_response_free(out);
    out->status = MHD_HTTP_FORBIDDEN;
    obj = json_object();
    if (!obj) {
        return;
    }
    json_object_set_new(obj, "error", json_string(CONDUIT_CLAIM_MISMATCH_ERROR));
    json_object_set_new(obj, "code", json_string(CONDUIT_CLAIM_MISMATCH_CODE));
    out->json = obj;
}

void blob_api_fail_quota(BlobApiResponse *out) {
    json_t *obj;

    if (!out) {
        return;
    }
    blob_api_response_free(out);
    out->status = MHD_HTTP_INSUFFICIENT_STORAGE;
    obj = json_object();
    if (!obj) {
        return;
    }
    json_object_set_new(obj, "error", json_string(BLOB_QUOTA_ERROR));
    json_object_set_new(obj, "code", json_string(BLOB_QUOTA_CODE));
    out->json = obj;
}

void blob_api_from_status(BlobApiResponse *out, BlobStatus status) {
    unsigned int http = MHD_HTTP_INTERNAL_SERVER_ERROR;
    const char *reason;

    if (status == BLOB_STATUS_QUOTA) {
        blob_api_fail_quota(out);
        return;
    }
    if (status == BLOB_STATUS_NOT_FOUND) {
        http = MHD_HTTP_NOT_FOUND;
    } else if (status == BLOB_STATUS_CONFLICT) {
        http = MHD_HTTP_CONFLICT;
    } else if (status == BLOB_STATUS_TOO_LARGE) {
        http = MHD_HTTP_CONTENT_TOO_LARGE;
    } else if (status == BLOB_STATUS_LOW_SPACE) {
        http = MHD_HTTP_INSUFFICIENT_STORAGE;
    } else if (status == BLOB_STATUS_BUSY || status == BLOB_STATUS_DOWN) {
        http = MHD_HTTP_SERVICE_UNAVAILABLE;
    }
    reason = status == BLOB_STATUS_BUSY ? "busy" : blob_api_reason(http);
    blob_api_fail(out, http, reason);
}

ssize_t blob_api_mem_read(void *user, void *buf, size_t len) {
    BlobApiMem *mem = user;
    size_t n;

    if (!mem || !buf) {
        return -1;
    }
    if (mem->off >= mem->len || len == 0) {
        return 0;
    }
    n = mem->len - mem->off;
    if (n > len) {
        n = len;
    }
    memcpy(buf, mem->data + mem->off, n);
    mem->off += n;
    return (ssize_t)n;
}

void blob_api_success_json(BlobApiResponse *out, const BlobResult *result) {
    json_t *obj;

    if (!out || !result) {
        return;
    }
    obj = json_object();
    if (!obj) {
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    json_object_set_new(obj, "id", json_string(result->id));
    json_object_set_new(obj, "byte_len", json_integer(result->byte_len));
    json_object_set_new(obj, "content_type", json_string(result->content_type));
    json_object_set_new(obj, "created", result->created ? json_true() : json_false());
    out->status = MHD_HTTP_OK;
    out->json = obj;
}

void blob_api_do_probe(const BlobStoreConfig *store, size_t index, const BlobApiCall *call,
                       time_t now, BlobApiResponse *out) {
    BlobResult result;
    char id[BLOB_ID_TEXT_LEN + 1];
    char token[BLOB_API_TOKEN_MAX];
    int byte_len = 0;
    bool writer;
    json_t *obj;

    (void)now;
    memset(&result, 0, sizeof(result));
    if (!blob_api_read_probe(call->body, call->body_len, id, sizeof(id), &byte_len)) {
        blob_api_fail(out, MHD_HTTP_BAD_REQUEST, "bad request");
        return;
    }
    writer = blob_api_role_listed(store->WriteRoles, call->roles);
    if ((call->cell > 0
            ? blob_probe_in(index, store, call->database, id, byte_len, writer, &result,
                            call->cell)
            : blob_probe(index, store, call->database, id, byte_len, writer, &result))
        != result.status) {
        blob_result_free(&result);
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    if (result.status == BLOB_STATUS_OK) {
        blob_api_success_json(out, &result);
        blob_result_free(&result);
        return;
    }
    if (result.status != BLOB_STATUS_NOT_FOUND) {
        blob_api_from_status(out, result.status);
        blob_result_free(&result);
        return;
    }
    obj = json_object();
    if (!obj) {
        blob_result_free(&result);
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    json_object_set_new(obj, "id", json_string(result.id));
    json_object_set_new(obj, "byte_len", json_integer(result.byte_len));
    if (result.has_token &&
        (call->cell > 0
            ? blob_api_token_sign_for(call->database, call->cell, call->secret, result.store,
                                      result.id, result.byte_len, result.expires_at,
                                      token, sizeof(token))
            : blob_api_token_sign(call->secret, result.store, result.id, result.byte_len,
                                  result.expires_at, token, sizeof(token)))) {
        json_object_set_new(obj, "token", json_string(token));
        json_object_set_new(obj, "expires_at", json_integer((json_int_t)result.expires_at));
        explicit_bzero(token, sizeof(token));
    }
    out->status = MHD_HTTP_NOT_FOUND;
    out->json = obj;
    blob_result_free(&result);
}

void blob_api_do_get(const BlobStoreConfig *store, size_t index, const BlobApiCall *call,
                     const char *id, bool info, BlobApiResponse *out) {
    BlobResult result;
    json_t *obj;

    memset(&result, 0, sizeof(result));
    if ((call->cell > 0
            ? blob_get_in(index, store, call->database, id, &result, call->cell)
            : blob_get(index, store, call->database, id, &result)) != result.status) {
        blob_result_free(&result);
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    if (result.status != BLOB_STATUS_OK) {
        blob_api_from_status(out, result.status);
        blob_result_free(&result);
        return;
    }
    if (!info) {
        out->status = MHD_HTTP_OK;
        out->bytes = result.plain;
        out->nbytes = result.plain_len;
        result.plain = NULL;
        result.plain_len = 0;
        if (!blob_copy_text(out->content_type, sizeof(out->content_type), result.content_type)) {
            blob_copy_text(out->content_type, sizeof(out->content_type), "application/octet-stream");
        }
        blob_result_free(&result);
        return;
    }
    obj = json_object();
    if (!obj) {
        blob_result_free(&result);
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    json_object_set_new(obj, "id", json_string(result.id));
    json_object_set_new(obj, "byte_len", json_integer(result.byte_len));
    json_object_set_new(obj, "content_type", json_string(result.content_type));
    json_object_set_new(obj, "created_at", json_string(result.created_at));
    out->status = MHD_HTTP_OK;
    out->json = obj;
    blob_result_free(&result);
}

void blob_api_do_put(const BlobStoreConfig *store, size_t index, const BlobApiCall *call,
                     const char *id, time_t now, BlobApiResponse *out) {
    BlobResult result;
    BlobApiMem mem;
    BlobReader reader;

    memset(&result, 0, sizeof(result));
    if (!blob_api_role_listed(store->WriteRoles, call->roles)) {
        blob_api_fail(out, MHD_HTTP_FORBIDDEN, "forbidden");
        return;
    }
    if (!call->body || call->body_len == 0) {
        blob_api_fail(out, MHD_HTTP_BAD_REQUEST, "bad request");
        return;
    }
    if (store->MaxBytes < 1 || call->body_len > (size_t)store->MaxBytes ||
        call->body_len > (size_t)INT_MAX) {
        blob_api_fail(out, MHD_HTTP_CONTENT_TOO_LARGE, "too large");
        return;
    }
    if ((int)call->body_len >= store->ProbeMinBytes &&
        !(call->cell > 0
            ? blob_api_token_accept_for(call->database, call->cell, call->secret, store->Name,
                                        id, (int)call->body_len, call->blob_token, now)
            : blob_api_token_accept(call->secret, store->Name, id, (int)call->body_len,
                                    call->blob_token, now))) {
        blob_api_fail(out, MHD_HTTP_FORBIDDEN, "forbidden");
        return;
    }
    memset(&mem, 0, sizeof(mem));
    mem.data = call->body;
    mem.len = call->body_len;
    reader.read = blob_api_mem_read;
    reader.user = &mem;
    if ((call->cell > 0
            ? blob_put_in(index, store, call->database, id, &reader, &result, call->cell)
            : blob_put(index, store, call->database, id, &reader, &result)) != result.status) {
        blob_result_free(&result);
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    if (result.status != BLOB_STATUS_OK) {
        blob_api_from_status(out, result.status);
        blob_result_free(&result);
        return;
    }
    blob_api_success_json(out, &result);
    blob_result_free(&result);
}

void blob_api_do_reconcile(const BlobStoreConfig *store, size_t index,
                           const BlobApiCall *call, BlobApiResponse *out) {
    BlobReconcileReport report;
    json_t *rows;
    size_t i;

    if (!out) {
        return;
    }
    memset(&report, 0, sizeof(report));
    if (!store || !call) {
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    if (!blob_api_role_listed(store->AdminRoles, call->roles)) {
        blob_api_fail(out, MHD_HTTP_FORBIDDEN, "forbidden");
        return;
    }
    if ((call->cell > 0
            ? blob_reconcile_in(index, store, call->database, &report, call->cell)
            : blob_reconcile(index, store, call->database, &report)) != report.status) {
        blob_reconcile_free(&report);
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    if (report.status != BLOB_STATUS_OK) {
        blob_api_from_status(out, report.status);
        blob_reconcile_free(&report);
        return;
    }
    rows = json_array();
    if (!rows) {
        blob_reconcile_free(&report);
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    for (i = 0; i < report.count; i++) {
        const BlobReconcileRow *row = &report.rows[i];
        json_t *obj = json_object();

        if (!obj) {
            json_decref(rows);
            blob_reconcile_free(&report);
            blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
            return;
        }
        if (json_object_set_new(obj, "id", json_string(row->id)) != 0 ||
            json_object_set_new(obj, "byte_len", json_integer(row->byte_len)) != 0 ||
            json_object_set_new(obj, "problem", json_string(row->problem)) != 0) {
            json_decref(obj);
            json_decref(rows);
            blob_reconcile_free(&report);
            blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
            return;
        }
        if (json_array_append_new(rows, obj) != 0) {
            json_decref(rows);
            blob_reconcile_free(&report);
            blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
            return;
        }
    }
    out->status = MHD_HTTP_OK;
    out->json = rows;
    blob_reconcile_free(&report);
}

void blob_api_do_usage(const BlobStoreConfig *store, size_t index, const BlobApiCall *call,
                       BlobApiResponse *out) {
    BlobUsage usage;
    json_t *obj;
    BlobStatus status;

    memset(&usage, 0, sizeof(usage));
    status = blob_cell_report(index, store, call->database, call->cell, &usage);
    if (status != BLOB_STATUS_OK) {
        blob_api_from_status(out, status);
        return;
    }
    obj = json_object();
    if (!obj) {
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    json_object_set_new(obj, "store", json_string(store->Name ? store->Name : ""));
    json_object_set_new(obj, "cell", json_integer(call->cell));
    json_object_set_new(obj, "files", json_integer((json_int_t)usage.files));
    json_object_set_new(obj, "bytes", json_integer((json_int_t)usage.bytes));
    json_object_set_new(obj, "stored_bytes", json_integer((json_int_t)usage.stored_bytes));
    if (usage.has_quota) {
        json_object_set_new(obj, "quota_bytes", json_integer((json_int_t)usage.quota_bytes));
        if (usage.quota[0] != '\0') {
            json_object_set_new(obj, "quota", json_string(usage.quota));
        }
    }
    out->status = MHD_HTTP_OK;
    out->json = obj;
}

void blob_api_serve(const BlobsConfig *blobs, const BlobApiCall *call, BlobApiResponse *out) {
    BlobApiRoute route;
    size_t index = 0;
    const BlobStoreConfig *store;
    time_t now;

    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (call && call->cell > 0) {
        out->private_cache = true;
    }
    if (!blobs || !call) {
        blob_api_fail(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    if (!blob_api_parse(call->path, &route)) {
        blob_api_fail(out, MHD_HTTP_NOT_FOUND, "not found");
        return;
    }
    if (!blob_api_method_ok(route.kind, call->method)) {
        blob_api_fail(out, MHD_HTTP_METHOD_NOT_ALLOWED, "method");
        return;
    }
    if (!call->database || call->database[0] == '\0') {
        blob_api_fail(out, MHD_HTTP_UNAUTHORIZED, "unauthorized");
        return;
    }
    if (!blob_api_find_store(blobs, route.store, &index)) {
        blob_api_fail(out, MHD_HTTP_NOT_FOUND, "not found");
        return;
    }
    store = &blobs->Stores[index];
    now = call->now > 0 ? call->now : time(NULL);
    if (route.kind == BLOB_API_RECONCILE) {
        blob_api_do_reconcile(store, index, call, out);
        return;
    }
    if (route.kind == BLOB_API_PROBE) {
        blob_api_do_probe(store, index, call, now, out);
        return;
    }
    if (route.kind == BLOB_API_USAGE) {
        blob_api_do_usage(store, index, call, out);
        return;
    }
    if (route.kind == BLOB_API_INFO || strcmp(call->method, "GET") == 0) {
        blob_api_do_get(store, index, call, route.id, route.kind == BLOB_API_INFO, out);
        return;
    }
    blob_api_do_put(store, index, call, route.id, now, out);
}

void blob_upload_clear(BlobUpload *up) {
    if (!up) {
        return;
    }
    if (up->data && up->len > 0) {
        explicit_bzero(up->data, up->len);
    }
    free(up->data);
    up->data = NULL;
    up->len = 0;
    up->cap = 0;
}

BlobUpload *blob_upload_begin(size_t max_bytes, time_t now) {
    BlobUpload *up = calloc(1, sizeof(*up));

    if (!up) {
        return NULL;
    }
    up->magic = BLOB_UPLOAD_MAGIC;
    up->max_bytes = max_bytes;
    up->now = now;
    return up;
}

bool blob_upload_add(BlobUpload *up, const void *bytes, size_t len) {
    unsigned char *grown;

    if (!up || up->magic != BLOB_UPLOAD_MAGIC) {
        return false;
    }
    if (up->fail != 0) {
        return true;
    }
    if (len == 0) {
        return true;
    }
    if (!bytes || up->max_bytes == 0 || len > up->max_bytes || up->len > up->max_bytes - len) {
        blob_upload_clear(up);
        up->fail = MHD_HTTP_CONTENT_TOO_LARGE;
        return true;
    }
    if (up->len + len > up->cap) {
        size_t cap = up->cap == 0 ? 4096 : up->cap * 2;
        if (cap < up->len + len) {
            cap = up->len + len;
        }
        if (cap > up->max_bytes) {
            cap = up->max_bytes;
        }
        grown = realloc(up->data, cap == 0 ? 1 : cap);
        if (!grown) {
            blob_upload_clear(up);
            up->fail = MHD_HTTP_INTERNAL_SERVER_ERROR;
            return true;
        }
        up->data = grown;
        up->cap = cap;
    }
    memcpy(up->data + up->len, bytes, len);
    up->len += len;
    return true;
}

unsigned int blob_upload_arm(BlobUpload *up, const BlobStoreConfig *store,
                             const char *secret, const char *id, const char *roles,
                             const char *token, const char *content_length) {
    long long length = 0;
    unsigned int status = 0;

    if (!up || !store || !store->Name) {
        return MHD_HTTP_INTERNAL_SERVER_ERROR;
    }
    if (!blob_api_role_listed(store->WriteRoles, roles)) {
        status = MHD_HTTP_FORBIDDEN;
    } else if (content_length) {
        if (!blob_api_content_length(content_length, &length)) {
            status = MHD_HTTP_BAD_REQUEST;
        } else if (length == 0 || store->MaxBytes < 1) {
            status = length == 0 ? MHD_HTTP_BAD_REQUEST : MHD_HTTP_CONTENT_TOO_LARGE;
        } else if (length > store->MaxBytes) {
            status = MHD_HTTP_CONTENT_TOO_LARGE;
        } else if (length >= store->ProbeMinBytes &&
                   !(up->cell > 0
                        ? blob_api_token_accept_for(up->database, up->cell, secret, store->Name,
                                                   id, (int)length, token, up->now)
                        : blob_api_token_accept(secret, store->Name, id, (int)length, token,
                                                up->now))) {
            status = MHD_HTTP_FORBIDDEN;
        }
    }
    if (status != 0 && up->fail == 0) {
        up->fail = status;
    }
    return status;
}

bool blob_upload_release(void **con_cls) {
    BlobUpload *up;

    if (!con_cls || !*con_cls) {
        return false;
    }
    up = *con_cls;
    if (up->magic != BLOB_UPLOAD_MAGIC) {
        return false;
    }
    blob_upload_clear(up);
    if (up->token) {
        explicit_bzero(up->token, strlen(up->token));
    }
    if (up->secret) {
        explicit_bzero(up->secret, strlen(up->secret));
    }
    free(up->token);
    free(up->secret);
    free(up->database);
    free(up->roles);
    explicit_bzero(up, sizeof(*up));
    free(up);
    *con_cls = NULL;
    return true;
}

enum MHD_Result blob_api_queue(struct MHD_Connection *connection, BlobApiResponse *response) {
    struct MHD_Response *raw = NULL;
    enum MHD_Result queued;
    const char *type;

    if (!connection || !response) {
        return MHD_NO;
    }
    if (response->bytes) {
        raw = MHD_create_response_from_buffer(response->nbytes, response->bytes, MHD_RESPMEM_MUST_COPY);
        type = response->content_type[0] != '\0' ? response->content_type : "application/octet-stream";
    } else {
        char *text = NULL;

        if (response->json) {
            text = json_dumps(response->json, JSON_COMPACT);
        }
        if (!text) {
            text = strdup("{\"error\":\"error\"}");
        }
        if (!text) {
            return MHD_NO;
        }
        raw = MHD_create_response_from_buffer(strlen(text), text, MHD_RESPMEM_MUST_FREE);
        type = "application/json";
        if (!raw) {
            free(text);
        }
    }
    if (!raw) {
        return MHD_NO;
    }
    MHD_add_response_header(raw, "Content-Type", type);
    if (response->private_cache) {
        MHD_add_response_header(raw, "Cache-Control", "private, no-store");
    }
    api_add_cors_headers(raw, connection);
    api_add_configured_headers(raw);
    queued = MHD_queue_response(connection, response->status, raw);
    MHD_destroy_response(raw);
    return queued;
}

enum MHD_Result blob_api_finish(struct MHD_Connection *connection, BlobApiResponse *response) {
    enum MHD_Result queued = blob_api_queue(connection, response);

    blob_api_response_free(response);
    return queued;
}

bool blob_api_immediate(BlobApiKind kind, const char *method) {
    if (!method) {
        return false;
    }
    if (kind == BLOB_API_PROBE || kind == BLOB_API_RECONCILE) {
        return strcmp(method, "POST") == 0;
    }
    if (kind == BLOB_API_INFO || kind == BLOB_API_OBJECT || kind == BLOB_API_USAGE) {
        return strcmp(method, "GET") == 0;
    }
    return false;
}

bool blob_api_copy_claim(char **dst, const char *src, bool required) {
    if (!dst) {
        return false;
    }
    *dst = NULL;
    if (!src || src[0] == '\0') {
        return !required;
    }
    *dst = strdup(src);
    return *dst != NULL;
}

enum MHD_Result blob_api_handle_immediate(struct MHD_Connection *connection, const char *method,
                                          void **con_cls, const char *path) {
    jwt_validation_result_t jwt;
    BlobApiCall call;
    BlobApiResponse response;
    BlobApiRoute route;
    const char *auth;
    const unsigned char *body = NULL;
    size_t body_len = 0;
    bool probe;

    memset(&response, 0, sizeof(response));
    memset(&call, 0, sizeof(call));
    memset(&jwt, 0, sizeof(jwt));
    probe = blob_api_is_probe_path(path);
    auth = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Authorization");
    if (!extract_and_validate_jwt(auth, &jwt) || !jwt.claims || !jwt.claims->database) {
        if (jwt.claims) {
            free_jwt_claims(jwt.claims);
        }
        if (probe) {
            api_free_post_buffer(con_cls);
        }
        blob_api_fail(&response, MHD_HTTP_UNAUTHORIZED, "unauthorized");
        return blob_api_finish(connection, &response);
    }
    if (probe && con_cls && *con_cls) {
        ApiPostBuffer *buffer = *con_cls;

        if (buffer->magic == API_POST_BUFFER_MAGIC && buffer->data && buffer->size > 0) {
            body = (const unsigned char *)buffer->data;
            body_len = buffer->size;
        }
    }
    call.method = method;
    call.path = path;
    call.database = jwt.claims->database;
    call.roles = jwt.claims->roles;
    call.secret = app_config->api.jwt_secret;
    call.body = body;
    call.body_len = body_len;
    call.now = time(NULL);
    call.user_id = jwt.claims->user_id;
    if (blob_api_parse(path, &route)) {
        size_t index = 0;

        if (blob_api_find_store(&app_config->blobs, route.store, &index)) {
            int32_t cell = 0;
            BlobCellKind kind = blob_cell_for_database(jwt.claims->database,
                                                       jwt.claims->session,
                                                       jwt.claims->user_id,
                                                       route.store, &cell);

            if (kind == BLOB_CELL_DENIED) {
                blob_api_fail_mismatch(&response);
                response.private_cache = true;
                free_jwt_claims(jwt.claims);
                if (probe) {
                    api_free_post_buffer(con_cls);
                }
                return blob_api_finish(connection, &response);
            }
            call.cell = cell;
        }
    }
    blob_api_serve(&app_config->blobs, &call, &response);
    if (call.cell > 0) {
        response.private_cache = true;
    }
    free_jwt_claims(jwt.claims);
    if (probe) {
        api_free_post_buffer(con_cls);
    }
    return blob_api_finish(connection, &response);
}

enum MHD_Result blob_api_put_first(struct MHD_Connection *connection, const char *method,
                                   void **con_cls, const char *path, const BlobApiRoute *route) {
    jwt_validation_result_t jwt;
    BlobUpload *up;
    const char *auth;
    const char *header_token;
    const char *content_length;
    const BlobStoreConfig *store;
    size_t index = 0;
    time_t now = time(NULL);
    int32_t cell = 0;
    BlobCellKind kind;

    auth = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Authorization");
    memset(&jwt, 0, sizeof(jwt));
    up = blob_upload_begin(0, now);
    if (!up) {
        BlobApiResponse response;

        memset(&response, 0, sizeof(response));
        blob_api_fail(&response, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return blob_api_finish(connection, &response);
    }
    *con_cls = up;
    if (!blob_copy_text(up->path, sizeof(up->path), path)) {
        up->fail = MHD_HTTP_NOT_FOUND;
        return MHD_YES;
    }
    if (!extract_and_validate_jwt(auth, &jwt) || !jwt.claims || !jwt.claims->database) {
        if (jwt.claims) {
            free_jwt_claims(jwt.claims);
        }
        up->fail = up->fail == 0 ? MHD_HTTP_UNAUTHORIZED : up->fail;
        return MHD_YES;
    }
    if (!blob_api_copy_claim(&up->database, jwt.claims->database, true)) {
        free_jwt_claims(jwt.claims);
        up->fail = MHD_HTTP_INTERNAL_SERVER_ERROR;
        return MHD_YES;
    }
    if (jwt.claims->roles && !blob_api_copy_claim(&up->roles, jwt.claims->roles, false)) {
        free_jwt_claims(jwt.claims);
        up->fail = MHD_HTTP_INTERNAL_SERVER_ERROR;
        return MHD_YES;
    }
    header_token = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Blob-Token");
    if (header_token && !blob_api_copy_claim(&up->token, header_token, false)) {
        free_jwt_claims(jwt.claims);
        up->fail = MHD_HTTP_INTERNAL_SERVER_ERROR;
        return MHD_YES;
    }
    if (app_config->api.jwt_secret &&
        !blob_api_copy_claim(&up->secret, app_config->api.jwt_secret, false)) {
        free_jwt_claims(jwt.claims);
        up->fail = MHD_HTTP_INTERNAL_SERVER_ERROR;
        return MHD_YES;
    }
    if (route->kind != BLOB_API_OBJECT || strcmp(method, "PUT") != 0) {
        free_jwt_claims(jwt.claims);
        up->fail = MHD_HTTP_METHOD_NOT_ALLOWED;
        return MHD_YES;
    }
    if (!blob_api_find_store(&app_config->blobs, route->store, &index)) {
        free_jwt_claims(jwt.claims);
        up->fail = MHD_HTTP_NOT_FOUND;
        return MHD_YES;
    }
    kind = blob_cell_for_database(jwt.claims->database, jwt.claims->session,
                                  jwt.claims->user_id, route->store, &cell);
    up->user_id = jwt.claims->user_id;
    up->cell = cell;
    if (kind == BLOB_CELL_DENIED) {
        free_jwt_claims(jwt.claims);
        up->claim_denied = true;
        up->fail = MHD_HTTP_FORBIDDEN;
        return MHD_YES;
    }
    free_jwt_claims(jwt.claims);
    if (!blob_store_is_ready(index)) {
        up->fail = MHD_HTTP_SERVICE_UNAVAILABLE;
        return MHD_YES;
    }
    store = &app_config->blobs.Stores[index];
    up->max_bytes = store->MaxBytes > 0 ? (size_t)store->MaxBytes : 0;
    content_length = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Content-Length");
    blob_upload_arm(up, store, up->secret, route->id, up->roles, up->token, content_length);
    return MHD_YES;
}

enum MHD_Result blob_api_put_finish(struct MHD_Connection *connection, const BlobUpload *up,
                                    void **con_cls) {
    BlobApiCall call;
    BlobApiResponse response;

    memset(&call, 0, sizeof(call));
    memset(&response, 0, sizeof(response));
    if (up->claim_denied) {
        blob_api_fail_mismatch(&response);
        response.private_cache = true;
    } else if (up->fail != 0) {
        blob_api_fail(&response, up->fail, blob_api_reason(up->fail));
        if (up->cell > 0) {
            response.private_cache = true;
        }
    } else {
        call.method = "PUT";
        call.path = up->path;
        call.database = up->database;
        call.roles = up->roles;
        call.secret = up->secret;
        call.blob_token = up->token;
        call.body = up->data;
        call.body_len = up->len;
        call.now = up->now;
        call.cell = up->cell;
        call.user_id = up->user_id;
        blob_api_serve(&app_config->blobs, &call, &response);
        if (call.cell > 0) {
            response.private_cache = true;
        }
    }
    {
        enum MHD_Result queued = blob_api_queue(connection, &response);

        blob_api_response_free(&response);
        blob_upload_release(con_cls);
        return queued;
    }
}

enum MHD_Result handle_blob_request(struct MHD_Connection *connection,
                                    const char *url, const char *method,
                                    const char *upload_data, size_t *upload_data_size,
                                    void **con_cls, const char *path) {
    BlobApiRoute route;
    BlobApiResponse response;
    BlobUpload *up;

    (void)url;
    memset(&response, 0, sizeof(response));
    if (!connection || !method || !path || !con_cls || !upload_data_size || !app_config) {
        blob_api_fail(&response, MHD_HTTP_SERVICE_UNAVAILABLE, "unavailable");
        return blob_api_finish(connection, &response);
    }
    if (blob_signed_is_upload_path(path)) {
        return blob_signed_handle(connection, method, upload_data, upload_data_size,
                                  con_cls, path);
    }
    if (!blob_api_parse(path, &route)) {
        blob_api_fail(&response, MHD_HTTP_NOT_FOUND, "not found");
        return blob_api_finish(connection, &response);
    }
    if (blob_api_immediate(route.kind, method)) {
        return blob_api_handle_immediate(connection, method, con_cls, path);
    }
    if (*con_cls == NULL) {
        return blob_api_put_first(connection, method, con_cls, path, &route);
    }
    up = *con_cls;
    if (up->magic != BLOB_UPLOAD_MAGIC) {
        blob_api_fail(&response, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return blob_api_finish(connection, &response);
    }
    if (*upload_data_size > 0) {
        blob_upload_add(up, upload_data, *upload_data_size);
        *upload_data_size = 0;
        return MHD_YES;
    }
    return blob_api_put_finish(connection, up, con_cls);
}
