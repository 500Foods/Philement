/*
 * CORS proxy target policy.
 *
 * HTTPS only. Private, loopback, link-local, and metadata addresses are
 * refused before a connection is opened. image/svg and image/svg+xml are
 * refused even though other image types are allowed.
 */

#ifndef CORS_POLICY_H
#define CORS_POLICY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>

#define CORS_PROXY_MAX_BYTES ((size_t)25 * 1024 * 1024)
#define CORS_PROXY_URL_MAX 8192
#define CORS_POLICY_HOST_MAX 254
#define CORS_POLICY_PIN_MAX 48

typedef enum CorsPolicyStatus {
    CORS_POLICY_OK = 0,
    CORS_POLICY_MISSING,
    CORS_POLICY_BAD_URL,
    CORS_POLICY_BLOCKED,
    CORS_POLICY_UNRESOLVED
} CorsPolicyStatus;

typedef struct CorsTarget {
    char host[CORS_POLICY_HOST_MAX];
    char pin[CORS_POLICY_PIN_MAX];
    int port;
    bool host_is_ipv6;
    bool pin_is_ipv6;
} CorsTarget;

CorsPolicyStatus cors_policy_check_url(const char *url, CorsTarget *out);
bool cors_policy_content_type_allowed(const char *content_type, char *normalized,
                                      size_t normalized_len);
bool cors_policy_content_length_allowed(const char *value);
bool cors_policy_ipv4_blocked(uint32_t host_order);
bool cors_policy_ipv6_blocked(const unsigned char *bytes);
bool cors_policy_numeric_host(const char *host);
bool cors_policy_parse_ipv4(const char *host, uint32_t *host_order, char *pin,
                            size_t pin_len);
bool cors_policy_name_blocked(const char *host_lower);
CorsPolicyStatus cors_policy_hostname_grammar(const char *host);
CorsPolicyStatus cors_policy_resolve(const char *host, CorsTarget *out);
bool cors_policy_parse_port(const char *text, int *port);
bool cors_policy_lowercase(const char *src, char *dst, size_t dst_len);
bool cors_policy_scheme_https(const char *url);
bool cors_policy_url_bytes_ok(const char *url, size_t len);
bool cors_policy_suffix(const char *host, const char *suffix);
bool cors_policy_set_pin(CorsTarget *out, const char *pin, bool is_ipv6);
bool cors_policy_store_type(const char *type, char *normalized, size_t normalized_len);
bool cors_policy_subtype_ok(const char *subtype);
bool cors_policy_bytes_zero(const unsigned char *bytes, size_t len);
bool cors_policy_format_addr(const struct sockaddr *sa, socklen_t len, char *pin,
                             size_t pin_len, bool *is_ipv6);
CorsPolicyStatus cors_policy_finish(CorsPolicyStatus status, CorsTarget *out);
void cors_policy_log(CorsPolicyStatus status, const CorsTarget *target);
CorsPolicyStatus cors_policy_classify(const char *host_lower, CorsTarget *out);
CorsPolicyStatus cors_policy_parse_authority(const char *url, CorsTarget *out);

#endif /* CORS_POLICY_H */
