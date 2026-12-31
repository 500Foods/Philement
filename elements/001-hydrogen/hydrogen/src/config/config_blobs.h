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

#define BLOBS_SIGNED_DOMAIN "hydrogen-signed-upload-v1"
#define BLOBS_SIGNED_TTL_MIN 30
#define BLOBS_SIGNED_TTL_MAX 3600
#define BLOBS_SIGNED_TTL_DEFAULT 300
#define BLOBS_SIGNED_MAX_TTL_DEFAULT 900
#define BLOBS_SIGNED_REPLAY_CAP 16384
#define BLOBS_SIGNED_TOKEN_MAX 512
#define BLOBS_SIGNED_MIME_MAX 16
#define BLOBS_SIGNED_MIME_LEN 128
#define BLOBS_SIGNED_RATE_DEFAULT 60
#define BLOBS_SIGNED_CELL_MAX 2000000000
#define BLOBS_SIGNED_DATABASE_MAX 256

#define BLOBS_URL_TIMEOUT_DEFAULT 30
#define BLOBS_URL_CONNECT_DEFAULT 10
#define BLOBS_URL_REDIRECT_DEFAULT 5
#define BLOBS_URL_TIMEOUT_MAX 300
#define BLOBS_URL_REDIRECT_MAX 20
#define BLOBS_URL_SCHEME_MAX 4
#define BLOBS_URL_HOST_MAX 32
#define BLOBS_URL_HOST_LEN 254
#define BLOBS_URL_UA_LEN 128
#define BLOBS_URL_UA_DEFAULT "Hydrogen-BlobImport/1.0"

#define BLOB_CONFIG_CELL_LEASE_DEFAULT 30
#define BLOB_CONFIG_CELL_LEASE_MIN 5
#define BLOB_CONFIG_CELL_LEASE_MAX 3600
#define BLOB_CONFIG_CELL_WAIT_DEFAULT_MS 2000
#define BLOB_CONFIG_CELL_WAIT_MAX_MS 60000

typedef struct BlobSignedUploadsConfig {
    bool Enabled;
    unsigned char SigningKey[BLOBS_KEY_LEN];
    bool SigningKeySet;
    int DefaultTTLSeconds;
    int MaxTTLSeconds;
    int MaxBytes;
    bool SingleUse;
    char *AllowedContentTypes[BLOBS_SIGNED_MIME_MAX];
    size_t AllowedContentTypeCount;
    char *ReplayStore;
    int ReplayQueryRefClaim;
    int RateLimitPerMinute;
} BlobSignedUploadsConfig;

typedef struct BlobUrlImportConfig {
    bool Enabled;
    int MaxBytes;
    int TimeoutSeconds;
    int ConnectTimeoutSeconds;
    int MaxRedirects;
    char *AllowedSchemes[BLOBS_URL_SCHEME_MAX];
    size_t AllowedSchemeCount;
    char *AllowedContentTypes[BLOBS_SIGNED_MIME_MAX];
    size_t AllowedContentTypeCount;
    char *HostAllowlist[BLOBS_URL_HOST_MAX];
    size_t HostAllowCount;
    char *HostDenylist[BLOBS_URL_HOST_MAX];
    size_t HostDenyCount;
    char *UserAgent;
} BlobUrlImportConfig;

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
    BlobSignedUploadsConfig SignedUploads;
    BlobUrlImportConfig UrlImport;
} BlobStoreConfig;

typedef struct BlobsConfig {
    bool Enabled;
    int CellLockLeaseSeconds;
    int CellLockWaitMs;
    bool CellLockTimingsSet;   /* internal; false only for a zero-initialized test config */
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
void blobs_signed_apply_defaults(BlobStoreConfig *store);
void blobs_signed_cleanup(BlobStoreConfig *store);
bool blobs_signed_mime_ok(const char *text);
bool blobs_signed_type_allowed(const BlobSignedUploadsConfig *cfg, const char *mime);
bool blobs_signed_take_types(json_t *section, BlobStoreConfig *store);
bool blobs_signed_limits_ok(const BlobStoreConfig *store);
bool blobs_signed_take_key(const char *text, BlobStoreConfig *store);
bool blobs_load_signed(json_t *element, BlobStoreConfig *store);
void blobs_dump_signed(const BlobStoreConfig *store);
void blobs_url_apply_defaults(BlobStoreConfig *store);
void blobs_url_cleanup(BlobStoreConfig *store);
bool blobs_url_scheme_text_ok(const char *text);
bool blobs_url_host_text_ok(const char *text);
void blobs_url_clear_list(char **list, size_t cap, size_t *count);
bool blobs_url_take_schemes(json_t *section, BlobStoreConfig *store);
bool blobs_url_take_types(json_t *section, BlobStoreConfig *store);
bool blobs_url_take_hosts(json_t *section, BlobStoreConfig *store, const char *field,
                          char **list, size_t *count);
bool blobs_url_limits_ok(const BlobStoreConfig *store);
bool blobs_load_url(json_t *element, BlobStoreConfig *store);
void blobs_dump_url(const BlobStoreConfig *store);

#endif /* HYDROGEN_CONFIG_BLOBS_H */
