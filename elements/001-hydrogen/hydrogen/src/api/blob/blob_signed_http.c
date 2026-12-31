/*
 * Signed upload HTTP.
 *
 * The path token is the credential. Serve is the one policy path:
 * Unity calls it with the body, and the MHD handler calls it again
 * after the body has arrived. A header-only call sets proceed so the
 * handler can keep reading without treating a first empty callback
 * as an empty body.
 */

#include <src/hydrogen.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openssl/evp.h>

#include <src/api/api_utils.h>
#include <src/api/blob/blob_signed.h>

#define BLOB_SIGNED_SNIFF_LEN 32

typedef struct BlobSignedMem {
    const unsigned char *data;
    size_t len;
    size_t off;
} BlobSignedMem;

typedef struct BlobSignedState {
    uint32_t magic;
    unsigned char *data;
    size_t len;
    size_t cap;
    time_t now;
    bool broken;
    char content_type[BLOBS_SIGNED_MIME_LEN];
    char content_length[32];
    char client_ip[64];
} BlobSignedState;

void blob_signed_log(const char *what, const BlobSignedClaims *claims) {
    if (!claims || claims->jti[0] == '\0') {
        return;
    }
    log_this(SR_BLOB, "Signed upload %s store %s jti %s", LOG_LEVEL_STATE, 3,
             what ? what : "note", claims->store, claims->jti);
}

ssize_t blob_signed_mem_read(void *user, void *buf, size_t len) {
    BlobSignedMem *mem = user;
    size_t room;

    if (!mem || !buf || len == 0 || mem->off >= mem->len) {
        return 0;
    }
    room = mem->len - mem->off;
    if (len > room) {
        len = room;
    }
    memcpy(buf, mem->data + mem->off, len);
    mem->off += len;
    return (ssize_t)len;
}

