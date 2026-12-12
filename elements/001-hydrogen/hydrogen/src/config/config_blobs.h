/*
 * Blobs configuration.
 *
 * JSON section "Blobs" (dump label X). Config only: no launch subsystem.
 * Disabled by default. A store key is 32 raw bytes. The dump never prints it.
 */

#ifndef HYDROGEN_CONFIG_BLOBS_H
#define HYDROGEN_CONFIG_BLOBS_H

#include <src/globals.h>

#include <stddef.h>
#include <stdbool.h>
#include <sys/types.h>

#include <jansson.h>

#include "config_forward.h"

#define BLOBS_MAX_STORES 8
#define BLOBS_NAME_MAX 32
#define BLOBS_KEY_LEN 32
#define BLOBS_DEFAULT_MAX_BYTES (25 * 1024 * 1024)
#define BLOBS_MAX_BYTES_CEILING (100 * 1024 * 1024)
#define BLOBS_DEFAULT_PROBE_MIN (1024 * 1024)
#define BLOBS_DEFAULT_MIN_FREE 1073741824
#define BLOBS_DEFAULT_MAX_CONCURRENT 4
#define BLOBS_MAX_CONCURRENT 64
#define BLOBS_DEFAULT_TEMP_MAX_AGE_HOURS 24
#define BLOBS_MAX_TEMP_AGE_HOURS 168
#define BLOBS_DEFAULT_DIR_MODE 02775
#define BLOBS_DEFAULT_FILE_MODE 0440

typedef struct BlobStoreConfig {
    char *Name;
    char *Root;
    unsigned char Key[BLOBS_KEY_LEN];
    bool KeySet;
    int MaxBytes;
    int ProbeMinBytes;
    int MinFreeBytes;
    int MaxConcurrent;
    int TempMaxAgeHours;
    mode_t DirMode;
    mode_t FileMode;
    char *WriteRoles;
    char *AdminRoles;
} BlobStoreConfig;

typedef struct BlobsConfig {
    bool Enabled;
    BlobStoreConfig Stores[BLOBS_MAX_STORES];
    size_t StoreCount;
} BlobsConfig;

bool load_blobs_config(json_t *root, AppConfig *config);
void dump_blobs_config(const BlobsConfig *config);
void cleanup_blobs_config(BlobsConfig *config);
void blobs_config_apply_defaults(BlobsConfig *config);

bool blobs_store_name_ok(const char *name);
bool blobs_store_root_ok(const char *root);
bool blobs_parse_mode(const char *text, mode_t *out);
bool blobs_decode_key(const char *text, unsigned char *out, size_t out_len);
bool blobs_store_limits_ok(const BlobStoreConfig *store);
bool blobs_take_mode(const json_t *element, const char *field, const char *text,
                     mode_t *out, const char *store_name);
bool blobs_take_key(const json_t *element, const char *text, BlobStoreConfig *store);
void blobs_blank_role(char **role);
bool blobs_load_one(json_t *element, BlobsConfig *blobs, size_t index);
bool blobs_release_scratch(char **key_text, char **dir_mode_text,
                           char **file_mode_text, bool ok);

#endif /* HYDROGEN_CONFIG_BLOBS_H */
