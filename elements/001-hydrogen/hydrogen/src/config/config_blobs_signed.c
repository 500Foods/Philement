/*
 * Signed upload settings on one blob store.
 *
 * Every field is optional. The defaults leave the feature off.
 * A bad SigningKey fails the load even when Enabled is false.
 * The dump prints Enabled and masks the key.
 */

#include <src/hydrogen.h>

#include <stdlib.h>
#include <string.h>

#include "config_blobs.h"
#include "config_utils.h"

typedef struct BlobSignedScratch {
    char *SigningKey;
} BlobSignedScratch;

void blobs_signed_apply_defaults(BlobStoreConfig *store) {
    BlobSignedUploadsConfig *su;

    if (!store) {
        return;
    }
    su = &store->SignedUploads;
    su->Enabled = false;
    explicit_bzero(su->SigningKey, sizeof(su->SigningKey));
    su->SigningKeySet = false;
    su->DefaultTTLSeconds = BLOBS_SIGNED_TTL_DEFAULT;
    su->MaxTTLSeconds = BLOBS_SIGNED_MAX_TTL_DEFAULT;
    su->MaxBytes = 0;
    su->SingleUse = true;
    memset(su->AllowedContentTypes, 0, sizeof(su->AllowedContentTypes));
    su->AllowedContentTypeCount = 0;
    su->ReplayStore = strdup("memory");
    su->ReplayQueryRefClaim = 0;
    su->RateLimitPerMinute = BLOBS_SIGNED_RATE_DEFAULT;
}

void blobs_signed_cleanup(BlobStoreConfig *store) {
    BlobSignedUploadsConfig *su;
    size_t i;

    if (!store) {
        return;
    }
    su = &store->SignedUploads;
    free(su->ReplayStore);
    su->ReplayStore = NULL;
    for (i = 0; i < BLOBS_SIGNED_MIME_MAX; i++) {
        free(su->AllowedContentTypes[i]);
        su->AllowedContentTypes[i] = NULL;
    }
    su->AllowedContentTypeCount = 0;
    explicit_bzero(su->SigningKey, sizeof(su->SigningKey));
    su->SigningKeySet = false;
}

bool blobs_signed_mime_ok(const char *text) {
    size_t n;
    size_t i;
    size_t slashes = 0;

    if (!text) {
        return false;
    }
    n = strlen(text);
    if (n < 3 || n >= BLOBS_SIGNED_MIME_LEN) {
        return false;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c == '/') {
            if (i == 0 || i + 1 == n) {
                return false;
            }
            slashes++;
            continue;
        }
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '+' || c == '.' || c == '-') {
            continue;
        }
        return false;
    }
    return slashes == 1;
}

bool blobs_signed_type_allowed(const BlobSignedUploadsConfig *cfg, const char *mime) {
    size_t i;

    if (!cfg || cfg->AllowedContentTypeCount == 0) {
        return true;
    }
    if (!mime || mime[0] == '\0') {
        return false;
    }
    for (i = 0; i < cfg->AllowedContentTypeCount && i < BLOBS_SIGNED_MIME_MAX; i++) {
        if (cfg->AllowedContentTypes[i] &&
            strcmp(cfg->AllowedContentTypes[i], mime) == 0) {
            return true;
        }
    }
    return false;
}

bool blobs_signed_take_types(json_t *section, BlobStoreConfig *store) {
    json_t *list;
    size_t n;
    size_t i;
    BlobSignedUploadsConfig *su;

    if (!section || !store) {
        return false;
    }
    su = &store->SignedUploads;
    list = json_object_get(section, "AllowedContentTypes");
    if (!list || json_is_null(list)) {
        return true;
    }
    if (!json_is_array(list)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" AllowedContentTypes must be an array",
                 LOG_LEVEL_ERROR, 1, store->Name ? store->Name : "");
        return false;
    }
    n = json_array_size(list);
    if (n > BLOBS_SIGNED_MIME_MAX) {
        log_this(SR_CONFIG, "Blobs store \"%s\" allows at most %d content types",
                 LOG_LEVEL_ERROR, 2, store->Name ? store->Name : "", BLOBS_SIGNED_MIME_MAX);
        return false;
    }
    for (i = 0; i < n; i++) {
        const char *text = json_string_value(json_array_get(list, i));
        char *copy;

        if (!blobs_signed_mime_ok(text)) {
            log_this(SR_CONFIG, "Blobs store \"%s\" content type %zu is not a MIME type",
                     LOG_LEVEL_ERROR, 2, store->Name ? store->Name : "", i);
            return false;
        }
        copy = strdup(text);
        if (!copy) {
            return false;
        }
        su->AllowedContentTypes[i] = copy;
    }
    su->AllowedContentTypeCount = n;
    return true;
}