bool blob_signed_write_all(int fd, EVP_MD_CTX *ctx, const unsigned char *data, size_t len) {
    size_t off = 0;

    if (fd < 0 || (len > 0 && !data)) {
        return false;
    }
    while (off < len) {
        ssize_t wrote = write(fd, data + off, len - off);

        if (wrote < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (wrote == 0) {
            return false;
        }
        off += (size_t)wrote;
    }
    if (ctx && len > 0 && EVP_DigestUpdate(ctx, data, len) != 1) {
        return false;
    }
    return true;
}

void blob_signed_note_prefix(unsigned char *prefix, size_t *prefix_len,
                             const unsigned char *data, size_t len) {
    size_t room;

    if (!prefix || !prefix_len || !data || *prefix_len >= BLOB_SIGNED_SNIFF_LEN) {
        return;
    }
    room = BLOB_SIGNED_SNIFF_LEN - *prefix_len;
    if (len < room) {
        room = len;
    }
    memcpy(prefix + *prefix_len, data, room);
    *prefix_len += room;
}

BlobSignedStatus blob_signed_header_status(const BlobStoreConfig *store,
                                           const BlobSignedClaims *claims,
                                           const char *content_type, char *normalized,
                                           size_t normalized_len) {
    if (!store || !claims || !normalized || normalized_len == 0) {
        return BLOB_SIGNED_ERROR;
    }
    normalized[0] = '\0';
    if (content_type && content_type[0] != '\0' &&
        !blob_signed_normalize_type(content_type, normalized, normalized_len)) {
        return BLOB_SIGNED_TYPE;
    }
    if (claims->has_content_type &&
        (normalized[0] == '\0' || strcmp(normalized, claims->content_type) != 0)) {
        return BLOB_SIGNED_TYPE;
    }
    if (store->SignedUploads.AllowedContentTypeCount > 0 &&
        (normalized[0] == '\0' ||
         !blobs_signed_type_allowed(&store->SignedUploads, normalized))) {
        return BLOB_SIGNED_TYPE;
    }
    return BLOB_SIGNED_OK;
}

void blob_signed_set_fields(BlobApiResponse *out, unsigned int status, json_t *obj) {
    if (!out) {
        json_decref(obj);
        return;
    }
    json_decref(out->json);
    out->json = obj;
    out->status = status;
}

void blob_signed_set_error(BlobApiResponse *out, unsigned int status, const char *error) {
    json_t *obj = json_object();

    if (!out) {
        return;
    }
    if (!obj || json_object_set_new(obj, "error", json_string(error ? error : "error")) != 0) {
        json_decref(obj);
        blob_signed_set_fields(out, MHD_HTTP_INTERNAL_SERVER_ERROR, NULL);
        return;
    }
    blob_signed_set_fields(out, status, obj);
}

void blob_signed_apply_status(BlobApiResponse *out, BlobSignedStatus status,
                              const BlobSignedClaims *claims, const char *expected,
                              const char *actual, const char *sniffed) {
    json_t *obj;
    int max_bytes = claims ? claims->max_bytes : 0;

    if (!out) {
        return;
    }
    if (status == BLOB_SIGNED_NOT_FOUND) {
        blob_signed_set_error(out, MHD_HTTP_NOT_FOUND, "not_found");
        return;
    }
    if (status == BLOB_SIGNED_EXPIRED) {
        blob_signed_set_error(out, MHD_HTTP_UNAUTHORIZED, "token_expired");
        return;
    }
    if (status == BLOB_SIGNED_INVALID) {
        blob_signed_set_error(out, MHD_HTTP_UNAUTHORIZED, "invalid_token");
        return;
    }
    if (status == BLOB_SIGNED_USED) {
        blob_signed_set_error(out, MHD_HTTP_CONFLICT, "token_already_used");
        return;
    }
    if (status == BLOB_SIGNED_EMPTY) {
        blob_signed_set_error(out, MHD_HTTP_BAD_REQUEST, "empty_body");
        return;
    }
    if (status == BLOB_SIGNED_QUOTA) {
        blob_signed_set_error(out, MHD_HTTP_INSUFFICIENT_STORAGE, "quota_exceeded");
        return;
    }
    if (status == BLOB_SIGNED_UNAVAILABLE) {
        blob_signed_set_error(out, MHD_HTTP_SERVICE_UNAVAILABLE, "unavailable");
        return;
    }
    if (status == BLOB_SIGNED_METHOD) {
        blob_signed_set_error(out, MHD_HTTP_METHOD_NOT_ALLOWED, "method_not_allowed");
        return;
    }
    if (status == BLOB_SIGNED_RATE) {
        blob_signed_set_error(out, MHD_HTTP_TOO_MANY_REQUESTS, "rate_limited");
        return;
    }
    if (status != BLOB_SIGNED_TOO_LARGE && status != BLOB_SIGNED_HASH &&
        status != BLOB_SIGNED_TYPE) {
        blob_signed_set_error(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "error");
        return;
    }
    obj = json_object();
    if (!obj) {
        blob_signed_set_fields(out, MHD_HTTP_INTERNAL_SERVER_ERROR, NULL);
        return;
    }
    if (status == BLOB_SIGNED_TOO_LARGE) {
        if (json_object_set_new(obj, "error", json_string("too_large")) != 0 ||
            json_object_set_new(obj, "max_bytes", json_integer(max_bytes)) != 0) {
            json_decref(obj);
            blob_signed_set_fields(out, MHD_HTTP_INTERNAL_SERVER_ERROR, NULL);
            return;
        }
        blob_signed_set_fields(out, MHD_HTTP_CONTENT_TOO_LARGE, obj);
        return;
    }
    if (status == BLOB_SIGNED_HASH) {
        if (json_object_set_new(obj, "error", json_string("sha256_mismatch")) != 0 ||
            json_object_set_new(obj, "expected", json_string(expected ? expected : "")) != 0 ||
            json_object_set_new(obj, "actual", json_string(actual ? actual : "")) != 0) {
            json_decref(obj);
            blob_signed_set_fields(out, MHD_HTTP_INTERNAL_SERVER_ERROR, NULL);
            return;
        }
        blob_signed_set_fields(out, MHD_HTTP_UNPROCESSABLE_CONTENT, obj);
        return;
    }
    if (json_object_set_new(obj, "error", json_string("unsupported_media_type")) != 0 ||
        json_object_set_new(obj, "sniffed", json_string(sniffed ? sniffed : "")) != 0) {
        json_decref(obj);
        blob_signed_set_fields(out, MHD_HTTP_INTERNAL_SERVER_ERROR, NULL);
        return;
    }
    blob_signed_set_fields(out, MHD_HTTP_UNSUPPORTED_MEDIA_TYPE, obj);
}

void blob_signed_unlink(const char *path) {
    if (!path || path[0] == '\0') {
        return;
    }
    if (unlink(path) != 0 && errno != ENOENT) {
        log_this(SR_BLOB, "Signed upload could not remove a temp file", LOG_LEVEL_ERROR, 0);
    }
}

bool blob_signed_open_temp(const BlobStoreConfig *store, int32_t cell, const char *uuid,
                           char *path, size_t path_len, int *fd) {
    char root_buf[PATH_MAX];
    BlobStoreConfig view;
    const BlobStoreConfig *io = NULL;

    if (!store || !uuid || !path || path_len == 0 || !fd) {
        return false;
    }
    *fd = -1;
    path[0] = '\0';
    if (!blob_cell_mount(store, cell, true, root_buf, sizeof(root_buf), &view, &io) ||
        !io || !blob_ensure_store_dirs(io) ||
        !blob_cell_temp_path(io->Root, 0, uuid, path, path_len)) {
        path[0] = '\0';
        return false;
    }
    *fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (*fd < 0) {
        path[0] = '\0';
        return false;
    }
    return true;
}

BlobSignedStatus blob_signed_prepare(const BlobsConfig *blobs, BlobSignedRequest *req,
                                    BlobSignedClaims *claims, char *normalized,
                                    size_t normalized_len,
                                    const BlobStoreConfig **store_out) {
    const char *token;
    BlobSignedStatus status;
    const BlobStoreConfig *store;
    long long length = 0;
    time_t now;

    if (store_out) {
        *store_out = NULL;
    }
    if (!blobs || !req || !claims || !normalized || !store_out) {
        return BLOB_SIGNED_ERROR;
    }
    memset(claims, 0, sizeof(*claims));
    if (!req->method || strcmp(req->method, "PUT") != 0) {
        return BLOB_SIGNED_METHOD;
    }
    token = blob_signed_token_from_path(req->path);
    if (!token) {
        return BLOB_SIGNED_NOT_FOUND;
    }
    now = req->now != 0 ? req->now : time(NULL);
    req->now = now;
    status = blob_signed_verify(blobs, token, now, claims);
    if (status != BLOB_SIGNED_OK) {
        return status;
    }
    store = &blobs->Stores[claims->store_index];
    *store_out = store;
    status = blob_signed_header_status(store, claims, req->content_type, normalized,
                                       normalized_len);
    if (status != BLOB_SIGNED_OK) {
        return status;
    }
    if (req->content_length && req->content_length[0] != '\0') {
        if (!blob_api_content_length(req->content_length, &length) || length < 0) {
            return BLOB_SIGNED_ERROR;
        }
        if (length == 0) {
            return BLOB_SIGNED_EMPTY;
        }
        if (length > claims->max_bytes) {
            return BLOB_SIGNED_TOO_LARGE;
        }
    }
    if (blob_signed_replay_used(store, claims, now)) {
        return BLOB_SIGNED_USED;
    }
    if (!blob_store_is_ready(claims->store_index)) {
        return BLOB_SIGNED_UNAVAILABLE;
    }
    return BLOB_SIGNED_OK;
}

bool blob_signed_digest_final(EVP_MD_CTX *ctx, unsigned char out[32]) {
    unsigned int len = 0;

    if (!ctx || !out || EVP_DigestFinal_ex(ctx, out, &len) != 1 || len != 32) {
        return false;
    }
    return true;
}

void blob_signed_fail_temp(int fd, EVP_MD_CTX **ctx, const char *path,
                           BlobApiResponse *out, BlobSignedStatus status,
                           const BlobSignedClaims *claims, const char *expected,
                           const char *actual, const char *sniffed) {
    if (ctx && *ctx) {
        EVP_MD_CTX_free(*ctx);
        *ctx = NULL;
    }
    if (fd >= 0) {
        close(fd);
    }
    blob_signed_unlink(path);
    if (claims && claims->jti[0] != '\0') {
        blob_signed_log("rejected", claims);
    }
    blob_signed_apply_status(out, status, claims, expected, actual, sniffed);
}

void blob_signed_finish(const BlobStoreConfig *store, const BlobSignedClaims *claims,
                        const unsigned char *body, size_t len, const char *sniffed,
                        BlobApiResponse *out) {
    char id[BLOB_ID_TEXT_LEN + 1];
    BlobSignedMem mem;
    BlobReader reader;
    BlobResult result;
    BlobStatus status;
    BlobSignedClaimKind claim;
    json_t *obj;

    if (!out) {
        return;
    }
    if (!store || !claims || !body || len == 0) {
        blob_signed_apply_status(out, BLOB_SIGNED_ERROR, claims, NULL, NULL, NULL);
        return;
    }
    if (!blob_plaintext_id(body, len, id, sizeof(id))) {
        blob_signed_apply_status(out, BLOB_SIGNED_UNAVAILABLE, claims, NULL, NULL, NULL);
        return;
    }
    status = blob_cell_quota_allow(store, claims->database, claims->cell, id, body, len);
    if (status == BLOB_STATUS_QUOTA) {
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_QUOTA, claims, NULL, NULL, NULL);
        return;
    }
    if (status != BLOB_STATUS_OK) {
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_UNAVAILABLE, claims, NULL, NULL, NULL);
        return;
    }
    claim = blob_signed_claim(store, claims, claims->exp);
    if (claim == BLOB_SIGNED_CLAIM_USED) {
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_USED, claims, NULL, NULL, NULL);
        return;
    }
    if (claim != BLOB_SIGNED_CLAIM_NEW) {
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_UNAVAILABLE, claims, NULL, NULL, NULL);
        return;
    }
    memset(&mem, 0, sizeof(mem));
    mem.data = body;
    mem.len = len;
    reader.read = blob_signed_mem_read;
    reader.user = &mem;
    memset(&result, 0, sizeof(result));
    status = blob_put_in(claims->store_index, store, claims->database, NULL, &reader,
                         &result, claims->cell);
    if (status == BLOB_STATUS_QUOTA) {
        blob_result_free(&result);
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_QUOTA, claims, NULL, NULL, NULL);
        return;
    }
    if (status == BLOB_STATUS_TOO_LARGE) {
        blob_result_free(&result);
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_TOO_LARGE, claims, NULL, NULL, NULL);
        return;
    }
    if (status == BLOB_STATUS_LOW_SPACE) {
        blob_result_free(&result);
        blob_signed_set_error(out, MHD_HTTP_INSUFFICIENT_STORAGE, "insufficient_storage");
        blob_signed_log("rejected", claims);
        return;
    }
    if (status == BLOB_STATUS_BUSY || status == BLOB_STATUS_DOWN) {
        blob_result_free(&result);
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_UNAVAILABLE, claims, NULL, NULL, NULL);
        return;
    }
    if (status != BLOB_STATUS_OK) {
        blob_result_free(&result);
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_ERROR, claims, NULL, NULL, NULL);
        return;
    }
    obj = json_object();
    if (!obj ||
        json_object_set_new(obj, "ok", json_true()) != 0 ||
        json_object_set_new(obj, "store", json_string(claims->store)) != 0 ||
        json_object_set_new(obj, "id", json_string(result.id)) != 0 ||
        json_object_set_new(obj, "byte_len", json_integer(result.byte_len)) != 0 ||
        json_object_set_new(obj, "content_type", json_string(result.content_type)) != 0 ||
        json_object_set_new(obj, "sniffed_mime", json_string(sniffed ? sniffed : "")) != 0 ||
        json_object_set_new(obj, "created", result.created ? json_true() : json_false()) != 0) {
        json_decref(obj);
        blob_result_free(&result);
        blob_signed_set_fields(out, MHD_HTTP_INTERNAL_SERVER_ERROR, NULL);
        return;
    }
    blob_signed_set_fields(out, result.created ? MHD_HTTP_CREATED : MHD_HTTP_OK, obj);
    blob_signed_log("stored", claims);
    blob_result_free(&result);
}

