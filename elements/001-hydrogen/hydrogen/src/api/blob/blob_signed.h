/*
 * Signed upload capability tokens.
 *
 * The path segment is the credential. The session JWT is not required.
 * The token is v1.<base64url payload>.<base64url hmac>.
 */

#ifndef HYDROGEN_BLOB_SIGNED_H
#define HYDROGEN_BLOB_SIGNED_H

#include <src/api/blob/blob_api.h>

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <openssl/evp.h>

#define BLOB_SIGNED_STATE_MAGIC 0x53555031u

typedef enum BlobSignedStatus {
    BLOB_SIGNED_OK = 0,
    BLOB_SIGNED_NOT_FOUND,
    BLOB_SIGNED_INVALID,
    BLOB_SIGNED_EXPIRED,
    BLOB_SIGNED_USED,
    BLOB_SIGNED_TOO_LARGE,
    BLOB_SIGNED_EMPTY,
    BLOB_SIGNED_HASH,
    BLOB_SIGNED_TYPE,
    BLOB_SIGNED_QUOTA,
    BLOB_SIGNED_UNAVAILABLE,
    BLOB_SIGNED_METHOD,
    BLOB_SIGNED_RATE,
    BLOB_SIGNED_ERROR
} BlobSignedStatus;

typedef enum BlobSignedClaimKind {
    BLOB_SIGNED_CLAIM_NEW = 0,
    BLOB_SIGNED_CLAIM_USED,
    BLOB_SIGNED_CLAIM_UNAVAILABLE
} BlobSignedClaimKind;

typedef struct BlobSignedMintOpts {
    int ttl_seconds;
    int max_bytes;
    const char *sha256;
    const char *content_type;
    int single_use;
} BlobSignedMintOpts;

typedef struct BlobSignedMintOut {
    char token[BLOBS_SIGNED_TOKEN_MAX + 1];
    char jti[33];
    char path[BLOBS_SIGNED_TOKEN_MAX + 64];
    char expires_at[32];
    int max_bytes;
    bool single_use;
} BlobSignedMintOut;

typedef struct BlobSignedClaims {
    char jti[33];
    char store[BLOBS_NAME_MAX + 1];
    char database[BLOBS_SIGNED_DATABASE_MAX];
    char sha256[65];
    char content_type[BLOBS_SIGNED_MIME_LEN];
    int32_t cell;
    time_t exp;
    int max_bytes;
    bool single_use;
    bool has_sha256;
    bool has_content_type;
    size_t store_index;
} BlobSignedClaims;

typedef struct BlobSignedRequest {
    const char *method;
    const char *path;
    const char *content_type;
    const char *content_length;
    const char *client_ip;
    const unsigned char *body;
    size_t body_len;
    time_t now;
    /* body_ready: body_len is the full body, including zero.
     * skip_rate: this request was already counted.
     * proceed / max_bytes: set when the headers are accepted and the
     * body has not arrived yet. */
    bool body_ready;
    bool skip_rate;
    bool proceed;
    int max_bytes;
} BlobSignedRequest;

bool blob_signed_hex_ok(const char *text, size_t expect);
void blob_signed_hex_encode(const unsigned char *in, size_t n, char *out);
bool blob_signed_database_ok(const char *database);
bool blob_signed_cell_ok(int32_t cell);
bool blob_signed_normalize_type(const char *in, char *out, size_t out_len);
int blob_signed_effective_max(const BlobStoreConfig *store);
bool blob_signed_derive_key(const BlobStoreConfig *store, unsigned char out[BLOBS_KEY_LEN]);
bool blob_signed_is_upload_path(const char *path);
const char *blob_signed_token_from_path(const char *path);
bool blob_signed_segment_ok(const char *text, size_t n);
bool blob_signed_split(const char *token, const char **payload, size_t *payload_len,
                       const char **mac, size_t *mac_len);
unsigned char *blob_signed_decode_segment(const char *text, size_t n, size_t *out_len);
void blob_signed_mint_clear(BlobSignedMintOut *out);
bool blob_signed_prefix_copy(const char *prefix, char *out, size_t out_len);
const char *blob_signed_mint(const BlobStoreConfig *store, const char *database,
                             int32_t cell, const BlobSignedMintOpts *opts, time_t now,
                             const char *api_prefix, BlobSignedMintOut *out);
