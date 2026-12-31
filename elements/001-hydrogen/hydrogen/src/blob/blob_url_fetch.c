/*
 * Stream one public URL into a blob store.
 *
 * Redirects are followed by hand. Each hop is classified again.
 * The temp file is removed on every path, including success.
 * Logs carry the host and the error code. They do not carry the URL.
 */

#include <src/hydrogen.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <src/api/blob/blob_signed.h>
#include <src/blob/blob_url.h>

static const char g_blob_url_follow[] = "follow";

int blob_url_effective_max(const BlobStoreConfig *store) {
    int cap;

    if (!store) {
        return 0;
    }
    cap = store->UrlImport.MaxBytes > 0 ? store->UrlImport.MaxBytes : store->MaxBytes;
    if (cap < 1 || cap > store->MaxBytes || cap > BLOBS_MAX_BYTES_CEILING) {
        return 0;
    }
    return cap;
}

bool blob_url_type_allowed(const BlobUrlImportConfig *cfg, const char *mime) {
    size_t i;

    if (!cfg) {
        return false;
    }
    if (cfg->AllowedContentTypeCount == 0) {
        return true;
    }
    if (!mime || mime[0] == '\0') {
        return false;
    }
    for (i = 0; i < cfg->AllowedContentTypeCount && i < BLOBS_SIGNED_MIME_MAX; i++) {
        if (cfg->AllowedContentTypes[i] && strcmp(cfg->AllowedContentTypes[i], mime) == 0) {
            return true;
        }
    }
    return false;
}

const char *blob_url_detail_for(const char *code) {
    if (!code) {
        return "fetch failed";
    }
    if (strcmp(code, BLOB_URL_ERR_DISABLED) == 0) {
        return "UrlImport is not enabled for this store";
    }
    if (strcmp(code, BLOB_URL_ERR_INVALID) == 0) {
        return "invalid url";
    }
    if (strcmp(code, BLOB_URL_ERR_SSRF) == 0) {
        return "blocked address";
    }
    if (strcmp(code, BLOB_URL_ERR_HOST) == 0) {
        return "host not allowed";
    }
    if (strcmp(code, BLOB_URL_ERR_REDIRECTS) == 0) {
        return "too many redirects";
    }
    if (strcmp(code, BLOB_URL_ERR_HTTP) == 0) {
        return "remote status";
    }
    if (strcmp(code, BLOB_URL_ERR_TIMEOUT) == 0) {
        return "timed out";
    }
    if (strcmp(code, BLOB_URL_ERR_LARGE) == 0) {
        return "body exceeds the cap";
    }
    if (strcmp(code, BLOB_URL_ERR_TYPE) == 0) {
        return "content type not allowed";
    }
    if (strcmp(code, BLOB_URL_ERR_QUOTA) == 0) {
        return "quota exceeded";
    }
    return "fetch failed";
}

void blob_url_set_detail(BlobUrlResult *out, const char *text) {
    if (!out) {
        return;
    }
    if (!blob_copy_text(out->detail, sizeof(out->detail), text ? text : "")) {
        out->detail[0] = '\0';
    }
}

void blob_url_log_fail(const char *host, const char *code) {
    const char *shown = (host && host[0] != '\0') ? host : "(none)";
    const char *err = (code && code[0] != '\0') ? code : BLOB_URL_ERR_IO;

    log_this(SR_BLOB, "Blob import host \"%s\" failed (%s)", LOG_LEVEL_ERROR, 2, shown, err);
}

bool blob_url_body_open(BlobUrlBody *body, int fd, int max_bytes) {
    EVP_MD_CTX *ctx;

    if (!body || fd < 0 || max_bytes < 1) {
        return false;
    }
    memset(body, 0, sizeof(*body));
    body->fd = -1;
    ctx = EVP_MD_CTX_new();
    if (!ctx || EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1) {
        EVP_MD_CTX_free(ctx);
        return false;
    }
    body->fd = fd;
    body->hash = ctx;
    body->max_bytes = max_bytes;
    return true;
}

void blob_url_body_close(BlobUrlBody *body) {
    if (!body) {
        return;
    }
    if (body->hash) {
        EVP_MD_CTX_free((EVP_MD_CTX *)body->hash);
        body->hash = NULL;
    }
    if (body->fd >= 0) {
        close(body->fd);
        body->fd = -1;
    }
}

void blob_url_drop_temp(BlobUrlBody *body, const char *path) {
    blob_url_body_close(body);
    blob_signed_unlink(path);
}

