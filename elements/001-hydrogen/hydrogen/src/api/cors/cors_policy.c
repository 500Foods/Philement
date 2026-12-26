/*
 * CORS proxy target policy.
 *
 * IP literals are classified here. Hostnames are resolved, and any private
 * address in the answer rejects the host. The chosen public address is
 * written to CorsTarget.pin for the caller to pin with CURLOPT_RESOLVE.
 */

#include <src/hydrogen.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

#include "cors_policy.h"

bool cors_policy_bytes_zero(const unsigned char *bytes, size_t len) {
    size_t i;

    if (!bytes && len > 0) {
        return false;
    }
    for (i = 0; i < len; i++) {
        if (bytes[i] != 0) {
            return false;
        }
    }
    return true;
}

bool cors_policy_ipv4_blocked(uint32_t host_order) {
    unsigned int a = (host_order >> 24) & 0xffu;
    unsigned int b = (host_order >> 16) & 0xffu;
    unsigned int c = (host_order >> 8) & 0xffu;

    if (a == 0u || a == 10u || a == 127u) {
        return true;
    }
    if (a == 100u && b >= 64u && b <= 127u) {
        return true;
    }
    if (a == 169u && b == 254u) {
        return true;
    }
    if (a == 172u && b >= 16u && b <= 31u) {
        return true;
    }
    if (a == 192u && b == 0u && (c == 0u || c == 2u)) {
        return true;
    }
    if (a == 192u && b == 88u && c == 99u) {
        return true;
    }
    if (a == 192u && b == 168u) {
        return true;
    }
    if (a == 198u && (b == 18u || b == 19u)) {
        return true;
    }
    if (a == 198u && b == 51u && c == 100u) {
        return true;
    }
    if (a == 203u && b == 0u && c == 113u) {
        return true;
    }
    return a >= 224u;
}

bool cors_policy_ipv6_blocked(const unsigned char *bytes) {
    if (!bytes) {
        return true;
    }
    if (cors_policy_bytes_zero(bytes, 12)) {
        return true;
    }
    if (cors_policy_bytes_zero(bytes, 10) && bytes[10] == 0xffu && bytes[11] == 0xffu) {
        return true;
    }
    if (bytes[0] == 0xfeu && (bytes[1] & 0xc0u) == 0x80u) {
        return true;
    }
    if (bytes[0] == 0xfeu && (bytes[1] & 0xc0u) == 0xc0u) {
        return true;
    }
    if ((bytes[0] & 0xfeu) == 0xfcu) {
        return true;
    }
    if (bytes[0] == 0xffu) {
        return true;
    }
    if (bytes[0] == 0x01u && bytes[1] == 0x00u && cors_policy_bytes_zero(bytes + 2, 6)) {
        return true;
    }
    if (bytes[0] == 0x20u && bytes[1] == 0x01u && bytes[2] == 0x0du && bytes[3] == 0xb8u) {
        return true;
    }
    if (bytes[0] == 0x20u && bytes[1] == 0x01u && bytes[2] == 0x00u && bytes[3] == 0x00u) {
        return true;
    }
    if (bytes[0] == 0x20u && bytes[1] == 0x01u && bytes[2] == 0x00u && bytes[3] == 0x02u &&
        bytes[4] == 0x00u && bytes[5] == 0x00u) {
        return true;
    }
    if (bytes[0] == 0x20u && bytes[1] == 0x01u && bytes[2] == 0x00u &&
        (bytes[3] & 0xf0u) == 0x10u) {
        return true;
    }
    if (bytes[0] == 0x00u && bytes[1] == 0x64u && bytes[2] == 0xffu && bytes[3] == 0x9bu &&
        cors_policy_bytes_zero(bytes + 4, 8)) {
        return true;
    }
    if (bytes[0] == 0x00u && bytes[1] == 0x64u && bytes[2] == 0xffu && bytes[3] == 0x9bu &&
        bytes[4] == 0x00u && bytes[5] == 0x01u) {
        return true;
    }
    if (bytes[0] == 0x20u && bytes[1] == 0x02u) {
        uint32_t embedded = ((uint32_t)bytes[2] << 24) | ((uint32_t)bytes[3] << 16) |
                            ((uint32_t)bytes[4] << 8) | (uint32_t)bytes[5];

        return cors_policy_ipv4_blocked(embedded);
    }
    return false;
}