bool blob_signed_json_int(const json_t *value, json_int_t *out);
BlobSignedStatus blob_signed_read_claims(const json_t *payload, const BlobsConfig *blobs,
                                         time_t now, BlobSignedClaims *out);
BlobSignedStatus blob_signed_verify(const BlobsConfig *blobs, const char *token,
                                    time_t now, BlobSignedClaims *out);
int blob_signed_replay_find(const char *jti, const char *store);
bool blob_signed_replay_used(const BlobStoreConfig *store, const BlobSignedClaims *claims,
                             time_t now);
void blob_signed_claim_capture(const BlobRepoResult *result, void *user);
BlobSignedClaimKind blob_signed_claim_memory(const BlobSignedClaims *claims, time_t now);
BlobSignedClaimKind blob_signed_claim_database(const BlobStoreConfig *store,
                                               const BlobSignedClaims *claims);
BlobSignedClaimKind blob_signed_claim(const BlobStoreConfig *store,
                                      const BlobSignedClaims *claims, time_t now);
int blob_signed_rate_slot(const char *ip);
bool blob_signed_rate_allow(const BlobStoreConfig *store, const char *client_ip, time_t now);

void blob_signed_log(const char *what, const BlobSignedClaims *claims);
ssize_t blob_signed_mem_read(void *user, void *buf, size_t len);
bool blob_signed_write_all(int fd, EVP_MD_CTX *ctx, const unsigned char *data, size_t len);
BlobSignedStatus blob_signed_header_status(const BlobStoreConfig *store,
                                           const BlobSignedClaims *claims,
                                           const char *content_type, char *normalized,
                                           size_t normalized_len);
void blob_signed_apply_status(BlobApiResponse *out, BlobSignedStatus status,
                              const BlobSignedClaims *claims, const char *expected,
                              const char *actual, const char *sniffed);
void blob_signed_finish(const BlobStoreConfig *store, const BlobSignedClaims *claims,
                        const unsigned char *body, size_t len, const char *sniffed,
                        BlobApiResponse *out);
void blob_signed_set_error(BlobApiResponse *out, unsigned int status, const char *error);
void blob_signed_set_fields(BlobApiResponse *out, unsigned int status, json_t *obj);
void blob_signed_unlink(const char *path);
bool blob_signed_open_temp(const BlobStoreConfig *store, int32_t cell, const char *uuid,
                           char *path, size_t path_len, int *fd);
void blob_signed_note_prefix(unsigned char *prefix, size_t *prefix_len,
                             const unsigned char *data, size_t len);
BlobSignedStatus blob_signed_prepare(const BlobsConfig *blobs, BlobSignedRequest *req,
                                    BlobSignedClaims *claims, char *normalized,
                                    size_t normalized_len,
                                    const BlobStoreConfig **store_out);
bool blob_signed_digest_final(EVP_MD_CTX *ctx, unsigned char out[32]);
void blob_signed_fail_temp(int fd, EVP_MD_CTX **ctx, const char *path,
                           BlobApiResponse *out, BlobSignedStatus status,
                           const BlobSignedClaims *claims, const char *expected,
                           const char *actual, const char *sniffed);
void blob_signed_commit(const BlobStoreConfig *store, const BlobSignedClaims *claims,
                        EVP_MD_CTX *ctx, const unsigned char *prefix, size_t prefix_len,
                        const unsigned char *body, size_t len, const char *temp_path,
                        BlobApiResponse *out);
void blob_signed_serve(const BlobsConfig *blobs, BlobSignedRequest *req,
                       BlobApiResponse *out);
enum MHD_Result blob_signed_queue(struct MHD_Connection *connection, BlobApiResponse *response);
void blob_signed_state_free(void **con_cls);
enum MHD_Result blob_signed_handle(struct MHD_Connection *connection, const char *method,
                                   const char *upload_data, size_t *upload_data_size,
                                   void **con_cls, const char *path);

#endif /* HYDROGEN_BLOB_SIGNED_H */