bool blob_url_header_field(const char *line, size_t line_len, const char *name,
                           const char **value, size_t *value_len) {
    size_t name_len;
    size_t i;
    size_t start;
    size_t end;

    if (!line || !name || !value || !value_len) {
        return false;
    }
    name_len = strlen(name);
    if (line_len < name_len + 1) {
        return false;
    }
    for (i = 0; i < name_len; i++) {
        unsigned char c = (unsigned char)line[i];

        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - (unsigned char)('A' - 'a'));
        }
        if ((char)c != name[i]) {
            return false;
        }
    }
    i = name_len;
    while (i < line_len && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    if (i >= line_len || line[i] != ':') {
        return false;
    }
    i++;
    while (i < line_len && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    start = i;
    end = start;
    while (end < line_len && line[end] != '\r' && line[end] != '\n') {
        end++;
    }
    while (end > start && (line[end - 1] == ' ' || line[end - 1] == '\t')) {
        end--;
    }
    *value = line + start;
    *value_len = end - start;
    return true;
}

/* cppcheck-suppress[constParameterCallback] - libcurl write callback requires char* */
size_t blob_url_write(char *ptr, size_t size, size_t nmemb, void *userdata) {
    BlobUrlBody *body = userdata;
    size_t incoming;
    size_t off = 0;
    EVP_MD_CTX *ctx;

    if (!body || body->fd < 0) {
        return 0;
    }
    if (size == 0 || nmemb == 0) {
        return 0;
    }
    if (nmemb > SIZE_MAX / size) {
        body->too_large = true;
        return 0;
    }
    incoming = size * nmemb;
    if (!ptr) {
        body->io_error = true;
        return 0;
    }
    if (body->too_large || body->io_error || body->length_over || body->blocked_connect ||
        body->location_over) {
        return 0;
    }
    if (body->max_bytes < 1 || body->total > (size_t)body->max_bytes ||
        incoming > (size_t)body->max_bytes - body->total) {
        body->too_large = true;
        return 0;
    }
    while (off < incoming) {
        ssize_t n = write(body->fd, ptr + off, incoming - off);

        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            body->io_error = true;
            return 0;
        }
        off += (size_t)n;
    }
    ctx = (EVP_MD_CTX *)body->hash;
    if (!ctx || EVP_DigestUpdate(ctx, ptr, incoming) != 1) {
        body->io_error = true;
        return 0;
    }
    if (body->prefix_len < BLOB_URL_PREFIX) {
        size_t room = BLOB_URL_PREFIX - body->prefix_len;
        size_t take = incoming < room ? incoming : room;

        memcpy(body->prefix + body->prefix_len, ptr, take);
        body->prefix_len += take;
    }
    body->total += incoming;
    return incoming;
}

/* cppcheck-suppress[constParameterCallback] - libcurl header callback requires char* */
size_t blob_url_header(char *buffer, size_t size, size_t nitems, void *userdata) {
    BlobUrlBody *body = userdata;
    size_t total;
    const char *value = NULL;
    size_t value_len = 0;

    if (!body) {
        return 0;
    }
    if (size == 0 || nitems == 0) {
        return 0;
    }
    if (nitems > SIZE_MAX / size || !buffer) {
        return 0;
    }
    total = size * nitems;
    if (total >= 5 && memcmp(buffer, "HTTP/", 5) == 0) {
        body->remote_type[0] = '\0';
        body->location[0] = '\0';
        body->saw_location = false;
        body->location_over = false;
        return total;
    }
    if (blob_url_header_field(buffer, total, "content-length", &value, &value_len)) {
        char token[32];
        char *end = NULL;
        long long parsed = 0;

        if (value_len == 0 || value_len >= sizeof(token)) {
            body->length_over = true;
            return 0;
        }
        memcpy(token, value, value_len);
        token[value_len] = '\0';
        errno = 0;
        if (token[0] >= '0' && token[0] <= '9') {
            parsed = strtoll(token, &end, 10);
        }
        if (token[0] < '0' || token[0] > '9' || errno != 0 || !end || *end != '\0' ||
            parsed > body->max_bytes) {
            body->length_over = true;
            return 0;
        }
        return total;
    }
    if (blob_url_header_field(buffer, total, "content-type", &value, &value_len) &&
        value_len > 0 && value_len < sizeof(body->remote_type)) {
        memcpy(body->remote_type, value, value_len);
        body->remote_type[value_len] = '\0';
        return total;
    }
    if (!blob_url_header_field(buffer, total, "location", &value, &value_len)) {
        return total;
    }
    if (body->saw_location || body->location_over || value_len == 0) {
        return total;
    }
    if (value_len >= sizeof(body->location)) {
        body->location_over = true;
        return 0;
    }
    memcpy(body->location, value, value_len);
    body->location[value_len] = '\0';
    body->saw_location = true;
    return total;
}