bool cors_policy_lowercase(const char *src, char *dst, size_t dst_len) {
    size_t i;

    if (!src || !dst || dst_len == 0) {
        return false;
    }
    for (i = 0; src[i] != '\0'; i++) {
        unsigned char c = (unsigned char)src[i];

        if (i + 1 >= dst_len) {
            return false;
        }
        if (c >= 'A' && c <= 'Z') {
            dst[i] = (char)(c - (unsigned char)('A' - 'a'));
        } else {
            dst[i] = (char)c;
        }
    }
    dst[i] = '\0';
    return true;
}

bool cors_policy_suffix(const char *host, const char *suffix) {
    size_t host_len;
    size_t suffix_len;

    if (!host || !suffix) {
        return false;
    }
    host_len = strlen(host);
    suffix_len = strlen(suffix);
    if (host_len == suffix_len) {
        return strcmp(host, suffix) == 0;
    }
    if (host_len > suffix_len + 1 && host[host_len - suffix_len - 1] == '.') {
        return strcmp(host + (host_len - suffix_len), suffix) == 0;
    }
    return false;
}

bool cors_policy_name_blocked(const char *host_lower) {
    static const char *const names[] = {
        "localhost",
        "localhost.localdomain",
        "metadata",
        "metadata.google.internal",
        "metadata.google.com",
        "metadata.internal",
        "local",
        "localdomain",
        "internal",
        "intranet",
        "lan",
        "home",
        "corp",
        "home.arpa",
        "alt"
    };
    size_t i;

    if (!host_lower || host_lower[0] == '\0') {
        return false;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (cors_policy_suffix(host_lower, names[i])) {
            return true;
        }
    }
    return false;
}

bool cors_policy_numeric_host(const char *host) {
    size_t i;
    bool digit = false;
    bool other = false;

    if (!host || host[0] == '\0') {
        return false;
    }
    if (host[0] == '0' && (host[1] == 'x' || host[1] == 'X')) {
        return true;
    }
    for (i = 0; host[i] != '\0'; i++) {
        char c = host[i];

        if (c >= '0' && c <= '9') {
            digit = true;
        } else if (c != '.') {
            other = true;
        }
    }
    return digit && !other;
}

bool cors_policy_parse_ipv4(const char *host, uint32_t *host_order, char *pin, size_t pin_len) {
    unsigned int parts[4] = {0, 0, 0, 0};
    size_t i = 0;
    int part = 0;
    unsigned int value = 0;
    int digits = 0;

    if (!host || !host_order) {
        return false;
    }
    while (host[i] != '\0' || digits > 0) {
        char c = host[i];

        if (c >= '0' && c <= '9') {
            unsigned int next;

            if (digits > 0 && value == 0u) {
                return false;
            }
            if (digits >= 3) {
                return false;
            }
            next = value * 10u + (unsigned int)(c - '0');
            if (next > 255u) {
                return false;
            }
            value = next;
            digits++;
            i++;
            continue;
        }
        if (digits == 0 || part >= 4) {
            return false;
        }
        parts[part] = value;
        part++;
        value = 0;
        digits = 0;
        if (c == '\0') {
            break;
        }
        if (c != '.' || part == 4) {
            return false;
        }
        i++;
    }
    if (part != 4) {
        return false;
    }
    *host_order = ((uint32_t)parts[0] << 24) | ((uint32_t)parts[1] << 16) |
                  ((uint32_t)parts[2] << 8) | (uint32_t)parts[3];
    if (!pin) {
        return true;
    }
    if (pin_len == 0) {
        return false;
    }
    {
        int wrote = snprintf(pin, pin_len, "%u.%u.%u.%u", parts[0], parts[1], parts[2], parts[3]);

        return wrote > 0 && (size_t)wrote < pin_len;
    }
}

