/*
 * CORS proxy fetch.
 *
 * The socket callback refuses any address the policy would refuse, so a
 * DNS pin that curl does not honor still cannot reach a private target.
 * The caller Authorization header is not copied onto the outbound request.
 */

#include <src/hydrogen.h>

#include <curl/curl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#include "cors_fetch.h"

bool cors_fetch_build_resolve(const CorsTarget *target, char *dst, size_t dst_len) {
    int wrote;

    if (!target || !dst || dst_len == 0 || target->host[0] == '\0' || target->pin[0] == '\0') {
        return false;
    }
    if (target->host_is_ipv6) {
        wrote = snprintf(dst, dst_len, "[%s]:%d:[%s]", target->host, target->port, target->pin);
    } else if (target->pin_is_ipv6) {
        wrote = snprintf(dst, dst_len, "%s:%d:[%s]", target->host, target->port, target->pin);
    } else {
        wrote = snprintf(dst, dst_len, "%s:%d:%s", target->host, target->port, target->pin);
    }
    return wrote > 0 && (size_t)wrote < dst_len;
}

bool cors_fetch_header_name_is(const char *line, size_t line_len, const char *name,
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

// cppcheck-suppress[constParameterCallback] - libcurl write callback requires char*
size_t cors_fetch_write(char *ptr, size_t size, size_t nmemb, void *userdata) {
    CorsFetchBuf *buf = userdata;
    size_t incoming;
    size_t need;

    if (!buf) {
        return 0;
    }
    if (size == 0 || nmemb == 0) {
        return 0;
    }
    if (nmemb > SIZE_MAX / size) {
        buf->too_big = true;
        return 0;
    }
    incoming = size * nmemb;
    if (!ptr) {
        return 0;
    }
    if (buf->alloc_failed || buf->too_big || buf->bad_type || buf->blocked_connect) {
        return 0;
    }
    if (incoming > CORS_PROXY_MAX_BYTES || buf->len > CORS_PROXY_MAX_BYTES - incoming) {
        buf->too_big = true;
        return 0;
    }
    need = buf->len + incoming;
    if (need > buf->cap) {
        size_t cap = buf->cap == 0 ? 4096u : buf->cap;
        unsigned char *next;

        while (cap < need) {
            if (cap > CORS_PROXY_MAX_BYTES / 2u) {
                cap = need;
                break;
            }
            cap *= 2u;
        }
        next = realloc(buf->body, cap);
        if (!next) {
            buf->alloc_failed = true;
            return 0;
        }
        buf->body = next;
        buf->cap = cap;
    }
    memcpy(buf->body + buf->len, ptr, incoming);
    buf->len = need;
    return incoming;
}

// cppcheck-suppress[constParameterCallback] - libcurl header callback requires char*
size_t cors_fetch_header(char *buffer, size_t size, size_t nitems, void *userdata) {
    CorsFetchBuf *buf = userdata;
    size_t total;
    const char *value = NULL;
    size_t value_len = 0;
    char token[160];

    if (!buf) {
        return 0;
    }
    if (size == 0 || nitems == 0) {
        return 0;
    }
    if (nitems > SIZE_MAX / size) {
        return 0;
    }
    total = size * nitems;
    if (!buffer) {
        return 0;
    }
    if (total >= 5 && buffer[0] == 'H' && buffer[1] == 'T' && buffer[2] == 'T' &&
        buffer[3] == 'P' && buffer[4] == '/') {
        buf->saw_type = false;
        buf->content_type[0] = '\0';
        return total;
    }
    if (cors_fetch_header_name_is(buffer, total, "content-type", &value, &value_len)) {
        size_t copy = value_len;
        if (copy >= sizeof(token)) {
            copy = sizeof(token) - 1u;
        }
        memcpy(token, value, copy);
        token[copy] = '\0';
        if (!cors_policy_content_type_allowed(token, buf->content_type, sizeof(buf->content_type))) {
            buf->bad_type = true;
            buf->saw_type = false;
            return 0;
        }
        buf->saw_type = true;
        return total;
    }
    if (cors_fetch_header_name_is(buffer, total, "content-length", &value, &value_len)) {
        if (value_len >= sizeof(token)) {
            buf->too_big = true;
            return 0;
        }
        memcpy(token, value, value_len);
        token[value_len] = '\0';
        if (!cors_policy_content_length_allowed(token)) {
            buf->too_big = true;
            return 0;
        }
    }
    return total;
}

curl_socket_t cors_fetch_open_socket(void *clientp, curlsocktype purpose,
                                    struct curl_sockaddr *address) {
    CorsFetchBuf *buf = clientp;
    struct sockaddr_storage storage;
    curl_socket_t fd;

    (void)purpose;
    if (!address || address->addrlen < (unsigned int)sizeof(struct sockaddr) ||
        address->addrlen > sizeof(storage)) {
        if (buf) {
            buf->blocked_connect = true;
        }
        return CURL_SOCKET_BAD;
    }
    memset(&storage, 0, sizeof(storage));
    memcpy(&storage, &address->addr, address->addrlen);
    if (storage.ss_family == AF_INET) {
        struct sockaddr_in in4;

        if (address->addrlen < sizeof(in4)) {
            if (buf) {
                buf->blocked_connect = true;
            }
            return CURL_SOCKET_BAD;
        }
        memcpy(&in4, &storage, sizeof(in4));
        if (cors_policy_ipv4_blocked(ntohl(in4.sin_addr.s_addr))) {
            if (buf) {
                buf->blocked_connect = true;
            }
            return CURL_SOCKET_BAD;
        }
    } else if (storage.ss_family == AF_INET6) {
        struct sockaddr_in6 in6;

        if (address->addrlen < sizeof(in6)) {
            if (buf) {
                buf->blocked_connect = true;
            }
            return CURL_SOCKET_BAD;
        }
        memcpy(&in6, &storage, sizeof(in6));
        if (cors_policy_ipv6_blocked(in6.sin6_addr.s6_addr)) {
            if (buf) {
                buf->blocked_connect = true;
            }
            return CURL_SOCKET_BAD;
        }
    } else {
        if (buf) {
            buf->blocked_connect = true;
        }
        return CURL_SOCKET_BAD;
    }
    fd = socket(storage.ss_family, address->socktype, address->protocol);
    if (fd == CURL_SOCKET_BAD) {
        return CURL_SOCKET_BAD;
    }
    return fd;
}

void cors_fetch_release(CURL *curl, struct curl_slist *resolve, struct curl_slist *headers,
                        CorsFetchBuf *buf, bool keep) {
    if (curl) {
        curl_easy_cleanup(curl);
    }
    curl_slist_free_all(resolve);
    curl_slist_free_all(headers);
    if (buf && !keep) {
        free(buf->body);
        buf->body = NULL;
        buf->len = 0;
    }
}

void cors_fetch_result_clear(CorsFetchResult *result) {
    if (!result) {
        return;
    }
    free(result->body);
    result->body = NULL;
    result->body_len = 0;
}

void cors_fetch_set_message(CorsFetchResult *out, unsigned int status, const char *error,
                            const char *message) {
    if (!out) {
        return;
    }
    out->http_status = status;
    out->error[0] = '\0';
    out->message[0] = '\0';
    if (error) {
        snprintf(out->error, sizeof(out->error), "%s", error);
    }
    if (message) {
        snprintf(out->message, sizeof(out->message), "%s", message);
    }
}

bool cors_fetch_map_result(CorsFetchBuf *buf, CURLcode rc, long upstream,
                           const CorsTarget *target, CorsFetchResult *out) {
    const char *host = (target && target->host[0] != '\0') ? target->host : NULL;

    if (!buf || !out) {
        return false;
    }
    if (buf->bad_type) {
        cors_fetch_set_message(out, MHD_HTTP_UNSUPPORTED_MEDIA_TYPE, "Unsupported media type",
                               "Only images and PDF are allowed");
        return false;
    }
    if (buf->too_big || rc == CURLE_FILESIZE_EXCEEDED) {
        cors_fetch_set_message(out, MHD_HTTP_CONTENT_TOO_LARGE, "Response too large",
                               "The target response exceeds 25 MB");
        return false;
    }
    if (buf->blocked_connect) {
        if (host) {
            log_this(SR_API, "CORS proxy refused a blocked connect to %s", LOG_LEVEL_ALERT, 1,
                     host);
        } else {
            log_this(SR_API, "CORS proxy refused a blocked connect", LOG_LEVEL_ALERT, 0);
        }
        cors_fetch_set_message(out, MHD_HTTP_FORBIDDEN, "Blocked target",
                               "The target address is not allowed");
        return false;
    }
    if (buf->alloc_failed) {
        cors_fetch_set_message(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "Fetch failed",
                               "The proxy could not allocate memory");
        return false;
    }
    if (rc == CURLE_OPERATION_TIMEDOUT) {
        cors_fetch_set_message(out, MHD_HTTP_GATEWAY_TIMEOUT, "Gateway timeout",
                               "The target did not respond in time");
        return false;
    }
    if (rc != CURLE_OK) {
        cors_fetch_set_message(out, MHD_HTTP_BAD_GATEWAY, "Bad gateway",
                               "The target request failed");
        return false;
    }
    if (upstream >= 300 && upstream <= 399) {
        cors_fetch_set_message(out, MHD_HTTP_BAD_GATEWAY, "Bad gateway",
                               "The target returned a redirect");
        return false;
    }
    if (upstream != 200) {
        cors_fetch_set_message(out, MHD_HTTP_BAD_GATEWAY, "Bad gateway",
                               "The target returned an error");
        return false;
    }
    if (!buf->saw_type || buf->content_type[0] == '\0') {
        cors_fetch_set_message(out, MHD_HTTP_UNSUPPORTED_MEDIA_TYPE, "Unsupported media type",
                               "Only images and PDF are allowed");
        return false;
    }
    out->http_status = MHD_HTTP_OK;
    out->body = buf->body;
    out->body_len = buf->len;
    buf->body = NULL;
    buf->len = 0;
    snprintf(out->content_type, sizeof(out->content_type), "%s", buf->content_type);
    out->error[0] = '\0';
    out->message[0] = '\0';
    if (host) {
        log_this(SR_API, "CORS proxy fetched %s (%zu bytes, %s)", LOG_LEVEL_DEBUG, 3, host,
                 out->body_len, out->content_type);
    }
    return true;
}

void cors_fetch_apply_options(CURL *curl, const char *url, const CorsTarget *target,
                              struct curl_slist *resolve, struct curl_slist *headers,
                              CorsFetchBuf *buf) {
    long family;

    if (!curl || !url || !target || !buf) {
        return;
    }
    family = target->pin_is_ipv6 ? CURL_IPRESOLVE_V6 : CURL_IPRESOLVE_V4;
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 0L);
    curl_easy_setopt(curl, CURLOPT_PROXY, "");
    curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)CORS_PROXY_MAX_BYTES);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_DNS_CACHE_TIMEOUT, 0L);
    curl_easy_setopt(curl, CURLOPT_IPRESOLVE, family);
    curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, cors_fetch_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, buf);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, cors_fetch_header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, buf);
    curl_easy_setopt(curl, CURLOPT_OPENSOCKETFUNCTION, cors_fetch_open_socket);
    curl_easy_setopt(curl, CURLOPT_OPENSOCKETDATA, buf);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Hydrogen-CORS-Proxy");
}