void blob_signed_commit(const BlobStoreConfig *store, const BlobSignedClaims *claims,
                        EVP_MD_CTX *ctx, const unsigned char *prefix, size_t prefix_len,
                        const unsigned char *body, size_t len, const char *temp_path,
                        BlobApiResponse *out) {
    unsigned char digest[32];
    char actual[65];
    const char *sniffed;

    if (!blob_signed_digest_final(ctx, digest)) {
        blob_signed_unlink(temp_path);
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_UNAVAILABLE, claims, NULL, NULL, NULL);
        return;
    }
    blob_signed_hex_encode(digest, sizeof(digest), actual);
    if (claims->has_sha256 && strcmp(claims->sha256, actual) != 0) {
        blob_signed_unlink(temp_path);
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_HASH, claims, claims->sha256, actual, NULL);
        return;
    }
    sniffed = blob_magic_mime(prefix, prefix_len);
    if (store->SignedUploads.AllowedContentTypeCount > 0 &&
        (!sniffed || !blobs_signed_type_allowed(&store->SignedUploads, sniffed))) {
        blob_signed_unlink(temp_path);
        blob_signed_log("rejected", claims);
        blob_signed_apply_status(out, BLOB_SIGNED_TYPE, claims, NULL, NULL, sniffed);
        return;
    }
    blob_signed_unlink(temp_path);
    blob_signed_finish(store, claims, body, len, sniffed ? sniffed : "", out);
}