curl_socket_t blob_url_open_socket(void *clientp, curlsocktype purpose,
                                   struct curl_sockaddr *address) {
    BlobUrlBody *body = clientp;
    struct sockaddr_storage storage;
    curl_socket_t fd;

    (void)purpose;
    if (!address || address->addrlen < (unsigned int)sizeof(struct sockaddr) ||
        address->addrlen > sizeof(storage)) {
        if (body) {
            body->blocked_connect = true;
        }
        return CURL_SOCKET_BAD;
    }
    memset(&storage, 0, sizeof(storage));
    memcpy(&storage, &address->addr, address->addrlen);
    if (blob_url_sockaddr_denied((const struct sockaddr *)&storage,
                                 (socklen_t)address->addrlen)) {
        if (body) {
            body->blocked_connect = true;
        }
        return CURL_SOCKET_BAD;
    }
    fd = socket(storage.ss_family, address->socktype, address->protocol);
    return fd;
}

ssize_t blob_url_file_read(void *user, void *buf, size_t len) {
    int *fd = user;

    if (!fd || *fd < 0 || !buf) {
        return -1;
    }
    for (;;) {
        ssize_t n = read(*fd, buf, len);

        if (n < 0 && errno == EINTR) {
            continue;
        }
        return n;
    }
}

bool blob_url_make_uuid(char *dst, size_t dst_len) {
    unsigned char raw[16];

    if (!dst || dst_len < 33) {
        return false;
    }
    dst[0] = '\0';
    if (RAND_bytes(raw, (int)sizeof(raw)) != 1) {
        return false;
    }
    blob_signed_hex_encode(raw, sizeof(raw), dst);
    explicit_bzero(raw, sizeof(raw));
    return blob_uuid_ok(dst);
}

const char *blob_url_commit(size_t store_index, const BlobStoreConfig *store,
                            const char *database, int32_t cell, BlobUrlBody *body,
                            const char *temp_path, const char *final_url,
                            int redirect_count, BlobUrlResult *out) {
    const char *mime;
    unsigned char digest[32];
    unsigned int digest_len = 0;
    char id[BLOB_ID_TEXT_LEN + 1];
    char normalized[BLOBS_SIGNED_MIME_LEN];
    EVP_MD_CTX *ctx;
    BlobReader reader;
    BlobResult stored;
    BlobStatus status;
    int fd = -1;
    time_t now;
    struct tm tm_buf;

    if (!store || !body || !temp_path || !out) {
        blob_url_drop_temp(body, temp_path);
        return BLOB_URL_ERR_IO;
    }
    mime = blob_magic_mime(body->prefix, body->prefix_len);
    if (!blob_copy_text(out->sniffed_mime, sizeof(out->sniffed_mime), mime ? mime : "")) {
        out->sniffed_mime[0] = '\0';
    }
    if (!blob_url_type_allowed(&store->UrlImport, mime)) {
        blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_TYPE));
        blob_url_drop_temp(body, temp_path);
        return BLOB_URL_ERR_TYPE;
    }
    ctx = (EVP_MD_CTX *)body->hash;
    id[0] = '\0';
    if (!ctx || EVP_DigestFinal_ex(ctx, digest, &digest_len) != 1 || digest_len != 32 ||
        !blob_id_format(digest, id, sizeof(id))) {
        explicit_bzero(digest, sizeof(digest));
        blob_url_drop_temp(body, temp_path);
        return BLOB_URL_ERR_IO;
    }
    explicit_bzero(digest, sizeof(digest));
    EVP_MD_CTX_free(ctx);
    body->hash = NULL;
    if (body->fd >= 0) {
        close(body->fd);
        body->fd = -1;
    }
    fd = open(temp_path, O_RDONLY);
    if (fd < 0) {
        blob_signed_unlink(temp_path);
        return BLOB_URL_ERR_IO;
    }
    reader.read = blob_url_file_read;
    reader.user = &fd;
    status = blob_put_in(store_index, store, database, id, &reader, &stored, cell);
    close(fd);
    blob_signed_unlink(temp_path);
    if (status == BLOB_STATUS_QUOTA) {
        blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_QUOTA));
        return BLOB_URL_ERR_QUOTA;
    }
    if (status == BLOB_STATUS_TOO_LARGE) {
        blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_LARGE));
        return BLOB_URL_ERR_LARGE;
    }
    if (status != BLOB_STATUS_OK || !blob_copy_text(out->id, sizeof(out->id), stored.id)) {
        blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_IO));
        return BLOB_URL_ERR_IO;
    }
    out->byte_len = stored.byte_len;
    out->created = stored.created;
    out->redirect_count = redirect_count;
    normalized[0] = '\0';
    if (blob_signed_normalize_type(body->remote_type, normalized, sizeof(normalized))) {
        blob_copy_text(out->content_type, sizeof(out->content_type), normalized);
    }
    if (final_url) {
        blob_copy_text(out->final_url, sizeof(out->final_url), final_url);
    }
    /* put does not return the registry column. This is the process UTC clock. */
    now = time(NULL);
    if (gmtime_r(&now, &tm_buf) != NULL) {
        strftime(out->created_at, sizeof(out->created_at), "%Y-%m-%dT%H:%M:%SZ", &tm_buf);
    }
    return NULL;
}

