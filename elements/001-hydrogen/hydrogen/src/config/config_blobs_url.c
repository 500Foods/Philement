/*
 * URL import settings on one blob store.
 *
 * Every field is optional. The defaults leave the feature off.
 * file, gopher, ftp, dict, and data are rejected even when listed.
 * An absent AllowedSchemes key keeps https. An empty list stays empty.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>

#include "config_blobs.h"
#include "config_utils.h"

void blobs_url_clear_list(char **list, size_t cap, size_t *count) {
    size_t i;

    if (!list) {
        return;
    }
    for (i = 0; i < cap; i++) {
        free(list[i]);
        list[i] = NULL;
    }
    if (count) {
        *count = 0;
    }
}

void blobs_url_cleanup(BlobStoreConfig *store) {
    BlobUrlImportConfig *url;

    if (!store) {
        return;
    }
    url = &store->UrlImport;
    free(url->UserAgent);
    url->UserAgent = NULL;
    blobs_url_clear_list(url->AllowedSchemes, BLOBS_URL_SCHEME_MAX, &url->AllowedSchemeCount);
    blobs_url_clear_list(url->AllowedContentTypes, BLOBS_SIGNED_MIME_MAX,
                         &url->AllowedContentTypeCount);
    blobs_url_clear_list(url->HostAllowlist, BLOBS_URL_HOST_MAX, &url->HostAllowCount);
    blobs_url_clear_list(url->HostDenylist, BLOBS_URL_HOST_MAX, &url->HostDenyCount);
}

void blobs_url_apply_defaults(BlobStoreConfig *store) {
    BlobUrlImportConfig *url;

    if (!store) {
        return;
    }
    /* Callers zero the store, or this is a second apply of the same store. */
    blobs_url_cleanup(store);
    url = &store->UrlImport;
    url->Enabled = false;
    url->MaxBytes = 0;
    url->TimeoutSeconds = BLOBS_URL_TIMEOUT_DEFAULT;
    url->ConnectTimeoutSeconds = BLOBS_URL_CONNECT_DEFAULT;
    url->MaxRedirects = BLOBS_URL_REDIRECT_DEFAULT;
    url->AllowedSchemes[0] = strdup("https");
    url->AllowedSchemeCount = url->AllowedSchemes[0] ? 1 : 0;
    url->UserAgent = strdup(BLOBS_URL_UA_DEFAULT);
}

bool blobs_url_scheme_text_ok(const char *text) {
    if (!text) {
        return false;
    }
    return strcmp(text, "http") == 0 || strcmp(text, "https") == 0;
}

bool blobs_url_host_text_ok(const char *text) {
    size_t n;
    size_t i;
    size_t start = 0;

    if (!text) {
        return false;
    }
    n = strlen(text);
    if (n < 1 || n > 253) {
        return false;
    }
    if (strstr(text, "..") != NULL) {
        return false;
    }
    if (text[0] == '*') {
        if (n < 3 || text[1] != '.') {
            return false;
        }
        start = 2;
    }
    if (text[n - 1] == '.' || text[n - 1] == '-') {
        return false;
    }
    for (i = start; i < n; i++) {
        unsigned char c = (unsigned char)text[i];

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '-') {
            continue;
        }
        return false;
    }
    return true;
}