bool cors_policy_parse_port(const char *text, int *port) {
    size_t i;
    unsigned long value = 0;

    if (!text || text[0] == '\0' || !port) {
        return false;
    }
    if (text[0] == '0') {
        return false;
    }
    for (i = 0; text[i] != '\0'; i++) {
        unsigned char c = (unsigned char)text[i];
        unsigned long next;

        if (c < '0' || c > '9') {
            return false;
        }
        next = value * 10ul + (unsigned long)(c - (unsigned char)'0');
        if (next > 65535ul) {
            return false;
        }
        value = next;
    }
    if (value == 0ul) {
        return false;
    }
    *port = (int)value;
    return true;
}

CorsPolicyStatus cors_policy_hostname_grammar(const char *host) {
    size_t i = 0;
    size_t label = 0;
    size_t labels = 0;
    bool letter = false;
    char first = '\0';

    if (!host || host[0] == '\0' || host[0] == '.' || host[0] == '-') {
        return CORS_POLICY_BAD_URL;
    }
    while (host[i] != '\0') {
        char c = host[i];

        if (c == '.') {
            if (label == 0 || host[i - 1] == '-') {
                return CORS_POLICY_BAD_URL;
            }
            labels++;
            label = 0;
            first = '\0';
            i++;
            if (host[i] == '\0' || host[i] == '.' || host[i] == '-') {
                return CORS_POLICY_BAD_URL;
            }
            continue;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return CORS_POLICY_BAD_URL;
        }
        if (c >= 'a' && c <= 'z') {
            letter = true;
        }
        if (label == 0) {
            first = c;
        }
        label++;
        if (label > 63) {
            return CORS_POLICY_BAD_URL;
        }
        i++;
    }
    if (label == 0 || host[i - 1] == '-') {
        return CORS_POLICY_BAD_URL;
    }
    labels++;
    if (!letter || first < 'a' || first > 'z') {
        return CORS_POLICY_BAD_URL;
    }
    if (labels < 2) {
        return CORS_POLICY_BLOCKED;
    }
    return CORS_POLICY_OK;
}

bool cors_policy_set_pin(CorsTarget *out, const char *pin, bool is_ipv6) {
    size_t len;

    if (!out || !pin) {
        return false;
    }
    len = strlen(pin);
    if (len + 1 > sizeof(out->pin)) {
        return false;
    }
    memcpy(out->pin, pin, len + 1);
    out->pin_is_ipv6 = is_ipv6;
    return true;
}

bool cors_policy_format_addr(const struct sockaddr *sa, socklen_t len, char *pin,
                             size_t pin_len, bool *is_ipv6) {
    if (!sa || !pin || !is_ipv6 || pin_len == 0 || pin_len > 65535u) {
        return false;
    }
    if (sa->sa_family == AF_INET && len >= (socklen_t)sizeof(struct sockaddr_in)) {
        struct sockaddr_in in4;
        uint32_t host_order;

        memcpy(&in4, sa, sizeof(in4));
        host_order = ntohl(in4.sin_addr.s_addr);
        if (cors_policy_ipv4_blocked(host_order)) {
            return false;
        }
        if (!inet_ntop(AF_INET, &in4.sin_addr, pin, (socklen_t)pin_len)) {
            return false;
        }
        *is_ipv6 = false;
        return true;
    }
    if (sa->sa_family == AF_INET6 && len >= (socklen_t)sizeof(struct sockaddr_in6)) {
        struct sockaddr_in6 in6;

        memcpy(&in6, sa, sizeof(in6));
        if (cors_policy_ipv6_blocked(in6.sin6_addr.s6_addr)) {
            return false;
        }
        if (!inet_ntop(AF_INET6, &in6.sin6_addr, pin, (socklen_t)pin_len)) {
            return false;
        }
        *is_ipv6 = true;
        return true;
    }
    return false;
}

