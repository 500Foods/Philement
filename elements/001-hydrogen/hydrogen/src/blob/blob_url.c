/*
 * URL classification for blob import.
 *
 * Parse with curl_url, then the host policy, then getaddrinfo.
 * One denied answer rejects the whole set. The first allowed address is pinned.
 * An all-digit host is rejected before DNS. That blocks a decimal-IP bypass.
 * A literal private address is rejected before the allowlist, so a dotted
 * quad is not reclassified as a mere allowlist miss.
 */

#include <src/hydrogen.h>

#include <arpa/inet.h>
#include <curl/curl.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#include <src/blob/blob_url.h>

bool blob_url_ipv4_denied(uint32_t ip) {
    if ((ip & 0xFF000000u) == 0x00000000u) {
        return true;
    }
    if ((ip & 0xFF000000u) == 0x0A000000u) {
        return true;
    }
    if ((ip & 0xFFC00000u) == 0x64400000u) {
        return true;
    }
    if ((ip & 0xFF000000u) == 0x7F000000u) {
        return true;
    }
    if ((ip & 0xFFFF0000u) == 0xA9FE0000u) {
        return true;
    }
    if ((ip & 0xFFF00000u) == 0xAC100000u) {
        return true;
    }
    if ((ip & 0xFFFFFF00u) == 0xC0000000u) {
        return true;
    }
    if ((ip & 0xFFFFFF00u) == 0xC0000200u) {
        return true;
    }
    if ((ip & 0xFFFF0000u) == 0xC0A80000u) {
        return true;
    }
    if ((ip & 0xFFFE0000u) == 0xC6120000u) {
        return true;
    }
    if ((ip & 0xFFFFFF00u) == 0xC6336400u) {
        return true;
    }
    if ((ip & 0xFFFFFF00u) == 0xCB007100u) {
        return true;
    }
    if ((ip & 0xF0000000u) == 0xE0000000u) {
        return true;
    }
    if ((ip & 0xF0000000u) == 0xF0000000u) {
        return true;
    }
    return false;
}

bool blob_url_ipv6_denied(const unsigned char bytes[16]) {
    bool unspecified = true;
    bool loopback = true;
    bool mapped = true;
    size_t i;

    if (!bytes) {
        return true;
    }
    for (i = 0; i < 16; i++) {
        if (bytes[i] != 0) {
            unspecified = false;
        }
        if (i < 15 && bytes[i] != 0) {
            loopback = false;
        }
        if (i < 10 && bytes[i] != 0) {
            mapped = false;
        }
    }
    if (unspecified) {
        return true;
    }
    if (loopback && bytes[15] == 1) {
        return true;
    }
    if ((bytes[0] & 0xFEu) == 0xFCu) {
        return true;
    }
    if (bytes[0] == 0xFEu && (bytes[1] & 0xC0u) == 0x80u) {
        return true;
    }
    if (bytes[0] == 0xFFu) {
        return true;
    }
    if (bytes[0] == 0x20u && bytes[1] == 0x01u && bytes[2] == 0x0Du && bytes[3] == 0xB8u) {
        return true;
    }
    if (mapped && bytes[10] == 0xFFu && bytes[11] == 0xFFu) {
        uint32_t v4 = ((uint32_t)bytes[12] << 24) | ((uint32_t)bytes[13] << 16) |
                      ((uint32_t)bytes[14] << 8) | (uint32_t)bytes[15];

        return blob_url_ipv4_denied(v4);
    }
    return false;
}

bool blob_url_literal_denied(const char *host) {
    unsigned char v6[16];
    struct in_addr v4;

    if (!host || host[0] == '\0') {
        return false;
    }
    if (inet_pton(AF_INET, host, &v4) == 1) {
        return blob_url_ipv4_denied(ntohl(v4.s_addr));
    }
    if (inet_pton(AF_INET6, host, v6) == 1) {
        return blob_url_ipv6_denied(v6);
    }
    return false;
}