bool blob_url_header_list(const BlobUrlFetchOpts *opts, struct curl_slist **out) {
    size_t i;

    if (!out) {
        return false;
    }
    *out = NULL;
    if (!opts || opts->header_count == 0) {
        return true;
    }
    if (opts->header_count > BLOB_URL_HEADER_MAX) {
        return false;
    }
    for (i = 0; i < opts->header_count; i++) {
        char line[BLOB_URL_HEADER_NAME + BLOB_URL_HEADER_VALUE + 4];
        struct curl_slist *next;
        int wrote;

        if (!blob_url_header_allowed(opts->header_name[i], opts->header_value[i])) {
            curl_slist_free_all(*out);
            *out = NULL;
            return false;
        }
        wrote = snprintf(line, sizeof(line), "%s: %s", opts->header_name[i],
                         opts->header_value[i]);
        if (wrote < 3 || (size_t)wrote >= sizeof(line)) {
            curl_slist_free_all(*out);
            *out = NULL;
            return false;
        }
        next = curl_slist_append(*out, line);
        if (!next) {
            curl_slist_free_all(*out);
            *out = NULL;
            return false;
        }
        *out = next;
    }
    return true;
}

void blob_url_set_easy(CURL *curl, const BlobUrlPin *pin, struct curl_slist *resolve,
                       struct curl_slist *headers, BlobUrlBody *body, int timeout,
                       int connect_timeout, const char *user_agent) {
    long family;
    const char *proto;
    int connect;

    if (!curl || !pin || !body || pin->url[0] == '\0') {
        return;
    }
    family = pin->pin_ipv6 ? CURL_IPRESOLVE_V6 : CURL_IPRESOLVE_V4;
    proto = strcmp(pin->scheme, "http") == 0 ? "http" : "https";
    connect = connect_timeout;
    if (timeout < 1) {
        timeout = 1;
    }
    if (connect < 1 || connect > timeout) {
        connect = timeout;
    }
    curl_easy_setopt(curl, CURLOPT_URL, pin->url);
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, proto);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    curl_easy_setopt(curl, CURLOPT_PROXY, "");
    curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long)timeout);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, (long)connect);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 15L);
    curl_easy_setopt(curl, CURLOPT_HTTP_CONTENT_DECODING, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_DNS_CACHE_TIMEOUT, 0L);
    curl_easy_setopt(curl, CURLOPT_IPRESOLVE, family);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, blob_url_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, blob_url_header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, body);
    curl_easy_setopt(curl, CURLOPT_OPENSOCKETFUNCTION, blob_url_open_socket);
    curl_easy_setopt(curl, CURLOPT_OPENSOCKETDATA, body);
    if (user_agent && user_agent[0] != '\0') {
        curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent);
    }
    if (headers) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    }
}