CorsPolicyStatus cors_policy_resolve(const char *host, CorsTarget *out) {
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct addrinfo *ai;
    char pin[CORS_POLICY_PIN_MAX];
    bool pin_v6 = false;
    bool have = false;
    int lookup;

    if (!host || !out) {
        return CORS_POLICY_UNRESOLVED;
    }
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    lookup = getaddrinfo(host, NULL, &hints, &res);
    if (lookup != 0 || !res) {
        return CORS_POLICY_UNRESOLVED;
    }
    for (ai = res; ai != NULL; ai = ai->ai_next) {
        char one[CORS_POLICY_PIN_MAX];
        bool one_v6 = false;

        if (!cors_policy_format_addr(ai->ai_addr, ai->ai_addrlen, one, sizeof(one), &one_v6)) {
            freeaddrinfo(res);
            return CORS_POLICY_BLOCKED;
        }
        if (!have) {
            memcpy(pin, one, sizeof(pin));
            pin_v6 = one_v6;
            have = true;
        }
    }
    freeaddrinfo(res);
    if (!have || !cors_policy_set_pin(out, pin, pin_v6)) {
        return CORS_POLICY_UNRESOLVED;
    }
    return CORS_POLICY_OK;
}

void cors_policy_log(CorsPolicyStatus status, const CorsTarget *target) {
    const char *host = (target && target->host[0] != '\0') ? target->host : NULL;

    if (status == CORS_POLICY_BLOCKED) {
        if (host) {
            log_this(SR_API, "CORS proxy blocked host %s", LOG_LEVEL_ALERT, 1, host);
        } else {
            log_this(SR_API, "CORS proxy blocked a target", LOG_LEVEL_ALERT, 0);
        }
    } else if (status == CORS_POLICY_UNRESOLVED) {
        if (host) {
            log_this(SR_API, "CORS proxy could not resolve host %s", LOG_LEVEL_ERROR, 1, host);
        } else {
            log_this(SR_API, "CORS proxy could not resolve a target", LOG_LEVEL_ERROR, 0);
        }
    }
}

CorsPolicyStatus cors_policy_finish(CorsPolicyStatus status, CorsTarget *out) {
    if (out && status != CORS_POLICY_OK) {
        out->pin[0] = '\0';
        out->pin_is_ipv6 = false;
    }
    cors_policy_log(status, out);
    return status;
}

CorsPolicyStatus cors_policy_classify(const char *host_lower, CorsTarget *out) {
    if (!host_lower || !out) {
        return CORS_POLICY_BAD_URL;
    }
    if (cors_policy_name_blocked(host_lower)) {
        return CORS_POLICY_BLOCKED;
    }
    if (out->host_is_ipv6) {
        unsigned char bytes[16];
        char canon[CORS_POLICY_PIN_MAX];

        if (inet_pton(AF_INET6, out->host, bytes) != 1) {
            return CORS_POLICY_BAD_URL;
        }
        if (cors_policy_ipv6_blocked(bytes)) {
            return CORS_POLICY_BLOCKED;
        }
        if (!inet_ntop(AF_INET6, bytes, canon, (socklen_t)sizeof(canon))) {
            return CORS_POLICY_BAD_URL;
        }
        if (!cors_policy_set_pin(out, canon, true)) {
            return CORS_POLICY_BAD_URL;
        }
        return CORS_POLICY_OK;
    }
    if (cors_policy_numeric_host(host_lower)) {
        uint32_t host_order = 0;
        char pin[CORS_POLICY_PIN_MAX];

        if (!cors_policy_parse_ipv4(host_lower, &host_order, pin, sizeof(pin))) {
            return CORS_POLICY_BAD_URL;
        }
        if (cors_policy_ipv4_blocked(host_order)) {
            return CORS_POLICY_BLOCKED;
        }
        if (!cors_policy_set_pin(out, pin, false)) {
            return CORS_POLICY_BAD_URL;
        }
        return CORS_POLICY_OK;
    }
    {
        CorsPolicyStatus grammar = cors_policy_hostname_grammar(host_lower);

        if (grammar != CORS_POLICY_OK) {
            return grammar;
        }
    }
    return cors_policy_resolve(host_lower, out);
}