bool blob_url_sockaddr_denied(const struct sockaddr *sa, socklen_t len) {
    if (!sa) {
        return true;
    }
    if (sa->sa_family == AF_INET) {
        struct sockaddr_in in4;

        if (len < sizeof(in4)) {
            return true;
        }
        memcpy(&in4, sa, sizeof(in4));
        return blob_url_ipv4_denied(ntohl(in4.sin_addr.s_addr));
    }
    if (sa->sa_family == AF_INET6) {
        struct sockaddr_in6 in6;

        if (len < sizeof(in6)) {
            return true;
        }
        memcpy(&in6, sa, sizeof(in6));
        return blob_url_ipv6_denied(in6.sin6_addr.s6_addr);
    }
    return true;
}

bool blob_url_answers_denied(const struct addrinfo *list) {
    const struct addrinfo *ai;

    if (!list) {
        return true;
    }
    for (ai = list; ai; ai = ai->ai_next) {
        if (!ai->ai_addr ||
            blob_url_sockaddr_denied(ai->ai_addr, (socklen_t)ai->ai_addrlen)) {
            return true;
        }
    }
    return false;
}

bool blob_url_lower_host(const char *host, char *dst, size_t dst_len) {
    size_t n;
    size_t i;

    if (!host || !dst || dst_len == 0) {
        return false;
    }
    n = strlen(host);
    if (n == 0 || n >= dst_len) {
        return false;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)host[i];

        if (c <= 0x20u || c == 0x7Fu) {
            return false;
        }
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - (unsigned char)('A' - 'a'));
        }
        dst[i] = (char)c;
    }
    dst[n] = '\0';
    return true;
}

bool blob_url_all_digits(const char *host) {
    size_t i;

    if (!host || host[0] == '\0') {
        return false;
    }
    for (i = 0; host[i] != '\0'; i++) {
        if (host[i] < '0' || host[i] > '9') {
            return false;
        }
    }
    return true;
}

bool blob_url_name_blocked(const char *host) {
    size_t n;

    if (!host || host[0] == '\0') {
        return true;
    }
    if (strcmp(host, "localhost") == 0) {
        return true;
    }
    n = strlen(host);
    if (n > 10 && strcmp(host + n - 10, ".localhost") == 0) {
        return true;
    }
    if (n > 6 && strcmp(host + n - 6, ".local") == 0) {
        return true;
    }
    if (n > 9 && strcmp(host + n - 9, ".internal") == 0) {
        return true;
    }
    return false;
}

bool blob_url_scheme_allowed(const BlobUrlImportConfig *cfg, const char *scheme) {
    size_t i;

    if (!cfg || !scheme) {
        return false;
    }
    if (strcmp(scheme, "file") == 0 || strcmp(scheme, "gopher") == 0 ||
        strcmp(scheme, "ftp") == 0 || strcmp(scheme, "dict") == 0 ||
        strcmp(scheme, "data") == 0) {
        return false;
    }
    for (i = 0; i < cfg->AllowedSchemeCount && i < BLOBS_URL_SCHEME_MAX; i++) {
        if (cfg->AllowedSchemes[i] && strcmp(cfg->AllowedSchemes[i], scheme) == 0) {
            return true;
        }
    }
    return false;
}

bool blob_url_port_allowed(const BlobUrlImportConfig *cfg, int port) {
    size_t i;
    bool http = false;

    if (!cfg) {
        return false;
    }
    if (port == 443) {
        return true;
    }
    for (i = 0; i < cfg->AllowedSchemeCount && i < BLOBS_URL_SCHEME_MAX; i++) {
        if (cfg->AllowedSchemes[i] && strcmp(cfg->AllowedSchemes[i], "http") == 0) {
            http = true;
        }
    }
    return http && port == 80;
}

