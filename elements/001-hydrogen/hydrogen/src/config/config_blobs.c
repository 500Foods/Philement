/*
 * Blobs configuration.
 *
 * Load, default, validate, and dump the Blobs section. This file does not
 * create or stat a store root. A missing section stays disabled.
 * Two stores may use the same root. That is not logged.
 */

#include <src/hydrogen.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "config_blobs.h"
#include "config_utils.h"

#include <src/utils/utils_crypto.h>

typedef struct BlobStoreScratch {
    char *KeyText;
    char *DirModeText;
    char *FileModeText;
} BlobStoreScratch;

void blobs_config_apply_defaults(BlobsConfig *config) {
    size_t i;

    if (!config) {
        return;
    }

    config->Enabled = false;
    config->CellLockLeaseSeconds = BLOB_CONFIG_CELL_LEASE_DEFAULT;
    config->CellLockWaitMs = BLOB_CONFIG_CELL_WAIT_DEFAULT_MS;
    config->CellLockTimingsSet = true;
    config->StoreCount = 0;
    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        BlobStoreConfig *store = &config->Stores[i];

        store->Name = NULL;
        store->Root = NULL;
        explicit_bzero(store->Key, sizeof(store->Key));
        store->KeySet = false;
        store->MaxBytes = BLOBS_DEFAULT_MAX_BYTES;
        store->ProbeMinBytes = BLOBS_DEFAULT_PROBE_MIN;
        store->MinFreeBytes = BLOBS_DEFAULT_MIN_FREE;
        store->MaxConcurrent = BLOBS_DEFAULT_MAX_CONCURRENT;
        store->TempMaxAgeHours = BLOBS_DEFAULT_TEMP_MAX_AGE_HOURS;
        store->DirMode = BLOBS_DEFAULT_DIR_MODE;
        store->FileMode = BLOBS_DEFAULT_FILE_MODE;
        store->WriteRoles = NULL;
        store->AdminRoles = NULL;
        blobs_signed_apply_defaults(store);
        blobs_url_apply_defaults(store);
    }
}

bool blobs_store_name_ok(const char *name) {
    size_t n;
    size_t i;

    if (!name) {
        return false;
    }
    n = strlen(name);
    if (n < 1 || n > BLOBS_NAME_MAX) {
        return false;
    }
    for (i = 0; i < n; i++) {
        char c = name[i];

        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
            continue;
        }
        return false;
    }
    return true;
}

bool blobs_store_root_ok(const char *root) {
    if (!root || root[0] != '/') {
        return false;
    }
    return true;
}

bool blobs_parse_mode(const char *text, mode_t *out) {
    const char *cursor;
    char *end = NULL;
    unsigned long value;

    if (!text || !out || text[0] == '\0') {
        return false;
    }
    for (cursor = text; *cursor != '\0'; cursor++) {
        if (*cursor < '0' || *cursor > '7') {
            return false;
        }
    }
    errno = 0;
    value = strtoul(text, &end, 8);
    if (end == text || *end != '\0' || errno == ERANGE || value > 07777UL) {
        return false;
    }
    *out = (mode_t)value;
    return true;
}

bool blobs_decode_key(const char *text, unsigned char *out, size_t out_len) {
    unsigned char *decoded;
    size_t len = 0;

    if (!text || text[0] == '\0' || !out || out_len != BLOBS_KEY_LEN) {
        return false;
    }
    decoded = utils_base64_decode(text, &len);
    if (!decoded || len != BLOBS_KEY_LEN) {
        if (decoded) {
            explicit_bzero(decoded, len);
            free(decoded);
        }
        return false;
    }
    memcpy(out, decoded, BLOBS_KEY_LEN);
    explicit_bzero(decoded, len);
    free(decoded);
    return true;
}

bool blobs_store_limits_ok(const BlobStoreConfig *store) {
    if (!store) {
        return false;
    }
    if (store->MaxBytes < 1 || store->MaxBytes > BLOBS_MAX_BYTES_CEILING) {
        return false;
    }
    if (store->ProbeMinBytes < 0 || store->ProbeMinBytes > store->MaxBytes) {
        return false;
    }
    if (store->MinFreeBytes < 0) {
        return false;
    }
    if (store->MaxConcurrent < 1 || store->MaxConcurrent > BLOBS_MAX_CONCURRENT) {
        return false;
    }
    if (store->TempMaxAgeHours < 1 || store->TempMaxAgeHours > BLOBS_MAX_TEMP_AGE_HOURS) {
        return false;
    }
    return true;
}