bool cors_policy_scheme_https(const char *url) {
    static const char scheme[] = "https://";
    size_t i;

    if (!url) {
        return false;
    }
    for (i = 0; scheme[i] != '\0'; i++) {
        unsigned char c = (unsigned char)url[i];

        if (c == 0) {
            return false;
        }
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - (unsigned char)('A' - 'a'));
        }
        if ((char)c != scheme[i]) {
            return false;
        }
    }
    return true;
}

bool cors_policy_url_bytes_ok(const char *url, size_t len) {
    size_t i;

    if (!url) {
        return false;
    }
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)url[i];

        if (c <= 32u || c >= 127u) {
            return false;
        }
    }
    return true;
}

CorsPolicyStatus cors_policy_parse_authority(const char *url, CorsTarget *out) {
    const char *rest;
    const char *end;
    char authority[300];
    size_t auth_len;
    int port = 443;
    bool ipv6 = false;

    if (!url || !out || !cors_policy_scheme_https(url)) {
        return CORS_POLICY_BAD_URL;
    }
    rest = url + 8;
    end = rest;
    while (*end != '\0' && *end != '/' && *end != '?' && *end != '#') {
        if (*end == '@' || *end == '\\' || *end == '%') {
            return CORS_POLICY_BAD_URL;
        }
        end++;
    }
    auth_len = (size_t)(end - rest);
    if (auth_len == 0 || auth_len >= sizeof(authority)) {
        return CORS_POLICY_BAD_URL;
    }
    memcpy(authority, rest, auth_len);
    authority[auth_len] = '\0';
    if (authority[0] == '[') {
        char *bracket = strchr(authority, ']');
        size_t inside;

        if (!bracket || bracket == authority + 1) {
            return CORS_POLICY_BAD_URL;
        }
        if (bracket[1] != '\0' && bracket[1] != ':') {
            return CORS_POLICY_BAD_URL;
        }
        inside = (size_t)(bracket - (authority + 1));
        if (inside == 0 || inside >= CORS_POLICY_HOST_MAX) {
            return CORS_POLICY_BAD_URL;
        }
        memcpy(out->host, authority + 1, inside);
        out->host[inside] = '\0';
        ipv6 = true;
        if (bracket[1] == ':') {
            if (!cors_policy_parse_port(bracket + 2, &port)) {
                return CORS_POLICY_BAD_URL;
            }
        }
    } else {
        char *colon = strchr(authority, ':');
        size_t host_len;

        if (colon) {
            if (strchr(colon + 1, ':') != NULL) {
                return CORS_POLICY_BAD_URL;
            }
            host_len = (size_t)(colon - authority);
            if (!cors_policy_parse_port(colon + 1, &port)) {
                return CORS_POLICY_BAD_URL;
            }
        } else {
            host_len = auth_len;
        }
        if (host_len == 0 || host_len >= CORS_POLICY_HOST_MAX) {
            return CORS_POLICY_BAD_URL;
        }
        memcpy(out->host, authority, host_len);
        out->host[host_len] = '\0';
    }
    out->port = port;
    out->host_is_ipv6 = ipv6;
    return CORS_POLICY_OK;
}