bool blob_url_host_listed(char *const *list, size_t count, const char *host) {
    size_t i;
    size_t host_len;

    if (!list || !host) {
        return false;
    }
    host_len = strlen(host);
    for (i = 0; i < count; i++) {
        char rule[BLOB_URL_HOST_CAP + 1];

        if (!list[i] || !blob_url_lower_host(list[i], rule, sizeof(rule))) {
            continue;
        }
        if (rule[0] == '*' && rule[1] == '.') {
            const char *suffix = rule + 1;
            size_t suffix_len = strlen(suffix);
            if (host_len > suffix_len &&
                strcmp(host + host_len - suffix_len, suffix) == 0) {
                return true;
            }
            continue;
        }
        if (strcmp(rule, host) == 0) {
            return true;
        }
    }
    return false;
}

bool blob_url_header_allowed(const char *name, const char *value) {
    char lower[BLOB_URL_HEADER_NAME];
    size_t n;
    size_t i;

    if (!name || !value || name[0] == '\0' || value[0] == '\0') {
        return false;
    }
    n = strlen(name);
    if (n >= sizeof(lower) || strlen(value) >= BLOB_URL_HEADER_VALUE) {
        return false;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)name[i];

        if (c == '\r' || c == '\n') {
            return false;
        }
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - (unsigned char)('A' - 'a'));
        }
        lower[i] = (char)c;
    }
    lower[n] = '\0';
    for (i = 0; value[i] != '\0'; i++) {
        if (value[i] == '\r' || value[i] == '\n') {
            return false;
        }
    }
    if (strcmp(lower, "host") == 0 || strcmp(lower, "authorization") == 0 ||
        strcmp(lower, "cookie") == 0) {
        return false;
    }
    if (strncmp(lower, "x-forwarded-", 12) == 0) {
        return false;
    }
    return true;
}

bool blob_url_parse_port(const char *text, int *port) {
    char *end = NULL;
    long value;

    if (!text || !port || text[0] == '\0') {
        return false;
    }
    errno = 0;
    value = strtol(text, &end, 10);
    if (errno != 0 || !end || *end != '\0' || value < 1 || value > 65535) {
        return false;
    }
    *port = (int)value;
    return true;
}

void blob_url_scratch_free(BlobUrlScratch *scratch) {
    if (!scratch) {
        return;
    }
    curl_free(scratch->scheme);
    curl_free(scratch->host);
    curl_free(scratch->port_text);
    curl_free(scratch->rebuilt);
    curl_url_cleanup(scratch->cu);
    memset(scratch, 0, sizeof(*scratch));
}

bool blob_url_fill_pin(BlobUrlPin *pin, const struct addrinfo *ai) {
    char ip[BLOB_URL_ADDR_CAP];
    int wrote;

    if (!pin || !ai || !ai->ai_addr) {
        return false;
    }
    if (ai->ai_family == AF_INET) {
        struct sockaddr_in in4;

        if (ai->ai_addrlen < sizeof(in4)) {
            return false;
        }
        memcpy(&in4, ai->ai_addr, sizeof(in4));
        if (!inet_ntop(AF_INET, &in4.sin_addr, ip, sizeof(ip))) {
            return false;
        }
        pin->pin_ipv6 = false;
    } else if (ai->ai_family == AF_INET6) {
        struct sockaddr_in6 in6;

        if (ai->ai_addrlen < sizeof(in6)) {
            return false;
        }
        memcpy(&in6, ai->ai_addr, sizeof(in6));
        if (!inet_ntop(AF_INET6, &in6.sin6_addr, ip, sizeof(ip))) {
            return false;
        }
        pin->pin_ipv6 = true;
    } else {
        return false;
    }
    if (!blob_copy_text(pin->address, sizeof(pin->address), ip)) {
        return false;
    }
    pin->host_ipv6 = strchr(pin->host, ':') != NULL;
    if (pin->host_ipv6) {
        wrote = snprintf(pin->resolve, sizeof(pin->resolve), "[%s]:%d:[%s]",
                         pin->host, pin->port, ip);
    } else if (pin->pin_ipv6) {
        wrote = snprintf(pin->resolve, sizeof(pin->resolve), "%s:%d:[%s]",
                         pin->host, pin->port, ip);
    } else {
        wrote = snprintf(pin->resolve, sizeof(pin->resolve), "%s:%d:%s",
                         pin->host, pin->port, ip);
    }
    return wrote > 0 && (size_t)wrote < sizeof(pin->resolve);
}

