/*
 * CORS proxy fetch.
 *
 * One libcurl transfer, pinned to CorsTarget.pin. Redirects are not
 * followed. The caller frees a successful body with cors_fetch_result_clear.
 */

#ifndef CORS_FETCH_H
#define CORS_FETCH_H

#include <curl/curl.h>
#include <stdbool.h>
#include <stddef.h>

#include "cors_policy.h"

typedef struct CorsFetchBuf {
    unsigned char *body;
    size_t len;
    size_t cap;
    char content_type[128];
    bool bad_type;
    bool too_big;
    bool blocked_connect;
    bool alloc_failed;
    bool saw_type;
} CorsFetchBuf;

typedef struct CorsFetchResult {
    unsigned int http_status;
    unsigned char *body;
    size_t body_len;
    char content_type[128];
    char error[64];
    char message[160];
} CorsFetchResult;

size_t cors_fetch_write(char *ptr, size_t size, size_t nmemb, void *userdata);
size_t cors_fetch_header(char *buffer, size_t size, size_t nitems, void *userdata);
curl_socket_t cors_fetch_open_socket(void *clientp, curlsocktype purpose,
                                    struct curl_sockaddr *address);
bool cors_fetch_url(const char *url, const CorsTarget *target, CorsFetchResult *out);
void cors_fetch_result_clear(CorsFetchResult *result);
bool cors_fetch_header_name_is(const char *line, size_t line_len, const char *name,
                               const char **value, size_t *value_len);
void cors_fetch_release(CURL *curl, struct curl_slist *resolve, struct curl_slist *headers,
                        CorsFetchBuf *buf, bool keep);
bool cors_fetch_build_resolve(const CorsTarget *target, char *dst, size_t dst_len);
void cors_fetch_set_message(CorsFetchResult *out, unsigned int status, const char *error,
                            const char *message);
bool cors_fetch_map_result(CorsFetchBuf *buf, CURLcode rc, long upstream,
                           const CorsTarget *target, CorsFetchResult *out);
void cors_fetch_apply_options(CURL *curl, const char *url, const CorsTarget *target,
                              struct curl_slist *resolve, struct curl_slist *headers,
                              CorsFetchBuf *buf);

#endif /* CORS_FETCH_H */
