/*
 * Blob routes inside the API service.
 *
 * A signed upload carries its credential in the path. The session JWT
 * is not required, and the token must not be written to the log.
 */

#include <src/hydrogen.h>

#include <string.h>

#include <src/api/api_service.h>

bool api_service_blob_requires_jwt(const char *path) {
    if (!path || strncmp(path, "blob/", 5) != 0) {
        return false;
    }
    /* Compare the prefix only. Counting the terminating NUL makes
     * "blob/upload/v1.abc" look like a different route. */
    if (strncmp(path, "blob/upload/v1.", sizeof("blob/upload/v1.") - 1) == 0) {
        return false;
    }
    return true;
}

const char *api_service_public_text(const char *text) {
    if (!text) {
        return "";
    }
    if (strstr(text, "blob/upload/v1.") != NULL) {
        return "[redacted]";
    }
    return text;
}

void api_service_log_request(const char *url, const char *method) {
    log_this(SR_API, "handle_api_request: url=%s, method=%s", LOG_LEVEL_DEBUG, 2,
             api_service_public_text(url), method ? method : "");
}

void api_service_log_auth_failure(const char *path) {
    log_this(SR_AUTH, "Early JWT authentication failed for %s - returning 401",
             LOG_LEVEL_ALERT, 1, api_service_public_text(path));
}