const char *blob_url_resolve(BlobUrlPin *pin) {
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    char service[8];
    unsigned char v6[16];
    struct in_addr v4;
    int flags = 0;
    int rc;

    if (!pin || pin->host[0] == '\0' || pin->port < 1) {
        return BLOB_URL_ERR_INVALID;
    }
    if (inet_pton(AF_INET, pin->host, &v4) == 1) {
        if (blob_url_ipv4_denied(ntohl(v4.s_addr))) {
            return BLOB_URL_ERR_SSRF;
        }
        flags = AI_NUMERICHOST;
    } else if (inet_pton(AF_INET6, pin->host, v6) == 1) {
        if (blob_url_ipv6_denied(v6)) {
            return BLOB_URL_ERR_SSRF;
        }
        flags = AI_NUMERICHOST;
    }
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = flags;
    snprintf(service, sizeof(service), "%d", pin->port);
    rc = getaddrinfo(pin->host, service, &hints, &res);
    if (rc != 0 || blob_url_answers_denied(res)) {
        if (rc == 0) {
            freeaddrinfo(res);
        }
        return BLOB_URL_ERR_SSRF;
    }
    if (!blob_url_fill_pin(pin, res)) {
        freeaddrinfo(res);
        return BLOB_URL_ERR_IO;
    }
    freeaddrinfo(res);
    return NULL;
}