bool blobs_take_mode(const json_t *element, const char *field, const char *text,
                     mode_t *out, const char *store_name) {
    const json_t *value;
    mode_t mode = 0;

    if (!element || !field || !out) {
        return false;
    }
    value = json_object_get(element, field);
    if (!value || json_is_null(value)) {
        return true;
    }
    if (!json_is_string(value) || !text || !blobs_parse_mode(text, &mode)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" %s must be an octal mode",
                 LOG_LEVEL_ERROR, 2, store_name ? store_name : "", field);
        return false;
    }
    *out = mode;
    return true;
}

bool blobs_take_key(const json_t *element, const char *text, BlobStoreConfig *store) {
    const json_t *value;

    if (!element || !store) {
        return false;
    }
    value = json_object_get(element, "Key");
    if (!value || json_is_null(value)) {
        store->KeySet = false;
        return true;
    }
    if (!json_is_string(value) || !text || !store->Name ||
        !blobs_decode_key(text, store->Key, sizeof(store->Key))) {
        log_this(SR_CONFIG, "Blobs store \"%s\" Key must decode to 32 bytes",
                 LOG_LEVEL_ERROR, 1, store->Name ? store->Name : "");
        store->KeySet = false;
        explicit_bzero(store->Key, sizeof(store->Key));
        return false;
    }
    store->KeySet = true;
    return true;
}

void blobs_blank_role(char **role) {
    if (role && *role && (*role)[0] == '\0') {
        free(*role);
        *role = NULL;
    }
}

bool blobs_release_scratch(char **key_text, char **dir_mode_text,
                           char **file_mode_text, bool ok) {
    if (key_text && *key_text) {
        explicit_bzero(*key_text, strlen(*key_text));
        free(*key_text);
        *key_text = NULL;
    }
    if (dir_mode_text && *dir_mode_text) {
        free(*dir_mode_text);
        *dir_mode_text = NULL;
    }
    if (file_mode_text && *file_mode_text) {
        free(*file_mode_text);
        *file_mode_text = NULL;
    }
    return ok;
}

bool blobs_load_one(json_t *element, BlobsConfig *blobs, size_t index) {
    BlobStoreScratch scratch = {0};
    BlobStoreConfig *store;
    bool ok = true;

    if (!blobs || index >= BLOBS_MAX_STORES || !json_is_object(element)) {
        log_this(SR_CONFIG, "Blobs.Stores[%zu] must be an object", LOG_LEVEL_ERROR, 1, index);
        return blobs_release_scratch(&scratch.KeyText, &scratch.DirModeText,
                                     &scratch.FileModeText, false);
    }

    store = &blobs->Stores[index];
    ok = PROCESS_STRING(element, store, Name, "Name", "Blobs");
    ok = ok && PROCESS_STRING(element, store, Root, "Root", "Blobs");
    ok = ok && PROCESS_SENSITIVE(element, &scratch, KeyText, "Key", "Blobs");
    ok = ok && PROCESS_INT(element, store, MaxBytes, "MaxBytes", "Blobs");
    ok = ok && PROCESS_INT(element, store, ProbeMinBytes, "ProbeMinBytes", "Blobs");
    ok = ok && PROCESS_INT(element, store, MinFreeBytes, "MinFreeBytes", "Blobs");
    ok = ok && PROCESS_INT(element, store, MaxConcurrent, "MaxConcurrent", "Blobs");
    ok = ok && PROCESS_INT(element, store, TempMaxAgeHours, "TempMaxAgeHours", "Blobs");
    ok = ok && PROCESS_STRING(element, &scratch, DirModeText, "DirMode", "Blobs");
    ok = ok && PROCESS_STRING(element, &scratch, FileModeText, "FileMode", "Blobs");
    ok = ok && PROCESS_STRING(element, store, WriteRoles, "WriteRoles", "Blobs");
    ok = ok && PROCESS_STRING(element, store, AdminRoles, "AdminRoles", "Blobs");

    if (ok && !blobs_store_name_ok(store->Name)) {
        log_this(SR_CONFIG, "Blobs store %zu name is invalid", LOG_LEVEL_ERROR, 1, index);
        ok = false;
    }
    if (ok) {
        for (size_t prior = 0; prior < index; prior++) {
            if (blobs->Stores[prior].Name && store->Name &&
                strcmp(blobs->Stores[prior].Name, store->Name) == 0) {
                log_this(SR_CONFIG, "Blobs store \"%s\" is listed more than once",
                         LOG_LEVEL_ERROR, 1, store->Name);
                ok = false;
                break;
            }
        }
    }
    if (ok && !blobs_store_root_ok(store->Root)) {
        log_this(SR_CONFIG, "Blobs store \"%s\" root must be an absolute path",
                 LOG_LEVEL_ERROR, 1, store->Name);
        ok = false;
    }
    if (ok && !blobs_store_limits_ok(store)) {
        log_this(SR_CONFIG,
                 "Blobs store \"%s\" limits are outside the allowed range "
                 "(MaxBytes %d, ProbeMinBytes %d, MinFreeBytes %d, "
                 "MaxConcurrent %d, TempMaxAgeHours %d)",
                 LOG_LEVEL_ERROR, 6, store->Name, store->MaxBytes, store->ProbeMinBytes,
                 store->MinFreeBytes, store->MaxConcurrent, store->TempMaxAgeHours);
        ok = false;
    }
    if (ok) {
        ok = blobs_take_mode(element, "DirMode", scratch.DirModeText,
                             &store->DirMode, store->Name);
    }
    if (ok) {
        ok = blobs_take_mode(element, "FileMode", scratch.FileModeText,
                             &store->FileMode, store->Name);
    }
    if (ok) {
        blobs_blank_role(&store->WriteRoles);
        blobs_blank_role(&store->AdminRoles);
        ok = blobs_take_key(element, scratch.KeyText, store);
    }
    if (ok) {
        ok = blobs_load_signed(element, store);
    }
    if (ok) {
        ok = blobs_load_url(element, store);
    }
    return blobs_release_scratch(&scratch.KeyText, &scratch.DirModeText,
                                 &scratch.FileModeText, ok);
}