bool blobs_url_take_schemes(json_t *section, BlobStoreConfig *store) {
    json_t *list;
    size_t n;
    size_t i;
    BlobUrlImportConfig *url;
    const char *name;

    if (!section || !store) {
        return false;
    }
    url = &store->UrlImport;
    name = store->Name ? store->Name : "";
    list = json_object_get(section, "AllowedSchemes");
    if (!list || json_is_null(list)) {
        return true;
    }
    if (!json_is_array(list)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" AllowedSchemes must be an array",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    n = json_array_size(list);
    if (n > 2) {
        log_this(SR_CONFIG, "Blobs store \"%s\" allows at most 2 URL schemes",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    blobs_url_clear_list(url->AllowedSchemes, BLOBS_URL_SCHEME_MAX, &url->AllowedSchemeCount);
    for (i = 0; i < n; i++) {
        const char *text = json_string_value(json_array_get(list, i));
        char *copy;

        if (!blobs_url_scheme_text_ok(text)) {
            log_this(SR_CONFIG, "Blobs store \"%s\" scheme is not permitted",
                     LOG_LEVEL_ERROR, 1, name);
            return false;
        }
        copy = strdup(text);
        if (!copy) {
            return false;
        }
        url->AllowedSchemes[i] = copy;
    }
    url->AllowedSchemeCount = n;
    return true;
}

bool blobs_url_take_types(json_t *section, BlobStoreConfig *store) {
    json_t *list;
    size_t n;
    size_t i;
    BlobUrlImportConfig *url;
    const char *name;

    if (!section || !store) {
        return false;
    }
    url = &store->UrlImport;
    name = store->Name ? store->Name : "";
    list = json_object_get(section, "AllowedContentTypes");
    if (!list || json_is_null(list)) {
        return true;
    }
    if (!json_is_array(list)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" UrlImport content types must be an array",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    n = json_array_size(list);
    if (n > BLOBS_SIGNED_MIME_MAX) {
        log_this(SR_CONFIG, "Blobs store \"%s\" allows at most %d import content types",
                 LOG_LEVEL_ERROR, 2, name, BLOBS_SIGNED_MIME_MAX);
        return false;
    }
    blobs_url_clear_list(url->AllowedContentTypes, BLOBS_SIGNED_MIME_MAX,
                         &url->AllowedContentTypeCount);
    for (i = 0; i < n; i++) {
        const char *text = json_string_value(json_array_get(list, i));
        char *copy;

        if (!blobs_signed_mime_ok(text)) {
            log_this(SR_CONFIG, "Blobs store \"%s\" import content type %zu is not a MIME type",
                     LOG_LEVEL_ERROR, 2, name, i);
            return false;
        }
        copy = strdup(text);
        if (!copy) {
            return false;
        }
        url->AllowedContentTypes[i] = copy;
    }
    url->AllowedContentTypeCount = n;
    return true;
}

bool blobs_url_take_hosts(json_t *section, BlobStoreConfig *store, const char *field,
                          char **list, size_t *count) {
    json_t *items;
    size_t n;
    size_t i;
    const char *name;

    if (!section || !store || !field || !list || !count) {
        return false;
    }
    name = store->Name ? store->Name : "";
    items = json_object_get(section, field);
    if (!items || json_is_null(items)) {
        return true;
    }
    if (!json_is_array(items)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" %s must be an array",
                 LOG_LEVEL_ERROR, 2, name, field);
        return false;
    }
    n = json_array_size(items);
    if (n > BLOBS_URL_HOST_MAX) {
        log_this(SR_CONFIG, "Blobs store \"%s\" %s allows at most %d hosts",
                 LOG_LEVEL_ERROR, 3, name, field, BLOBS_URL_HOST_MAX);
        return false;
    }
    blobs_url_clear_list(list, BLOBS_URL_HOST_MAX, count);
    for (i = 0; i < n; i++) {
        const char *text = json_string_value(json_array_get(items, i));
        char *copy;
        size_t k;

        if (!blobs_url_host_text_ok(text)) {
            log_this(SR_CONFIG, "Blobs store \"%s\" %s entry %zu is not a host",
                     LOG_LEVEL_ERROR, 3, name, field, i);
            return false;
        }
        copy = strdup(text);
        if (!copy) {
            return false;
        }
        for (k = 0; copy[k] != '\0'; k++) {
            unsigned char c = (unsigned char)copy[k];

            if (c >= 'A' && c <= 'Z') {
                copy[k] = (char)(c - (unsigned char)('A' - 'a'));
            }
        }
        list[i] = copy;
    }
    *count = n;
    return true;
}

bool blobs_url_limits_ok(const BlobStoreConfig *store) {
    const BlobUrlImportConfig *url;
    const char *name;
    const char *ua;
    size_t i;

    if (!store) {
        return false;
    }
    url = &store->UrlImport;
    name = store->Name ? store->Name : "";
    if (url->TimeoutSeconds < 1 || url->TimeoutSeconds > BLOBS_URL_TIMEOUT_MAX) {
        log_this(SR_CONFIG, "Blobs store \"%s\" TimeoutSeconds must be 1..%d",
                 LOG_LEVEL_ERROR, 2, name, BLOBS_URL_TIMEOUT_MAX);
        return false;
    }
    if (url->ConnectTimeoutSeconds < 1 ||
        url->ConnectTimeoutSeconds > url->TimeoutSeconds) {
        log_this(SR_CONFIG, "Blobs store \"%s\" ConnectTimeoutSeconds must be 1..TimeoutSeconds",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    if (url->MaxRedirects < 0 || url->MaxRedirects > BLOBS_URL_REDIRECT_MAX) {
        log_this(SR_CONFIG, "Blobs store \"%s\" MaxRedirects must be 0..%d",
                 LOG_LEVEL_ERROR, 2, name, BLOBS_URL_REDIRECT_MAX);
        return false;
    }
    if (url->MaxBytes < 0 || url->MaxBytes > store->MaxBytes ||
        url->MaxBytes > BLOBS_MAX_BYTES_CEILING) {
        log_this(SR_CONFIG, "Blobs store \"%s\" UrlImport.MaxBytes cannot exceed the store",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    ua = url->UserAgent;
    if (!ua || ua[0] == '\0' || strlen(ua) > BLOBS_URL_UA_LEN) {
        log_this(SR_CONFIG, "Blobs store \"%s\" UserAgent must be 1..%d characters",
                 LOG_LEVEL_ERROR, 2, name, BLOBS_URL_UA_LEN);
        return false;
    }
    for (i = 0; ua[i] != '\0'; i++) {
        if (ua[i] == '\r' || ua[i] == '\n') {
            log_this(SR_CONFIG, "Blobs store \"%s\" UserAgent cannot contain a line break",
                     LOG_LEVEL_ERROR, 1, name);
            return false;
        }
    }
    if (url->AllowedSchemeCount > 2) {
        log_this(SR_CONFIG, "Blobs store \"%s\" allows at most 2 URL schemes",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    for (i = 0; i < url->AllowedSchemeCount && i < BLOBS_URL_SCHEME_MAX; i++) {
        if (!blobs_url_scheme_text_ok(url->AllowedSchemes[i])) {
            log_this(SR_CONFIG, "Blobs store \"%s\" scheme is not permitted",
                     LOG_LEVEL_ERROR, 1, name);
            return false;
        }
    }
    return true;
}

bool blobs_load_url(json_t *element, BlobStoreConfig *store) {
    json_t *section;
    bool ok = true;

    if (!json_is_object(element) || !store) {
        return false;
    }
    section = json_object_get(element, "UrlImport");
    if (section && !json_is_object(section)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" UrlImport must be an object",
                 LOG_LEVEL_ERROR, 1, store->Name ? store->Name : "");
        return false;
    }
    if (!store->UrlImport.UserAgent) {
        store->UrlImport.UserAgent = strdup(BLOBS_URL_UA_DEFAULT);
        if (!store->UrlImport.UserAgent) {
            return false;
        }
    }
    ok = PROCESS_BOOL(element, &store->UrlImport, Enabled, "UrlImport.Enabled", "Blobs");
    ok = ok && PROCESS_INT(element, &store->UrlImport, MaxBytes, "UrlImport.MaxBytes", "Blobs");
    ok = ok && PROCESS_INT(element, &store->UrlImport, TimeoutSeconds,
                           "UrlImport.TimeoutSeconds", "Blobs");
    ok = ok && PROCESS_INT(element, &store->UrlImport, ConnectTimeoutSeconds,
                           "UrlImport.ConnectTimeoutSeconds", "Blobs");
    ok = ok && PROCESS_INT(element, &store->UrlImport, MaxRedirects,
                           "UrlImport.MaxRedirects", "Blobs");
    ok = ok && PROCESS_STRING(element, &store->UrlImport, UserAgent,
                              "UrlImport.UserAgent", "Blobs");
    if (ok && section) {
        ok = blobs_url_take_schemes(section, store);
    }
    if (ok && section) {
        ok = blobs_url_take_types(section, store);
    }
    if (ok && section) {
        ok = blobs_url_take_hosts(section, store, "HostAllowlist",
                                  store->UrlImport.HostAllowlist,
                                  &store->UrlImport.HostAllowCount);
    }
    if (ok && section) {
        ok = blobs_url_take_hosts(section, store, "HostDenylist",
                                  store->UrlImport.HostDenylist,
                                  &store->UrlImport.HostDenyCount);
    }
    if (ok) {
        ok = blobs_url_limits_ok(store);
    }
    return ok;
}

void blobs_dump_url(const BlobStoreConfig *store) {
    const BlobUrlImportConfig *url;
    size_t i;

    if (!store) {
        return;
    }
    url = &store->UrlImport;
    log_this(SR_CONFIG_CURRENT, "  UrlImport.Enabled: %s", LOG_LEVEL_DEBUG, 1,
             url->Enabled ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  UrlImport.MaxBytes: %d", LOG_LEVEL_DEBUG, 1, url->MaxBytes);
    log_this(SR_CONFIG_CURRENT, "  UrlImport.TimeoutSeconds: %d", LOG_LEVEL_DEBUG, 1,
             url->TimeoutSeconds);
    log_this(SR_CONFIG_CURRENT, "  UrlImport.ConnectTimeoutSeconds: %d", LOG_LEVEL_DEBUG, 1,
             url->ConnectTimeoutSeconds);
    log_this(SR_CONFIG_CURRENT, "  UrlImport.MaxRedirects: %d", LOG_LEVEL_DEBUG, 1,
             url->MaxRedirects);
    log_this(SR_CONFIG_CURRENT, "  UrlImport.UserAgent: %s", LOG_LEVEL_DEBUG, 1,
             url->UserAgent ? url->UserAgent : "(not set)");
    if (url->AllowedSchemeCount == 0) {
        log_this(SR_CONFIG_CURRENT, "  UrlImport.AllowedSchemes: (none)", LOG_LEVEL_DEBUG, 0);
    }
    for (i = 0; i < url->AllowedSchemeCount && i < BLOBS_URL_SCHEME_MAX; i++) {
        log_this(SR_CONFIG_CURRENT, "  UrlImport.AllowedSchemes: %s", LOG_LEVEL_DEBUG, 1,
                 url->AllowedSchemes[i] ? url->AllowedSchemes[i] : "(null)");
    }
    for (i = 0; i < url->AllowedContentTypeCount && i < BLOBS_SIGNED_MIME_MAX; i++) {
        log_this(SR_CONFIG_CURRENT, "  UrlImport.AllowedContentTypes: %s", LOG_LEVEL_DEBUG, 1,
                 url->AllowedContentTypes[i] ? url->AllowedContentTypes[i] : "(null)");
    }
    for (i = 0; i < url->HostAllowCount && i < BLOBS_URL_HOST_MAX; i++) {
        log_this(SR_CONFIG_CURRENT, "  UrlImport.HostAllowlist: %s", LOG_LEVEL_DEBUG, 1,
                 url->HostAllowlist[i] ? url->HostAllowlist[i] : "(null)");
    }
    for (i = 0; i < url->HostDenyCount && i < BLOBS_URL_HOST_MAX; i++) {
        log_this(SR_CONFIG_CURRENT, "  UrlImport.HostDenylist: %s", LOG_LEVEL_DEBUG, 1,
                 url->HostDenylist[i] ? url->HostDenylist[i] : "(null)");
    }
}