void blob_signed_serve(const BlobsConfig *blobs, BlobSignedRequest *req,
                       BlobApiResponse *out) {
    BlobSignedClaims claims;
    char normalized[BLOBS_SIGNED_MIME_LEN];
    const BlobStoreConfig *store = NULL;
    BlobSignedStatus status;
    char temp_path[PATH_MAX];
    unsigned char prefix[BLOB_SIGNED_SNIFF_LEN];
    size_t prefix_len = 0;
    EVP_MD_CTX *ctx = NULL;
    int fd = -1;
    size_t take;

    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (req) {
        req->proceed = false;
    }
    if (!blobs || !req || !req->method) {
        blob_signed_apply_status(out, BLOB_SIGNED_ERROR, NULL, NULL, NULL, NULL);
        return;
    }
    if (strcmp(req->method, "OPTIONS") == 0) {
        out->status = MHD_HTTP_NO_CONTENT;
        return;
    }
    if (strcmp(req->method, "PUT") != 0) {
        blob_signed_apply_status(out, BLOB_SIGNED_METHOD, NULL, NULL, NULL, NULL);
        return;
    }
    status = blob_signed_prepare(blobs, req, &claims, normalized, sizeof(normalized), &store);
    if (status != BLOB_SIGNED_OK) {
        if (claims.jti[0] != '\0') {
            blob_signed_log("rejected", &claims);
        }
        blob_signed_apply_status(out, status, &claims, NULL, NULL, NULL);
        return;
    }
    if (!req->skip_rate && !blob_signed_rate_allow(store, req->client_ip, req->now)) {
        blob_signed_log("rejected", &claims);
        blob_signed_apply_status(out, BLOB_SIGNED_RATE, &claims, NULL, NULL, NULL);
        return;
    }
    if (!req->body_ready) {
        req->proceed = true;
        req->max_bytes = claims.max_bytes;
        return;
    }
    if (!req->body || req->body_len == 0) {
        blob_signed_log("rejected", &claims);
        blob_signed_apply_status(out, BLOB_SIGNED_EMPTY, &claims, NULL, NULL, NULL);
        return;
    }
    if (!blob_signed_open_temp(store, claims.cell, claims.jti, temp_path, sizeof(temp_path),
                               &fd)) {
        blob_signed_fail_temp(-1, NULL, NULL, out, BLOB_SIGNED_UNAVAILABLE, &claims,
                              NULL, NULL, NULL);
        return;
    }
    ctx = EVP_MD_CTX_new();
    if (!ctx || EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1) {
        blob_signed_fail_temp(fd, &ctx, temp_path, out, BLOB_SIGNED_UNAVAILABLE, &claims,
                              NULL, NULL, NULL);
        return;
    }
    take = req->body_len;
    if (take > (size_t)claims.max_bytes + 1) {
        take = (size_t)claims.max_bytes + 1;
    }
    if (!blob_signed_write_all(fd, ctx, req->body, take)) {
        blob_signed_fail_temp(fd, &ctx, temp_path, out, BLOB_SIGNED_UNAVAILABLE, &claims,
                              NULL, NULL, NULL);
        return;
    }
    blob_signed_note_prefix(prefix, &prefix_len, req->body, take);
    if (take > (size_t)claims.max_bytes) {
        blob_signed_fail_temp(fd, &ctx, temp_path, out, BLOB_SIGNED_TOO_LARGE, &claims,
                              NULL, NULL, NULL);
        return;
    }
    if (fchmod(fd, store->FileMode) != 0) {
        blob_signed_fail_temp(fd, &ctx, temp_path, out, BLOB_SIGNED_UNAVAILABLE, &claims,
                              NULL, NULL, NULL);
        return;
    }
    blob_signed_commit(store, &claims, ctx, prefix, prefix_len, req->body, take, temp_path, out);
    EVP_MD_CTX_free(ctx);
    close(fd);
}