bool load_blobs_config(json_t *root, AppConfig *config) {
    BlobsConfig *blobs;
    json_t *section = NULL;

    if (!config) {
        return false;
    }

    blobs = &config->blobs;
    cleanup_blobs_config(blobs);
    blobs_config_apply_defaults(blobs);

    if (root) {
        section = json_object_get(root, "Blobs");
        if (section && !json_is_object(section)) {
            log_this(SR_CONFIG, "Blobs section must be an object", LOG_LEVEL_ERROR, 0);
            cleanup_blobs_config(blobs);
            return false;
        }
    }

    if (!PROCESS_SECTION(root, "Blobs")) {
        cleanup_blobs_config(blobs);
        return false;
    }
    if (!PROCESS_BOOL(root, blobs, Enabled, "Blobs.Enabled", "Blobs")) {
        cleanup_blobs_config(blobs);
        return false;
    }
    if (!config_process_bounded_int(root, "Blobs", "CellLockLeaseSeconds",
                                    BLOB_CONFIG_CELL_LEASE_MIN,
                                    BLOB_CONFIG_CELL_LEASE_MAX,
                                    &blobs->CellLockLeaseSeconds) ||
        !config_process_bounded_int(root, "Blobs", "CellLockWaitMs",
                                    0, BLOB_CONFIG_CELL_WAIT_MAX_MS,
                                    &blobs->CellLockWaitMs)) {
        cleanup_blobs_config(blobs);
        return false;
    }

    if (section && json_is_object(section)) {
        json_t *stores = json_object_get(section, "Stores");

        if (stores && !json_is_array(stores)) {
            log_this(SR_CONFIG, "Blobs.Stores must be an array", LOG_LEVEL_ERROR, 0);
            cleanup_blobs_config(blobs);
            return false;
        }
        if (json_is_array(stores)) {
            size_t n = json_array_size(stores);

            if (n > BLOBS_MAX_STORES) {
                log_this(SR_CONFIG, "Blobs has %zu stores; the maximum is %d",
                         LOG_LEVEL_ERROR, 2, n, BLOBS_MAX_STORES);
                cleanup_blobs_config(blobs);
                return false;
            }
            for (size_t i = 0; i < n; i++) {
                if (!blobs_load_one(json_array_get(stores, i), blobs, i)) {
                    cleanup_blobs_config(blobs);
                    return false;
                }
                blobs->StoreCount++;
            }
        }
    }

    log_this(SR_CONFIG, "― Blobs configuration loaded successfully", LOG_LEVEL_DEBUG, 0);
    log_this(SR_BLOB, "Blobs cell lock: lease %d s, wait %d ms", LOG_LEVEL_DEBUG, 2,
             blobs->CellLockLeaseSeconds, blobs->CellLockWaitMs);
    return true;
}

