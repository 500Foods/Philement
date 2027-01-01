/*
 * Blob REST.
 *
 * Probe, put, get, info, and reconcile. The HMAC token is checked here.
 * The core does not sign it. Unity calls the helpers without a socket.
 */

#ifndef HYDROGEN_BLOB_API_H
#define HYDROGEN_BLOB_API_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <jansson.h>
#include <microhttpd.h>

#include <src/blob/blob.h>

#define BLOB_UPLOAD_MAGIC 0x424C4F42u
#define BLOB_API_TOKEN_MAX 96
#define BLOB_API_PATH_MAX 160

typedef enum BlobApiKind {
    BLOB_API_NONE = 0,
    BLOB_API_PROBE,
    BLOB_API_OBJECT,
    BLOB_API_INFO,
    BLOB_API_RECONCILE,
    BLOB_API_USAGE
} BlobApiKind;

typedef struct BlobApiRoute {
    BlobApiKind kind;
    char store[BLOBS_NAME_MAX + 1];
    char id[BLOB_ID_TEXT_LEN + 1];
} BlobApiRoute;

typedef struct BlobApiCall {
    const char *method;
    const char *path;
    const char *database;
    const char *roles;
    const char *secret;
    const char *blob_token;
    const unsigned char *body;
    size_t body_len;
    time_t now;
    int32_t cell;
    int user_id;
} BlobApiCall;

typedef struct BlobApiResponse {
    unsigned int status;
    json_t *json;
    unsigned char *bytes;
    size_t nbytes;
    char content_type[BLOB_CONTENT_TYPE_MAX + 1];
    bool private_cache;
} BlobApiResponse;

typedef struct BlobUpload {
    uint32_t magic;
    unsigned char *data;
    size_t len;
    size_t cap;
    size_t max_bytes;
    unsigned int fail;
    time_t now;
    char path[BLOB_API_PATH_MAX];
    char *database;
    char *roles;
    char *token;
    char *secret;
    int32_t cell;
    int user_id;
    bool claim_denied;
} BlobUpload;

bool blob_api_hex64(const char *text);
bool blob_api_canonical(const char *store, const char *id, int byte_len,
                        time_t expires_at, char *out, size_t out_len);
bool blob_api_canonical_for(const char *database, int32_t cell, const char *store,
                            const char *id, int byte_len, time_t expires_at,
                            char *out, size_t out_len);
bool blob_api_parse(const char *path, BlobApiRoute *out);
bool blob_api_is_probe_path(const char *path);
const char *blob_api_path_after_prefix(const char *url, const char *prefix);
bool blob_api_object_put_url(const char *url, const char *prefix);
bool blob_api_signed_put_url(const char *url, const char *prefix);
bool blob_api_method_ok(BlobApiKind kind, const char *method);
bool blob_api_find_store(const BlobsConfig *blobs, const char *name, size_t *index);
bool blob_api_whole_token(const char *list, const char *token);
bool blob_api_role_listed(const char *write_roles, const char *jwt_roles);
bool blob_api_token_sign(const char *secret, const char *store, const char *id,
                         int byte_len, time_t expires_at, char *out, size_t out_len);
bool blob_api_token_sign_for(const char *database, int32_t cell, const char *secret,
                             const char *store, const char *id, int byte_len,
                             time_t expires_at, char *out, size_t out_len);
bool blob_api_token_accept(const char *secret, const char *store, const char *id,
                           int byte_len, const char *token, time_t now);
bool blob_api_token_accept_for(const char *database, int32_t cell, const char *secret,
                               const char *store, const char *id, int byte_len,
                               const char *token, time_t now);
bool blob_api_read_probe(const unsigned char *body, size_t len,
                         char *id, size_t id_len, int *byte_len);
bool blob_api_content_length(const char *text, long long *out);
const char *blob_api_reason(unsigned int status);

void blob_api_response_free(BlobApiResponse *response);
void blob_api_fail(BlobApiResponse *out, unsigned int status, const char *reason);
void blob_api_fail_mismatch(BlobApiResponse *out);
void blob_api_fail_quota(BlobApiResponse *out);
void blob_api_from_status(BlobApiResponse *out, BlobStatus status);
void blob_api_success_json(BlobApiResponse *out, const BlobResult *result);
void blob_api_serve(const BlobsConfig *blobs, const BlobApiCall *call, BlobApiResponse *out);
ssize_t blob_api_mem_read(void *user, void *buf, size_t len);
void blob_api_do_probe(const BlobStoreConfig *store, size_t index, const BlobApiCall *call,
                       time_t now, BlobApiResponse *out);
void blob_api_do_get(const BlobStoreConfig *store, size_t index, const BlobApiCall *call,
                     const char *id, bool info, BlobApiResponse *out);
void blob_api_do_put(const BlobStoreConfig *store, size_t index, const BlobApiCall *call,
                     const char *id, time_t now, BlobApiResponse *out);
void blob_api_do_reconcile(const BlobStoreConfig *store, size_t index,
                           const BlobApiCall *call, BlobApiResponse *out);
void blob_api_do_usage(const BlobStoreConfig *store, size_t index,
                       const BlobApiCall *call, BlobApiResponse *out);
enum MHD_Result blob_api_queue(struct MHD_Connection *connection, BlobApiResponse *response);
enum MHD_Result blob_api_finish(struct MHD_Connection *connection, BlobApiResponse *response);
bool blob_api_immediate(BlobApiKind kind, const char *method);
bool blob_api_copy_claim(char **dst, const char *src, bool required);
enum MHD_Result blob_api_handle_immediate(struct MHD_Connection *connection, const char *method,
                                          void **con_cls, const char *path);
enum MHD_Result blob_api_put_first(struct MHD_Connection *connection, const char *method,
                                   void **con_cls, const char *path, const BlobApiRoute *route);
enum MHD_Result blob_api_put_finish(struct MHD_Connection *connection, const BlobUpload *up,
                                    void **con_cls);

void blob_upload_clear(BlobUpload *up);
BlobUpload *blob_upload_begin(size_t max_bytes, time_t now);
bool blob_upload_add(BlobUpload *up, const void *bytes, size_t len);
unsigned int blob_upload_arm(BlobUpload *up, const BlobStoreConfig *store,
                             const char *secret, const char *id, const char *roles,
                             const char *token, const char *content_length);
bool blob_upload_release(void **con_cls);

enum MHD_Result handle_blob_request(struct MHD_Connection *connection,
                                    const char *url, const char *method,
                                    const char *upload_data, size_t *upload_data_size,
                                    void **con_cls, const char *path);

#endif /* HYDROGEN_BLOB_API_H */