CorsPolicyStatus cors_policy_check_url(const char *url, CorsTarget *out) {
    CorsTarget local;
    CorsTarget *dst = out ? out : &local;
    char host_lower[CORS_POLICY_HOST_MAX];
    size_t len;
    CorsPolicyStatus status;

    memset(dst, 0, sizeof(*dst));
    if (!url || url[0] == '\0') {
        return CORS_POLICY_MISSING;
    }
    len = strlen(url);
    if (len > CORS_PROXY_URL_MAX || !cors_policy_url_bytes_ok(url, len)) {
        return cors_policy_finish(CORS_POLICY_BAD_URL, dst);
    }
    status = cors_policy_parse_authority(url, dst);
    if (status != CORS_POLICY_OK) {
        return cors_policy_finish(status, dst);
    }
    if (!cors_policy_lowercase(dst->host, host_lower, sizeof(host_lower))) {
        return cors_policy_finish(CORS_POLICY_BAD_URL, dst);
    }
    return cors_policy_finish(cors_policy_classify(host_lower, dst), dst);
}

bool cors_policy_subtype_ok(const char *subtype) {
    size_t i;

    if (!subtype || subtype[0] == '\0') {
        return false;
    }
    for (i = 0; subtype[i] != '\0'; i++) {
        char c = subtype[i];

        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '+' ||
            c == '-') {
            continue;
        }
        return false;
    }
    return true;
}

bool cors_policy_store_type(const char *type, char *normalized, size_t normalized_len) {
    size_t len;

    if (!type) {
        return false;
    }
    if (!normalized) {
        return true;
    }
    if (normalized_len == 0) {
        return false;
    }
    len = strlen(type);
    if (len + 1 > normalized_len) {
        normalized[0] = '\0';
        return false;
    }
    memcpy(normalized, type, len + 1);
    return true;
}

bool cors_policy_content_type_allowed(const char *content_type, char *normalized,
                                      size_t normalized_len) {
    char buf[128];
    size_t start = 0;
    size_t end;
    size_t i;
    size_t len;

    if (normalized && normalized_len > 0) {
        normalized[0] = '\0';
    }
    if (!content_type) {
        return false;
    }
    while (content_type[start] == ' ' || content_type[start] == '\t') {
        start++;
    }
    end = start;
    while (content_type[end] != '\0' && content_type[end] != ';') {
        end++;
    }
    while (end > start && (content_type[end - 1] == ' ' || content_type[end - 1] == '\t')) {
        end--;
    }
    len = end - start;
    if (len == 0 || len >= sizeof(buf)) {
        return false;
    }
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)content_type[start + i];

        if (c <= 32u || c >= 127u || c == ',') {
            return false;
        }
        if (c >= 'A' && c <= 'Z') {
            buf[i] = (char)(c - (unsigned char)('A' - 'a'));
        } else {
            buf[i] = (char)c;
        }
    }
    buf[len] = '\0';
    if (strcmp(buf, "application/pdf") == 0) {
        return cors_policy_store_type(buf, normalized, normalized_len);
    }
    if (strncmp(buf, "image/", 6) != 0) {
        return false;
    }
    if (!cors_policy_subtype_ok(buf + 6)) {
        return false;
    }
    if (strcmp(buf + 6, "svg") == 0 || strcmp(buf + 6, "svg+xml") == 0) {
        return false;
    }
    return cors_policy_store_type(buf, normalized, normalized_len);
}

bool cors_policy_content_length_allowed(const char *value) {
    size_t i;
    unsigned long long length = 0;

    if (!value) {
        return true;
    }
    if (value[0] == '\0') {
        return false;
    }
    for (i = 0; value[i] != '\0'; i++) {
        unsigned char c = (unsigned char)value[i];
        unsigned long long next;

        if (c < '0' || c > '9') {
            return false;
        }
        next = length * 10ull + (unsigned long long)(c - (unsigned char)'0');
        if (next > (unsigned long long)CORS_PROXY_MAX_BYTES) {
            return false;
        }
        length = next;
    }
    return true;
}