void dump_blobs_config(const BlobsConfig *config) {
    size_t i;

    if (!config) {
        return;
    }

    log_this(SR_CONFIG_CURRENT, "Blobs Configuration:", LOG_LEVEL_DEBUG, 0);
    log_this(SR_CONFIG_CURRENT, "  Enabled: %s", LOG_LEVEL_DEBUG, 1,
             config->Enabled ? "true" : "false");
    log_this(SR_CONFIG_CURRENT, "  StoreCount: %zu", LOG_LEVEL_DEBUG, 1, config->StoreCount);
    log_this(SR_CONFIG_CURRENT, "  CellLockLeaseSeconds: %d", LOG_LEVEL_DEBUG, 1,
             config->CellLockLeaseSeconds);
    log_this(SR_CONFIG_CURRENT, "  CellLockWaitMs: %d", LOG_LEVEL_DEBUG, 1,
             config->CellLockWaitMs);
    for (i = 0; i < config->StoreCount && i < BLOBS_MAX_STORES; i++) {
        const BlobStoreConfig *store = &config->Stores[i];

        log_this(SR_CONFIG_CURRENT, "  Name: %s", LOG_LEVEL_DEBUG, 1,
                 store->Name ? store->Name : "(null)");
        log_this(SR_CONFIG_CURRENT, "  Root: %s", LOG_LEVEL_DEBUG, 1,
                 store->Root ? store->Root : "(null)");
        log_this(SR_CONFIG_CURRENT, "  Key: %s", LOG_LEVEL_DEBUG, 1,
                 store->KeySet ? "*****" : "(not set)");
        log_this(SR_CONFIG_CURRENT, "  MaxBytes: %d", LOG_LEVEL_DEBUG, 1, store->MaxBytes);
        log_this(SR_CONFIG_CURRENT, "  ProbeMinBytes: %d", LOG_LEVEL_DEBUG, 1,
                 store->ProbeMinBytes);
        log_this(SR_CONFIG_CURRENT, "  MinFreeBytes: %d", LOG_LEVEL_DEBUG, 1, store->MinFreeBytes);
        log_this(SR_CONFIG_CURRENT, "  MaxConcurrent: %d", LOG_LEVEL_DEBUG, 1,
                 store->MaxConcurrent);
        log_this(SR_CONFIG_CURRENT, "  TempMaxAgeHours: %d", LOG_LEVEL_DEBUG, 1,
                 store->TempMaxAgeHours);
        log_this(SR_CONFIG_CURRENT, "  DirMode: %o", LOG_LEVEL_DEBUG, 1,
                 (unsigned)store->DirMode);
        log_this(SR_CONFIG_CURRENT, "  FileMode: %o", LOG_LEVEL_DEBUG, 1,
                 (unsigned)store->FileMode);
        log_this(SR_CONFIG_CURRENT, "  WriteRoles: %s", LOG_LEVEL_DEBUG, 1,
                 store->WriteRoles ? store->WriteRoles : "(not set)");
        log_this(SR_CONFIG_CURRENT, "  AdminRoles: %s", LOG_LEVEL_DEBUG, 1,
                 store->AdminRoles ? store->AdminRoles : "(not set)");
        blobs_dump_signed(store);
        blobs_dump_url(store);
    }
}

void cleanup_blobs_config(BlobsConfig *config) {
    size_t i;

    if (!config) {
        return;
    }

    for (i = 0; i < BLOBS_MAX_STORES; i++) {
        BlobStoreConfig *store = &config->Stores[i];

        free(store->Name);
        free(store->Root);
        free(store->WriteRoles);
        free(store->AdminRoles);
        store->Name = NULL;
        store->Root = NULL;
        store->WriteRoles = NULL;
        store->AdminRoles = NULL;
        blobs_signed_cleanup(store);
        blobs_url_cleanup(store);
        explicit_bzero(store->Key, sizeof(store->Key));
        store->KeySet = false;
    }
    memset(config, 0, sizeof(*config));
}