bool cors_fetch_url(const char *url, const CorsTarget *target, CorsFetchResult *out) {
    CURL *curl = NULL;
    struct curl_slist *resolve = NULL;
    struct curl_slist *headers = NULL;
    CorsFetchBuf buf;
    char resolve_entry[384];
    CURLcode rc;
    long upstream = 0;
    bool keep = false;

    if (!out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (!url || url[0] == '\0' || !target || target->host[0] == '\0' || target->pin[0] == '\0') {
        cors_fetch_set_message(out, MHD_HTTP_BAD_REQUEST, "Bad URL",
                               "The url parameter must be an https URL");
        return false;
    }
    memset(&buf, 0, sizeof(buf));
    if (!cors_fetch_build_resolve(target, resolve_entry, sizeof(resolve_entry))) {
        cors_fetch_set_message(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "Fetch failed",
                               "Fetch could not start");
        return false;
    }
    curl = curl_easy_init();
    resolve = curl_slist_append(NULL, resolve_entry);
    headers = curl_slist_append(NULL, "Accept: image/*,application/pdf");
    if (!curl || !resolve || !headers) {
        cors_fetch_set_message(out, MHD_HTTP_INTERNAL_SERVER_ERROR, "Fetch failed",
                               "Fetch could not start");
        cors_fetch_release(curl, resolve, headers, &buf, false);
        return false;
    }
    cors_fetch_apply_options(curl, url, target, resolve, headers, &buf);
    rc = curl_easy_perform(curl);
    if (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &upstream) != CURLE_OK) {
        upstream = 0;
    }
    keep = cors_fetch_map_result(&buf, rc, upstream, target, out);
    cors_fetch_release(curl, resolve, headers, &buf, keep);
    return out->http_status == MHD_HTTP_OK;
}