const char *blob_url_curl_failure(CURLcode rc, const BlobUrlBody *body) {
    if (!body) {
        return BLOB_URL_ERR_IO;
    }
    if (body->blocked_connect) {
        return BLOB_URL_ERR_SSRF;
    }
    if (body->too_large || body->length_over) {
        return BLOB_URL_ERR_LARGE;
    }
    if (body->location_over) {
        return BLOB_URL_ERR_INVALID;
    }
    if (body->io_error) {
        return BLOB_URL_ERR_IO;
    }
    if (rc == CURLE_OPERATION_TIMEDOUT) {
        return BLOB_URL_ERR_TIMEOUT;
    }
    if (rc == CURLE_COULDNT_RESOLVE_HOST) {
        return BLOB_URL_ERR_SSRF;
    }
    if (rc != CURLE_OK) {
        return BLOB_URL_ERR_IO;
    }
    return NULL;
}

void blob_url_release(CURL *curl, struct curl_slist *resolve, struct curl_slist *headers) {
    if (curl) {
        curl_easy_cleanup(curl);
    }
    curl_slist_free_all(resolve);
    curl_slist_free_all(headers);
}

bool blob_url_is_redirect(long status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

const char *blob_url_one_hop(size_t store_index, const BlobStoreConfig *store,
                             const char *database, int32_t cell, const char *current,
                             const BlobUrlFetchOpts *opts, int cap, int timeout,
                             int connect_timeout, char *next, size_t next_len,
                             char *host, size_t host_len, BlobUrlResult *out) {
    BlobUrlPin pin;
    BlobUrlBody body;
    const char *err;
    const char *step;
    char uuid[33];
    char path[PATH_MAX];
    int fd = -1;
    CURL *curl = NULL;
    struct curl_slist *resolve = NULL;
    struct curl_slist *headers = NULL;
    long status = 0;
    CURLcode rc;

    if (host && host_len > 0) {
        host[0] = '\0';
    }
    if (next && next_len > 0) {
        next[0] = '\0';
    }
    if (!store || !current || cap < 1) {
        return BLOB_URL_ERR_IO;
    }
    err = blob_url_classify(&store->UrlImport, current, &pin);
    if (host && host_len > 0) {
        blob_copy_text(host, host_len, pin.host);
    }
    if (err) {
        return err;
    }
    if (!blob_url_make_uuid(uuid, sizeof(uuid))) {
        return BLOB_URL_ERR_IO;
    }
    path[0] = '\0';
    if (!blob_signed_open_temp(store, cell, uuid, path, sizeof(path), &fd)) {
        return BLOB_URL_ERR_IO;
    }
    if (!blob_url_body_open(&body, fd, cap)) {
        close(fd);
        blob_signed_unlink(path);
        return BLOB_URL_ERR_IO;
    }
    if (!blob_url_header_list(opts, &headers)) {
        blob_url_drop_temp(&body, path);
        return BLOB_URL_ERR_INVALID;
    }
    curl = curl_easy_init();
    resolve = pin.resolve[0] != '\0' ? curl_slist_append(NULL, pin.resolve) : NULL;
    if (!curl || !resolve) {
        blob_url_drop_temp(&body, path);
        blob_url_release(curl, resolve, headers);
        return BLOB_URL_ERR_IO;
    }
    blob_url_set_easy(curl, &pin, resolve, headers, &body, timeout, connect_timeout,
                      store->UrlImport.UserAgent);
    rc = curl_easy_perform(curl);
    if (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK) {
        status = 0;
    }
    step = blob_url_curl_failure(rc, &body);
    if (step) {
        blob_url_drop_temp(&body, path);
        blob_url_release(curl, resolve, headers);
        return step;
    }
    if (blob_url_is_redirect(status)) {
        bool joined;

        if (!body.saw_location || body.location[0] == '\0') {
            if (out) {
                snprintf(out->detail, sizeof(out->detail), "remote status %ld", status);
            }
            blob_url_drop_temp(&body, path);
            blob_url_release(curl, resolve, headers);
            return BLOB_URL_ERR_HTTP;
        }
        joined = blob_url_next_url(pin.url, body.location, next, next_len);
        blob_url_drop_temp(&body, path);
        blob_url_release(curl, resolve, headers);
        return joined ? g_blob_url_follow : BLOB_URL_ERR_INVALID;
    }
    if (status < 200 || status > 299) {
        if (out) {
            snprintf(out->detail, sizeof(out->detail), "remote status %ld", status);
        }
        blob_url_drop_temp(&body, path);
        blob_url_release(curl, resolve, headers);
        return BLOB_URL_ERR_HTTP;
    }
    step = blob_url_commit(store_index, store, database, cell, &body, path, pin.url,
                           0, out);
    blob_url_release(curl, resolve, headers);
    return step;
}

const char *blob_url_fetch(size_t store_index, const BlobStoreConfig *store,
                           const char *database, int32_t cell, const char *url,
                           const BlobUrlFetchOpts *opts, BlobUrlResult *out) {
    int cap;
    int timeout;
    int connect;
    int max_redir;
    int redirects = 0;
    int spins = 0;
    char current[BLOB_URL_URL_CAP];
    char next[BLOB_URL_URL_CAP];
    char host[BLOB_URL_HOST_CAP + 1];
    const char *err = NULL;

    if (out) {
        memset(out, 0, sizeof(*out));
    }
    host[0] = '\0';
    if (!store || !store->UrlImport.Enabled) {
        if (out) {
            blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_DISABLED));
        }
        blob_url_log_fail(NULL, BLOB_URL_ERR_DISABLED);
        return BLOB_URL_ERR_DISABLED;
    }
    if (!database || database[0] == '\0' || cell < 0) {
        if (out) {
            blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_IO));
        }
        blob_url_log_fail(NULL, BLOB_URL_ERR_IO);
        return BLOB_URL_ERR_IO;
    }
    if (!url || url[0] == '\0' || strlen(url) >= BLOB_URL_URL_CAP) {
        if (out) {
            blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_INVALID));
        }
        blob_url_log_fail(NULL, BLOB_URL_ERR_INVALID);
        return BLOB_URL_ERR_INVALID;
    }
    if (opts && opts->header_count > BLOB_URL_HEADER_MAX) {
        if (out) {
            blob_url_set_detail(out, "too many headers");
        }
        blob_url_log_fail(NULL, BLOB_URL_ERR_INVALID);
        return BLOB_URL_ERR_INVALID;
    }
    if (opts) {
        size_t i;

        for (i = 0; i < opts->header_count; i++) {
            if (!blob_url_header_allowed(opts->header_name[i], opts->header_value[i])) {
                if (out) {
                    blob_url_set_detail(out, "header not allowed");
                }
                blob_url_log_fail(NULL, BLOB_URL_ERR_INVALID);
                return BLOB_URL_ERR_INVALID;
            }
        }
    }
    cap = blob_url_effective_max(store);
    if (opts && opts->max_bytes > 0 && opts->max_bytes < cap) {
        cap = opts->max_bytes;
    }
    if (cap < 1) {
        if (out) {
            blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_IO));
        }
        blob_url_log_fail(NULL, BLOB_URL_ERR_IO);
        return BLOB_URL_ERR_IO;
    }
    timeout = store->UrlImport.TimeoutSeconds > 0 ? store->UrlImport.TimeoutSeconds : 1;
    if (opts && opts->timeout_seconds > 0 && opts->timeout_seconds < timeout) {
        timeout = opts->timeout_seconds;
    }
    connect = store->UrlImport.ConnectTimeoutSeconds;
    if (connect < 1 || connect > timeout) {
        connect = timeout;
    }
    max_redir = store->UrlImport.MaxRedirects;
    if (max_redir < 0) {
        max_redir = 0;
    }
    if (!blob_copy_text(current, sizeof(current), url)) {
        if (out) {
            blob_url_set_detail(out, blob_url_detail_for(BLOB_URL_ERR_INVALID));
        }
        blob_url_log_fail(NULL, BLOB_URL_ERR_INVALID);
        return BLOB_URL_ERR_INVALID;
    }
    for (;;) {
        const char *step;

        if (spins > max_redir + 2) {
            err = BLOB_URL_ERR_REDIRECTS;
            break;
        }
        spins++;
        step = blob_url_one_hop(store_index, store, database, cell, current, opts, cap,
                                timeout, connect, next, sizeof(next), host, sizeof(host),
                                out);
        if (step != g_blob_url_follow) {
            err = step;
            break;
        }
        step = blob_url_count_redirect(&redirects, max_redir);
        if (step || !blob_copy_text(current, sizeof(current), next)) {
            err = step ? step : BLOB_URL_ERR_INVALID;
            break;
        }
    }
    if (err) {
        if (out && out->detail[0] == '\0') {
            blob_url_set_detail(out, blob_url_detail_for(err));
        }
        blob_url_log_fail(host[0] != '\0' ? host : NULL, err);
        return err;
    }
    if (out) {
        out->redirect_count = redirects;
    }
    log_this(SR_BLOB, "Blob import host \"%s\" stored %d bytes", LOG_LEVEL_DEBUG, 2,
             host[0] != '\0' ? host : "(none)", out ? out->byte_len : 0);
    return NULL;
}
