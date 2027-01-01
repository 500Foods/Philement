/*
 * SSRF-safe fetch of one public URL into a blob store.
 *
 * The deny list is blob-specific. It is not the CORS proxy list.
 * A success id is sha256: plus 64 lowercase hex, the same text H.blob.info uses.
 * Logs carry the host and the error code. They do not carry the URL.
 */

#ifndef HYDROGEN_BLOB_URL_H
#define HYDROGEN_BLOB_URL_H

#include <src/blob/blob.h>

#include <curl/curl.h>
#include <netdb.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>

#define BLOB_URL_ERR_DISABLED "url_import_disabled"
#define BLOB_URL_ERR_INVALID "invalid_url"
#define BLOB_URL_ERR_SSRF "ssrf_blocked"
#define BLOB_URL_ERR_HOST "host_denied"
#define BLOB_URL_ERR_REDIRECTS "too_many_redirects"
#define BLOB_URL_ERR_HTTP "http_error"
#define BLOB_URL_ERR_TIMEOUT "timeout"
#define BLOB_URL_ERR_LARGE "too_large"
#define BLOB_URL_ERR_TYPE "unsupported_media_type"
#define BLOB_URL_ERR_QUOTA "quota_exceeded"
#define BLOB_URL_ERR_IO "io_error"

#define BLOB_URL_HOST_CAP 253
#define BLOB_URL_ADDR_CAP 64
#define BLOB_URL_RESOLVE_CAP 384
#define BLOB_URL_URL_CAP 2048
#define BLOB_URL_HEADER_MAX 8
#define BLOB_URL_HEADER_NAME 64
#define BLOB_URL_HEADER_VALUE 256
#define BLOB_URL_PREFIX 32
#define BLOB_URL_DETAIL 160

typedef struct BlobUrlPin {
    char host[BLOB_URL_HOST_CAP + 1];
    char address[BLOB_URL_ADDR_CAP];
    char resolve[BLOB_URL_RESOLVE_CAP];
    char url[BLOB_URL_URL_CAP];
    char scheme[8];
    int port;
    bool host_ipv6;
    bool pin_ipv6;
} BlobUrlPin;

typedef struct BlobUrlScratch {
    CURLU *cu;
    char *scheme;
    char *host;
    char *port_text;
    char *rebuilt;
} BlobUrlScratch;

typedef struct BlobUrlFetchOpts {
    int timeout_seconds;
    int max_bytes;
    size_t header_count;
    char header_name[BLOB_URL_HEADER_MAX][BLOB_URL_HEADER_NAME];
    char header_value[BLOB_URL_HEADER_MAX][BLOB_URL_HEADER_VALUE];
} BlobUrlFetchOpts;

typedef struct BlobUrlResult {
    char id[BLOB_ID_TEXT_LEN + 1];
    int byte_len;
    char content_type[BLOBS_SIGNED_MIME_LEN];
    char sniffed_mime[BLOBS_SIGNED_MIME_LEN];
    char final_url[BLOB_URL_URL_CAP];
    int redirect_count;
    bool created;
    char created_at[BLOB_CREATED_AT_MAX + 1];
    char detail[BLOB_URL_DETAIL];
} BlobUrlResult;

typedef struct BlobUrlBody {
    int fd;
    void *hash;
    size_t total;
    int max_bytes;
    unsigned char prefix[BLOB_URL_PREFIX];
    size_t prefix_len;
    bool too_large;
    bool io_error;
    bool length_over;
    bool blocked_connect;
    char remote_type[BLOBS_SIGNED_MIME_LEN];
    char location[BLOB_URL_URL_CAP];
    bool saw_location;
    bool location_over;
} BlobUrlBody;

bool blob_url_ipv4_denied(uint32_t host_order);
bool blob_url_ipv6_denied(const unsigned char bytes[16]);
bool blob_url_literal_denied(const char *host);
bool blob_url_sockaddr_denied(const struct sockaddr *sa, socklen_t len);
bool blob_url_answers_denied(const struct addrinfo *list);
bool blob_url_lower_host(const char *host, char *dst, size_t dst_len);
bool blob_url_all_digits(const char *host);
bool blob_url_name_blocked(const char *host);
bool blob_url_scheme_allowed(const BlobUrlImportConfig *cfg, const char *scheme);
bool blob_url_port_allowed(const BlobUrlImportConfig *cfg, int port);
bool blob_url_host_listed(char *const *list, size_t count, const char *host);
bool blob_url_header_allowed(const char *name, const char *value);
bool blob_url_header_field(const char *line, size_t line_len, const char *name,
                           const char **value, size_t *value_len);
bool blob_url_parse_port(const char *text, int *port);
void blob_url_scratch_free(BlobUrlScratch *scratch);
bool blob_url_fill_pin(BlobUrlPin *pin, const struct addrinfo *ai);
const char *blob_url_resolve(BlobUrlPin *pin);
const char *blob_url_classify(const BlobUrlImportConfig *cfg, const char *url,
                              BlobUrlPin *pin);
bool blob_url_next_url(const char *current, const char *location, char *out,
                       size_t out_len);
const char *blob_url_count_redirect(int *count, int max_redirects);
int blob_url_effective_max(const BlobStoreConfig *store);
bool blob_url_type_allowed(const BlobUrlImportConfig *cfg, const char *mime);
const char *blob_url_detail_for(const char *code);
void blob_url_set_detail(BlobUrlResult *out, const char *text);
void blob_url_log_fail(const char *host, const char *code);
bool blob_url_body_open(BlobUrlBody *body, int fd, int max_bytes);
void blob_url_body_close(BlobUrlBody *body);
void blob_url_drop_temp(BlobUrlBody *body, const char *path);
size_t blob_url_write(char *ptr, size_t size, size_t nmemb, void *userdata);
size_t blob_url_header(char *buffer, size_t size, size_t nitems, void *userdata);
curl_socket_t blob_url_open_socket(void *clientp, curlsocktype purpose,
                                   struct curl_sockaddr *address);
ssize_t blob_url_file_read(void *user, void *buf, size_t len);
bool blob_url_make_uuid(char *dst, size_t dst_len);
const char *blob_url_commit(size_t store_index, const BlobStoreConfig *store,
                            const char *database, int32_t cell, BlobUrlBody *body,
                            const char *temp_path, const char *final_url,
                            int redirect_count, BlobUrlResult *out);
bool blob_url_header_list(const BlobUrlFetchOpts *opts, struct curl_slist **out);
void blob_url_set_easy(CURL *curl, const BlobUrlPin *pin, struct curl_slist *resolve,
                       struct curl_slist *headers, BlobUrlBody *body, int timeout,
                       int connect_timeout, const char *user_agent);
const char *blob_url_curl_failure(CURLcode rc, const BlobUrlBody *body);
void blob_url_release(CURL *curl, struct curl_slist *resolve, struct curl_slist *headers);
bool blob_url_is_redirect(long status);
const char *blob_url_one_hop(size_t store_index, const BlobStoreConfig *store,
                             const char *database, int32_t cell, const char *current,
                             const BlobUrlFetchOpts *opts, int cap, int timeout,
                             int connect_timeout, char *next, size_t next_len,
                             char *host, size_t host_len, BlobUrlResult *out);
const char *blob_url_fetch(size_t store_index, const BlobStoreConfig *store,
                           const char *database, int32_t cell, const char *url,
                           const BlobUrlFetchOpts *opts, BlobUrlResult *out);

#endif /* HYDROGEN_BLOB_URL_H */