enum MHD_Result blob_signed_queue(struct MHD_Connection *connection, BlobApiResponse *response) {
    struct MHD_Response *raw = NULL;
    enum MHD_Result queued;

    if (!connection || !response) {
        return MHD_NO;
    }
    if (response->status == MHD_HTTP_NO_CONTENT) {
        raw = MHD_create_response_from_buffer(0, (void *)"", MHD_RESPMEM_PERSISTENT);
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
        if (!raw) {
            free(text);
            return MHD_NO;
        }
        MHD_add_response_header(raw, "Content-Type", "application/json");
    }
    if (!raw) {
        return MHD_NO;
    }
    MHD_add_response_header(raw, "Cache-Control", "no-store");
    MHD_add_response_header(raw, "X-Content-Type-Options", "nosniff");
    api_add_cors_headers(raw, connection);
    api_add_configured_headers(raw);
    queued = MHD_queue_response(connection, response->status, raw);
    MHD_destroy_response(raw);
    return queued;
}

void blob_signed_state_free(void **con_cls) {
    BlobSignedState *state;

    if (!con_cls || !*con_cls) {
        return;
    }
    state = *con_cls;
    if (state->magic != BLOB_SIGNED_STATE_MAGIC) {
        return;
    }
    free(state->data);
    explicit_bzero(state, sizeof(*state));
    free(state);
    *con_cls = NULL;
}