const char *blob_url_classify(const BlobUrlImportConfig *cfg, const char *url,
                              BlobUrlPin *pin) {
    BlobUrlScratch scratch;
    const char *err = NULL;
    unsigned int set_flags = CURLU_NON_SUPPORT_SCHEME | CURLU_DISALLOW_USER;

    if (pin) {
        memset(pin, 0, sizeof(*pin));
    }
    if (!cfg || !url || !pin || url[0] == '\0' || strlen(url) >= BLOB_URL_URL_CAP) {
        return BLOB_URL_ERR_INVALID;
    }
    memset(&scratch, 0, sizeof(scratch));
    scratch.cu = curl_url();
    if (!scratch.cu) {
        return BLOB_URL_ERR_IO;
    }
    if (curl_url_set(scratch.cu, CURLUPART_URL, url, set_flags) != CURLUE_OK ||
        curl_url_get(scratch.cu, CURLUPART_SCHEME, &scratch.scheme, 0) != CURLUE_OK ||
        !scratch.scheme) {
        blob_url_scratch_free(&scratch);
        return BLOB_URL_ERR_INVALID;
    }
    if (!blob_url_scheme_allowed(cfg, scratch.scheme) ||
        !blob_copy_text(pin->scheme, sizeof(pin->scheme), scratch.scheme)) {
        blob_url_scratch_free(&scratch);
        return BLOB_URL_ERR_INVALID;
    }
    if (curl_url_get(scratch.cu, CURLUPART_HOST, &scratch.host, 0) != CURLUE_OK ||
        !scratch.host ||
        !blob_url_lower_host(scratch.host, pin->host, sizeof(pin->host))) {
        blob_url_scratch_free(&scratch);
        return BLOB_URL_ERR_INVALID;
    }
    if (pin->host[0] != '\0') {
        size_t n = strlen(pin->host);

        if (n > 1 && pin->host[n - 1] == '.') {
            pin->host[n - 1] = '\0';
            n--;
        }
        /* curl_url_get returns an IPv6 host in brackets. inet_pton does not. */
        if (n >= 2 && pin->host[0] == '[' && pin->host[n - 1] == ']') {
            memmove(pin->host, pin->host + 1, n - 2);
            pin->host[n - 2] = '\0';
        }
    }
    if (pin->host[0] == '\0') {
        blob_url_scratch_free(&scratch);
        return BLOB_URL_ERR_INVALID;
    }
    if (blob_url_name_blocked(pin->host) || blob_url_all_digits(pin->host)) {
        blob_url_scratch_free(&scratch);
        return BLOB_URL_ERR_SSRF;
    }
    if (curl_url_get(scratch.cu, CURLUPART_PORT, &scratch.port_text,
                     CURLU_DEFAULT_PORT) != CURLUE_OK ||
        !blob_url_parse_port(scratch.port_text, &pin->port) ||
        !blob_url_port_allowed(cfg, pin->port)) {
        blob_url_scratch_free(&scratch);
        return BLOB_URL_ERR_INVALID;
    }
    if (blob_url_literal_denied(pin->host)) {
        blob_url_scratch_free(&scratch);
        return BLOB_URL_ERR_SSRF;
    }
    if (cfg->HostAllowCount > 0 &&
        !blob_url_host_listed(cfg->HostAllowlist, cfg->HostAllowCount, pin->host)) {
        err = BLOB_URL_ERR_HOST;
    }
    if (!err && blob_url_host_listed(cfg->HostDenylist, cfg->HostDenyCount, pin->host)) {
        err = BLOB_URL_ERR_HOST;
    }
    if (!err) {
        err = blob_url_resolve(pin);
    }
    if (!err) {
        char bracketed[BLOB_URL_HOST_CAP + 3];
        const char *set_host = pin->host;

        /* curl_url_set rejects a bare IPv6 host. The pin stays unbracketed. */
        if (strchr(pin->host, ':') != NULL) {
            int wrote = snprintf(bracketed, sizeof(bracketed), "[%s]", pin->host);

            if (wrote < 3 || (size_t)wrote >= sizeof(bracketed)) {
                err = BLOB_URL_ERR_INVALID;
            } else {
                set_host = bracketed;
            }
        }
        if (!err &&
            (curl_url_set(scratch.cu, CURLUPART_HOST, set_host, 0) != CURLUE_OK ||
             curl_url_get(scratch.cu, CURLUPART_URL, &scratch.rebuilt, 0) != CURLUE_OK ||
             !scratch.rebuilt ||
             !blob_copy_text(pin->url, sizeof(pin->url), scratch.rebuilt))) {
            err = BLOB_URL_ERR_INVALID;
        }
    }
    blob_url_scratch_free(&scratch);
    return err;
}

bool blob_url_next_url(const char *current, const char *location, char *out,
                       size_t out_len) {
    CURLU *handle;
    char *full = NULL;
    bool ok = false;

    if (!current || !location || !out || out_len == 0 || location[0] == '\0') {
        return false;
    }
    out[0] = '\0';
    handle = curl_url();
    if (!handle) {
        return false;
    }
    if (curl_url_set(handle, CURLUPART_URL, current, 0) == CURLUE_OK &&
        curl_url_set(handle, CURLUPART_URL, location, 0) == CURLUE_OK &&
        curl_url_get(handle, CURLUPART_URL, &full, 0) == CURLUE_OK && full &&
        strlen(full) < out_len) {
        memcpy(out, full, strlen(full) + 1);
        ok = true;
    }
    curl_free(full);
    curl_url_cleanup(handle);
    return ok;
}

const char *blob_url_count_redirect(int *count, int max_redirects) {
    if (!count || max_redirects < 0) {
        return BLOB_URL_ERR_IO;
    }
    if (*count >= 2147483647) {
        return BLOB_URL_ERR_REDIRECTS;
    }
    *count += 1;
    if (*count > max_redirects) {
        return BLOB_URL_ERR_REDIRECTS;
    }
    return NULL;
}