bool blobs_signed_limits_ok(const BlobStoreConfig *store) {
    const BlobSignedUploadsConfig *su;
    const char *name;

    if (!store) {
        return false;
    }
    su = &store->SignedUploads;
    name = store->Name ? store->Name : "";
    if (su->MaxTTLSeconds < BLOBS_SIGNED_TTL_MIN ||
        su->MaxTTLSeconds > BLOBS_SIGNED_TTL_MAX) {
        log_this(SR_CONFIG, "Blobs store \"%s\" MaxTTLSeconds must be %d..%d",
                 LOG_LEVEL_ERROR, 3, name, BLOBS_SIGNED_TTL_MIN, BLOBS_SIGNED_TTL_MAX);
        return false;
    }
    if (su->DefaultTTLSeconds < BLOBS_SIGNED_TTL_MIN ||
        su->DefaultTTLSeconds > su->MaxTTLSeconds) {
        log_this(SR_CONFIG, "Blobs store \"%s\" DefaultTTLSeconds must be %d..MaxTTLSeconds",
                 LOG_LEVEL_ERROR, 2, name, BLOBS_SIGNED_TTL_MIN);
        return false;
    }
    if (su->MaxBytes < 0 || su->MaxBytes > store->MaxBytes ||
        su->MaxBytes > BLOBS_MAX_BYTES_CEILING) {
        log_this(SR_CONFIG, "Blobs store \"%s\" SignedUploads.MaxBytes cannot exceed the store",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    if (su->RateLimitPerMinute < 0) {
        log_this(SR_CONFIG, "Blobs store \"%s\" RateLimitPerMinute cannot be negative",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    if (su->ReplayQueryRefClaim < 0) {
        log_this(SR_CONFIG, "Blobs store \"%s\" ReplayQueryRefClaim cannot be negative",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    if (!su->ReplayStore ||
        (strcmp(su->ReplayStore, "memory") != 0 &&
         strcmp(su->ReplayStore, "database") != 0)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" ReplayStore must be memory or database",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    if (strcmp(su->ReplayStore, "database") == 0 && su->ReplayQueryRefClaim <= 0) {
        log_this(SR_CONFIG, "Blobs store \"%s\" database replay needs ReplayQueryRefClaim",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    if (su->Enabled && !su->SigningKeySet && !store->KeySet) {
        log_this(SR_CONFIG, "Blobs store \"%s\" signed uploads need a key",
                 LOG_LEVEL_ERROR, 1, name);
        return false;
    }
    return true;
}

bool blobs_signed_take_key(const char *text, BlobStoreConfig *store) {
    if (!store) {
        return false;
    }
    if (!text || text[0] == '\0') {
        store->SignedUploads.SigningKeySet = false;
        return true;
    }
    if (!blobs_decode_key(text, store->SignedUploads.SigningKey,
                          sizeof(store->SignedUploads.SigningKey))) {
        log_this(SR_CONFIG, "Blobs store \"%s\" SigningKey must be 32 bytes of base64",
                 LOG_LEVEL_ERROR, 1, store->Name ? store->Name : "");
        explicit_bzero(store->SignedUploads.SigningKey, sizeof(store->SignedUploads.SigningKey));
        store->SignedUploads.SigningKeySet = false;
        return false;
    }
    store->SignedUploads.SigningKeySet = true;
    return true;
}

bool blobs_load_signed(json_t *element, BlobStoreConfig *store) {
    BlobSignedScratch scratch = {0};
    json_t *section;
    bool ok = true;

    if (!json_is_object(element) || !store) {
        return false;
    }
    section = json_object_get(element, "SignedUploads");
    if (section && !json_is_object(section)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" SignedUploads must be an object",
                 LOG_LEVEL_ERROR, 1, store->Name ? store->Name : "");
        return false;
    }
    if (!store->SignedUploads.ReplayStore) {
        store->SignedUploads.ReplayStore = strdup("memory");
        if (!store->SignedUploads.ReplayStore) {
            return false;
        }
    }
    ok = PROCESS_BOOL(element, &store->SignedUploads, Enabled, "SignedUploads.Enabled", "Blobs");
    ok = ok && PROCESS_SENSITIVE(element, &scratch, SigningKey, "SignedUploads.SigningKey", "Blobs");
    ok = ok && PROCESS_INT(element, &store->SignedUploads, DefaultTTLSeconds,
                           "SignedUploads.DefaultTTLSeconds", "Blobs");
    ok = ok && PROCESS_INT(element, &store->SignedUploads, MaxTTLSeconds,
                           "SignedUploads.MaxTTLSeconds", "Blobs");
    ok = ok && PROCESS_INT(element, &store->SignedUploads, MaxBytes,
                           "SignedUploads.MaxBytes", "Blobs");
    ok = ok && PROCESS_BOOL(element, &store->SignedUploads, SingleUse,
                            "SignedUploads.SingleUse", "Blobs");
    ok = ok && PROCESS_STRING(element, &store->SignedUploads, ReplayStore,
                              "SignedUploads.ReplayStore", "Blobs");
    ok = ok && PROCESS_INT(element, &store->SignedUploads, ReplayQueryRefClaim,
                           "SignedUploads.ReplayQueryRefClaim", "Blobs");
    ok = ok && PROCESS_INT(element, &store->SignedUploads, RateLimitPerMinute,
                           "SignedUploads.RateLimitPerMinute", "Blobs");
    if (ok) {
        ok = blobs_signed_take_key(scratch.SigningKey, store);
    }
    if (ok && section) {
        ok = blobs_signed_take_types(section, store);
    }
    if (ok) {
        ok = blobs_signed_limits_ok(store);
    }
    if (scratch.SigningKey) {
        explicit_bzero(scratch.SigningKey, strlen(scratch.SigningKey));
        free(scratch.SigningKey);
    }
    return ok;
}

void blobs_dump_signed(const BlobStoreConfig *store) {
    const BlobSignedUploadsConfig *su;
    size_t i;

    if (!store) {
        return;
    }
    su = &store->SignedUploads;
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.Enabled: %s", LOG_LEVEL_DEBUG, 1,
             su->Enabled ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.SigningKey: %s", LOG_LEVEL_DEBUG, 1,
             su->SigningKeySet ? "*****" : "(not set)");
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.DefaultTTLSeconds: %d", LOG_LEVEL_DEBUG, 1,
             su->DefaultTTLSeconds);
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.MaxTTLSeconds: %d", LOG_LEVEL_DEBUG, 1,
             su->MaxTTLSeconds);
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.MaxBytes: %d", LOG_LEVEL_DEBUG, 1, su->MaxBytes);
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.SingleUse: %s", LOG_LEVEL_DEBUG, 1,
             su->SingleUse ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.ReplayStore: %s", LOG_LEVEL_DEBUG, 1,
             su->ReplayStore ? su->ReplayStore : "(not set)");
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.ReplayQueryRefClaim: %d", LOG_LEVEL_DEBUG, 1,
             su->ReplayQueryRefClaim);
    log_this(SR_CONFIG_CURRENT, "  SignedUploads.RateLimitPerMinute: %d", LOG_LEVEL_DEBUG, 1,
             su->RateLimitPerMinute);
    for (i = 0; i < su->AllowedContentTypeCount && i < BLOBS_SIGNED_MIME_MAX; i++) {
        log_this(SR_CONFIG_CURRENT, "  SignedUploads.AllowedContentTypes: %s",
                 LOG_LEVEL_DEBUG, 1,
                 su->AllowedContentTypes[i] ? su->AllowedContentTypes[i] : "(null)");
    }
}