enum MHD_Result blob_signed_handle(struct MHD_Connection *connection, const char *method,
                                   const char *upload_data, size_t *upload_data_size,
                                   void **con_cls, const char *path) {
    BlobApiResponse response;
    BlobSignedRequest req;
    BlobSignedState *state;
    char *ip = NULL;

    memset(&response, 0, sizeof(response));
    if (!connection || !method || !path || !con_cls || !upload_data_size || !app_config) {
        enum MHD_Result queued;

        blob_signed_apply_status(&response, BLOB_SIGNED_UNAVAILABLE, NULL, NULL, NULL, NULL);
        queued = blob_signed_queue(connection, &response);
        blob_api_response_free(&response);
        return queued;
    }
    if (*con_cls == NULL) {
        memset(&req, 0, sizeof(req));
        req.method = method;
        req.path = path;
        req.content_type = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Content-Type");
        req.content_length = MHD_lookup_connection_value(connection, MHD_HEADER_KIND,
                                                         "Content-Length");
        req.now = time(NULL);
        ip = api_get_client_ip(connection);
        req.client_ip = ip;
        blob_signed_serve(&app_config->blobs, &req, &response);
        if (!req.proceed) {
            free(ip);
            {
                enum MHD_Result queued = blob_signed_queue(connection, &response);

                blob_api_response_free(&response);
                return queued;
            }
        }
        state = calloc(1, sizeof(*state));
        if (!state) {
            enum MHD_Result queued;

            free(ip);
            blob_api_response_free(&response);
            blob_signed_apply_status(&response, BLOB_SIGNED_UNAVAILABLE, NULL, NULL, NULL, NULL);
            queued = blob_signed_queue(connection, &response);
            blob_api_response_free(&response);
            return queued;
        }
        state->magic = BLOB_SIGNED_STATE_MAGIC;
        state->cap = (size_t)req.max_bytes + 1;
        state->now = req.now;
        if (req.content_type) {
            blob_copy_text(state->content_type, sizeof(state->content_type), req.content_type);
        }
        if (req.content_length) {
            blob_copy_text(state->content_length, sizeof(state->content_length),
                           req.content_length);
        }
        if (ip) {
            blob_copy_text(state->client_ip, sizeof(state->client_ip), ip);
        }
        free(ip);
        blob_api_response_free(&response);
        *con_cls = state;
        return MHD_YES;
    }
    state = *con_cls;
    if (state->magic != BLOB_SIGNED_STATE_MAGIC) {
        enum MHD_Result queued;

        blob_signed_apply_status(&response, BLOB_SIGNED_ERROR, NULL, NULL, NULL, NULL);
        queued = blob_signed_queue(connection, &response);
        blob_api_response_free(&response);
        return queued;
    }
    if (state->broken) {
        enum MHD_Result queued;

        blob_signed_apply_status(&response, BLOB_SIGNED_UNAVAILABLE, NULL, NULL, NULL, NULL);
        queued = blob_signed_queue(connection, &response);
        blob_api_response_free(&response);
        blob_signed_state_free(con_cls);
        return queued;
    }
    if (*upload_data_size > 0) {
        size_t room = state->cap > state->len ? state->cap - state->len : 0;
        size_t take = *upload_data_size < room ? *upload_data_size : room;

        if (take > 0) {
            unsigned char *grown = realloc(state->data, state->len + take);

            if (!grown) {
                state->broken = true;
            } else {
                state->data = grown;
                memcpy(state->data + state->len, upload_data, take);
                state->len += take;
            }
        }
        *upload_data_size = 0;
        return MHD_YES;
    }
    memset(&req, 0, sizeof(req));
    req.method = "PUT";
    req.path = path;
    req.content_type = state->content_type[0] != '\0' ? state->content_type : NULL;
    req.content_length = state->content_length[0] != '\0' ? state->content_length : NULL;
    req.client_ip = state->client_ip[0] != '\0' ? state->client_ip : NULL;
    req.body = state->data;
    req.body_len = state->len;
    req.now = state->now;
    req.body_ready = true;
    req.skip_rate = true;
    blob_signed_serve(&app_config->blobs, &req, &response);
    {
        enum MHD_Result queued = blob_signed_queue(connection, &response);

        blob_api_response_free(&response);
        blob_signed_state_free(con_cls);
        return queued;
    }
}
