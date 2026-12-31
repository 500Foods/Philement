/*
 * Capability tokens for PUT /api/blob/upload/{token}.
 *
 * HMAC covers the ASCII "v1." prefix plus the payload segment.
 * The signing key is the store key, or HMAC(store key, the domain).
 * Replay is memory unless the store selects the database QueryRef.
 */

#include <src/hydrogen.h>

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/crypto.h>
#include <openssl/rand.h>

#include <jansson.h>

#include <src/api/blob/blob_signed.h>
#include <src/utils/utils_crypto.h>

#define BLOB_SIGNED_RATE_SLOTS 256
#define BLOB_SIGNED_IP_MAX 63
#define BLOB_SIGNED_EXP_MAX 20000000000LL

typedef struct BlobSignedReplaySlot {
    char jti[33];
    char store[BLOBS_NAME_MAX + 1];
    time_t exp;
    bool live;
} BlobSignedReplaySlot;

typedef struct BlobSignedRateSlot {
    char ip[BLOB_SIGNED_IP_MAX + 1];
    time_t window_start;
    int count;
    bool live;
} BlobSignedRateSlot;

typedef struct BlobSignedClaimCapture {
    bool called;
    BlobRepoStatus status;
    int affected_rows;
} BlobSignedClaimCapture;

static BlobSignedReplaySlot g_blob_signed_replay[BLOBS_SIGNED_REPLAY_CAP];
static pthread_mutex_t g_blob_signed_replay_mu = PTHREAD_MUTEX_INITIALIZER;
static BlobSignedRateSlot g_blob_signed_rate[BLOB_SIGNED_RATE_SLOTS];
static pthread_mutex_t g_blob_signed_rate_mu = PTHREAD_MUTEX_INITIALIZER;

bool blob_signed_hex_ok(const char *text, size_t expect) {
    size_t i;

    if (!text || strlen(text) != expect) {
        return false;
    }
    for (i = 0; i < expect; i++) {
        char c = text[i];

        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) {
            continue;
        }
        return false;
    }
    return true;
}

void blob_signed_hex_encode(const unsigned char *in, size_t n, char *out) {
    static const char hexd[] = "0123456789abcdef";
    size_t i;

    if (!out) {
        return;
    }
    if (!in) {
        out[0] = '\0';
        return;
    }
    for (i = 0; i < n; i++) {
        out[(i * 2)] = hexd[in[i] >> 4];
        out[(i * 2) + 1] = hexd[in[i] & 0x0f];
    }
    out[n * 2] = '\0';
}

bool blob_signed_database_ok(const char *database) {
    size_t n;
    size_t i;

    if (!database) {
        return false;
    }
    n = strlen(database);
    if (n == 0 || n >= BLOBS_SIGNED_DATABASE_MAX) {
        return false;
    }
    for (i = 0; i < n; i++) {
        if ((unsigned char)database[i] < 0x20) {
            return false;
        }
    }
    return true;
}

bool blob_signed_cell_ok(int32_t cell) {
    return cell >= 0 && cell <= BLOBS_SIGNED_CELL_MAX;
}

bool blob_signed_normalize_type(const char *in, char *out, size_t out_len) {
    size_t n = 0;

    if (!out || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    if (!in) {
        return false;
    }
    while (in[n] != '\0' && in[n] != ';') {
        unsigned char c = (unsigned char)in[n];

        if (n + 1 >= out_len) {
            out[0] = '\0';
            return false;
        }
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        out[n] = (char)c;
        n++;
    }
    out[n] = '\0';
    return blobs_signed_mime_ok(out);
}

int blob_signed_effective_max(const BlobStoreConfig *store) {
    int cap;

    if (!store) {
        return 0;
    }
    cap = store->SignedUploads.MaxBytes > 0 ? store->SignedUploads.MaxBytes : store->MaxBytes;
    if (cap < 1 || cap > store->MaxBytes || cap > BLOBS_MAX_BYTES_CEILING) {
        return 0;
    }
    return cap;
}

bool blob_signed_derive_key(const BlobStoreConfig *store, unsigned char out[BLOBS_KEY_LEN]) {
    unsigned char *mac = NULL;
    unsigned int len = 0;

    if (!store || !out) {
        return false;
    }
    explicit_bzero(out, BLOBS_KEY_LEN);
    if (store->SignedUploads.SigningKeySet) {
        memcpy(out, store->SignedUploads.SigningKey, BLOBS_KEY_LEN);
        return true;
    }
    if (!store->KeySet) {
        return false;
    }
    mac = utils_hmac_sha256((const unsigned char *)BLOBS_SIGNED_DOMAIN,
                            strlen(BLOBS_SIGNED_DOMAIN),
                            (const char *)store->Key, BLOBS_KEY_LEN, &len);
    if (!mac || len != BLOBS_KEY_LEN) {
        free(mac);
        return false;
    }
    memcpy(out, mac, BLOBS_KEY_LEN);
    explicit_bzero(mac, len);
    free(mac);
    return true;
}

bool blob_signed_is_upload_path(const char *path) {
    const char *token;

    if (!path || strncmp(path, "blob/upload/", 12) != 0) {
        return false;
    }
    token = path + 12;
    if (strchr(token, '/') != NULL) {
        return false;
    }
    return blob_signed_split(token, NULL, NULL, NULL, NULL) ||
           (strncmp(token, "v1.", 3) == 0 && strlen(token) <= BLOBS_SIGNED_TOKEN_MAX);
}

const char *blob_signed_token_from_path(const char *path) {
    if (!blob_signed_is_upload_path(path)) {
        return NULL;
    }
    return path + 12;
}

bool blob_signed_segment_ok(const char *text, size_t n) {
    size_t i;

    if (!text || n == 0) {
        return false;
    }
    for (i = 0; i < n; i++) {
        char c = text[i];

        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_') {
            continue;
        }
        return false;
    }
    return true;
}

bool blob_signed_split(const char *token, const char **payload, size_t *payload_len,
                       const char **mac, size_t *mac_len) {
    const char *dot2;
    const char *body;
    size_t body_n;
    size_t mac_n;
    size_t n;

    if (!token) {
        return false;
    }
    n = strlen(token);
    if (n < 8 || n > BLOBS_SIGNED_TOKEN_MAX || strncmp(token, "v1.", 3) != 0) {
        return false;
    }
    if (strchr(token, '/') != NULL) {
        return false;
    }
    dot2 = strchr(token + 3, '.');
    if (!dot2 || strchr(dot2 + 1, '.') != NULL) {
        return false;
    }
    body = token + 3;
    body_n = (size_t)(dot2 - body);
    mac_n = strlen(dot2 + 1);
    if (!blob_signed_segment_ok(body, body_n) || !blob_signed_segment_ok(dot2 + 1, mac_n)) {
        return false;
    }
    if (payload) {
        *payload = body;
    }
    if (payload_len) {
        *payload_len = body_n;
    }
    if (mac) {
        *mac = dot2 + 1;
    }
    if (mac_len) {
        *mac_len = mac_n;
    }
    return true;
}

/* utils_base64url_decode reads a C string. A segment inside the token
 * is followed by '.' or ends at the MAC, so copy the counted bytes. */
unsigned char *blob_signed_decode_segment(const char *text, size_t n, size_t *out_len) {
    char copy[BLOBS_SIGNED_TOKEN_MAX + 1];
    unsigned char *decoded;

    if (!text || !out_len || n == 0 || n > BLOBS_SIGNED_TOKEN_MAX) {
        return NULL;
    }
    memcpy(copy, text, n);
    copy[n] = '\0';
    decoded = utils_base64url_decode(copy, out_len);
    explicit_bzero(copy, n);
    return decoded;
}

void blob_signed_mint_clear(BlobSignedMintOut *out) {
    if (!out) {
        return;
    }
    explicit_bzero(out, sizeof(*out));
}

bool blob_signed_prefix_copy(const char *prefix, char *out, size_t out_len) {
    size_t n;

    if (!out || out_len == 0) {
        return false;
    }
    if (!prefix || prefix[0] == '\0') {
        prefix = "/api";
    }
    n = strlen(prefix);
    while (n > 1 && prefix[n - 1] == '/') {
        n--;
    }
    if (n >= out_len) {
        return false;
    }
    memcpy(out, prefix, n);
    out[n] = '\0';
    return true;
}

const char *blob_signed_mint(const BlobStoreConfig *store, const char *database,
                             int32_t cell, const BlobSignedMintOpts *opts, time_t now,
                             const char *api_prefix, BlobSignedMintOut *out) {
    unsigned char raw[16];
    unsigned char key[BLOBS_KEY_LEN];
    unsigned char *mac = NULL;
    unsigned int mac_len = 0;
    json_t *payload = NULL;
    char *text = NULL;
    char *payload_b64 = NULL;
    char *mac_b64 = NULL;
    char type[BLOBS_SIGNED_MIME_LEN];
    int ttl;
    int cap;
    int max_bytes;
    bool single_use;
    const char *err = "error";
    struct tm tm_buf;
    time_t exp;

    if (out) {
        blob_signed_mint_clear(out);
    }
    explicit_bzero(key, sizeof(key));
    if (!store || !store->Name || !opts || !out || !blob_signed_database_ok(database) ||
        !blob_signed_cell_ok(cell)) {
        return err;
    }
    if (!store->SignedUploads.Enabled) {
        return "signed uploads disabled";
    }
    ttl = opts->ttl_seconds;
    if (ttl == 0) {
        ttl = store->SignedUploads.DefaultTTLSeconds;
    }
    if (ttl < BLOBS_SIGNED_TTL_MIN || ttl > store->SignedUploads.MaxTTLSeconds) {
        return "invalid ttl";
    }
    cap = blob_signed_effective_max(store);
    if (cap < 1) {
        return err;
    }
    max_bytes = opts->max_bytes;
    if (max_bytes == 0) {
        max_bytes = cap;
    }
    if (max_bytes < 0) {
        return err;
    }
    if (max_bytes > cap) {
        max_bytes = cap;
    }
    if (opts->sha256 && opts->sha256[0] != '\0' &&
        !blob_signed_hex_ok(opts->sha256, BLOB_ID_HEX_LEN)) {
        return err;
    }
    type[0] = '\0';
    if (opts->content_type && opts->content_type[0] != '\0') {
        if (!blob_signed_normalize_type(opts->content_type, type, sizeof(type))) {
            return err;
        }
        if (!blobs_signed_type_allowed(&store->SignedUploads, type)) {
            return err;
        }
    }
    if (opts->single_use == 0) {
        single_use = false;
    } else if (opts->single_use == 1 || opts->single_use == -1) {
        single_use = opts->single_use == 1 ? true : store->SignedUploads.SingleUse;
    } else {
        return err;
    }
    if (RAND_bytes(raw, (int)sizeof(raw)) != 1 || !blob_signed_derive_key(store, key)) {
        explicit_bzero(key, sizeof(key));
        return err;
    }
    blob_signed_hex_encode(raw, sizeof(raw), out->jti);
    exp = now + (time_t)ttl;
    payload = json_object();
    if (!payload ||
        json_object_set_new(payload, "v", json_integer(1)) != 0 ||
        json_object_set_new(payload, "jti", json_string(out->jti)) != 0 ||
        json_object_set_new(payload, "store", json_string(store->Name)) != 0 ||
        json_object_set_new(payload, "db", json_string(database)) != 0 ||
        json_object_set_new(payload, "cell", json_integer(cell)) != 0 ||
        json_object_set_new(payload, "exp", json_integer((json_int_t)exp)) != 0 ||
        json_object_set_new(payload, "max_bytes", json_integer(max_bytes)) != 0 ||
        json_object_set_new(payload, "su", single_use ? json_true() : json_false()) != 0) {
        json_decref(payload);
        explicit_bzero(key, sizeof(key));
        blob_signed_mint_clear(out);
        return err;
    }
    if (opts->sha256 && opts->sha256[0] != '\0' &&
        json_object_set_new(payload, "sha256", json_string(opts->sha256)) != 0) {
        json_decref(payload);
        explicit_bzero(key, sizeof(key));
        blob_signed_mint_clear(out);
        return err;
    }
    if (type[0] != '\0' &&
        json_object_set_new(payload, "ct", json_string(type)) != 0) {
        json_decref(payload);
        explicit_bzero(key, sizeof(key));
        blob_signed_mint_clear(out);
        return err;
    }
    text = json_dumps(payload, JSON_COMPACT | JSON_SORT_KEYS);
    json_decref(payload);
    payload = NULL;
    if (!text) {
        explicit_bzero(key, sizeof(key));
        blob_signed_mint_clear(out);
        return err;
    }
    payload_b64 = utils_base64url_encode((const unsigned char *)text, strlen(text));
    free(text);
    if (!payload_b64) {
        explicit_bzero(key, sizeof(key));
        blob_signed_mint_clear(out);
        return err;
    }
    {
        int wrote = snprintf(out->token, sizeof(out->token), "v1.%s", payload_b64);

        if (wrote < 4 || (size_t)wrote >= sizeof(out->token)) {
            free(payload_b64);
            explicit_bzero(key, sizeof(key));
            blob_signed_mint_clear(out);
            return err;
        }
    }
    mac = utils_hmac_sha256((const unsigned char *)out->token, strlen(out->token),
                            (const char *)key, BLOBS_KEY_LEN, &mac_len);
    explicit_bzero(key, sizeof(key));
    if (!mac || mac_len != BLOBS_KEY_LEN) {
        free(mac);
        free(payload_b64);
        blob_signed_mint_clear(out);
        return err;
    }
    mac_b64 = utils_base64url_encode(mac, mac_len);
    explicit_bzero(mac, mac_len);
    free(mac);
    {
        char prefix[64];
        int token_wrote = mac_b64 ? snprintf(out->token, sizeof(out->token), "v1.%s.%s",
                                             payload_b64, mac_b64) : -1;
        int path_wrote = -1;

        if (token_wrote >= 8 && (size_t)token_wrote < sizeof(out->token) &&
            blob_signed_prefix_copy(api_prefix, prefix, sizeof(prefix))) {
            path_wrote = snprintf(out->path, sizeof(out->path), "%s/blob/upload/%s",
                                  prefix, out->token);
        }
        if (!mac_b64 || token_wrote < 8 || (size_t)token_wrote >= sizeof(out->token) ||
            path_wrote < 8 || (size_t)path_wrote >= sizeof(out->path) ||
            gmtime_r(&exp, &tm_buf) == NULL ||
            strftime(out->expires_at, sizeof(out->expires_at), "%Y-%m-%dT%H:%M:%SZ",
                     &tm_buf) == 0) {
            free(payload_b64);
            free(mac_b64);
            blob_signed_mint_clear(out);
            return err;
        }
    }
    free(payload_b64);
    free(mac_b64);
    out->max_bytes = max_bytes;
    out->single_use = single_use;
    return NULL;
}

bool blob_signed_json_int(const json_t *value, json_int_t *out) {
    if (!value || !out || !json_is_integer(value)) {
        return false;
    }
    *out = json_integer_value(value);
    return true;
}

BlobSignedStatus blob_signed_read_claims(const json_t *payload, const BlobsConfig *blobs,
                                         time_t now, BlobSignedClaims *out) {
    const char *jti;
    const char *store_name;
    const char *database;
    const char *sha;
    const char *ct;
    json_int_t cell_raw = 0;
    json_int_t exp_raw = 0;
    json_int_t max_raw = 0;
    json_int_t version = 0;
    size_t index = 0;
    const BlobStoreConfig *store;
    int cap;

    if (!payload || !blobs || !out || !json_is_object(payload)) {
        return BLOB_SIGNED_INVALID;
    }
    memset(out, 0, sizeof(*out));
    if (!blob_signed_json_int(json_object_get(payload, "v"), &version) || version != 1) {
        return BLOB_SIGNED_INVALID;
    }
    jti = json_string_value(json_object_get(payload, "jti"));
    store_name = json_string_value(json_object_get(payload, "store"));
    database = json_string_value(json_object_get(payload, "db"));
    if (!blob_signed_hex_ok(jti, 32) || !blobs_store_name_ok(store_name) ||
        !blob_signed_database_ok(database)) {
        return BLOB_SIGNED_INVALID;
    }
    if (!blob_api_find_store(blobs, store_name, &index)) {
        return BLOB_SIGNED_NOT_FOUND;
    }
    store = &blobs->Stores[index];
    if (!store->SignedUploads.Enabled) {
        return BLOB_SIGNED_NOT_FOUND;
    }
    if (!blob_signed_json_int(json_object_get(payload, "cell"), &cell_raw) ||
        cell_raw < 0 || cell_raw > BLOBS_SIGNED_CELL_MAX ||
        !blob_signed_json_int(json_object_get(payload, "exp"), &exp_raw) ||
        exp_raw < 0 || exp_raw > BLOB_SIGNED_EXP_MAX ||
        !blob_signed_json_int(json_object_get(payload, "max_bytes"), &max_raw) ||
        !json_is_boolean(json_object_get(payload, "su"))) {
        return BLOB_SIGNED_INVALID;
    }
    cap = blob_signed_effective_max(store);
    if (max_raw < 1 || max_raw > cap) {
        return BLOB_SIGNED_INVALID;
    }
    if (!blob_copy_text(out->jti, sizeof(out->jti), jti) ||
        !blob_copy_text(out->store, sizeof(out->store), store_name) ||
        !blob_copy_text(out->database, sizeof(out->database), database)) {
        return BLOB_SIGNED_INVALID;
    }
    out->cell = (int32_t)cell_raw;
    out->exp = (time_t)exp_raw;
    out->max_bytes = (int)max_raw;
    out->single_use = json_is_true(json_object_get(payload, "su"));
    out->store_index = index;
    sha = json_string_value(json_object_get(payload, "sha256"));
    if (json_object_get(payload, "sha256") != NULL) {
        if (!blob_signed_hex_ok(sha, BLOB_ID_HEX_LEN) ||
            !blob_copy_text(out->sha256, sizeof(out->sha256), sha)) {
            return BLOB_SIGNED_INVALID;
        }
        out->has_sha256 = true;
    }
    ct = json_string_value(json_object_get(payload, "ct"));
    if (json_object_get(payload, "ct") != NULL) {
        if (!blobs_signed_mime_ok(ct) ||
            !blob_copy_text(out->content_type, sizeof(out->content_type), ct) ||
            !blobs_signed_type_allowed(&store->SignedUploads, ct)) {
            return BLOB_SIGNED_INVALID;
        }
        out->has_content_type = true;
    }
    if (out->exp < now) {
        return BLOB_SIGNED_EXPIRED;
    }
    return BLOB_SIGNED_OK;
}

BlobSignedStatus blob_signed_verify(const BlobsConfig *blobs, const char *token,
                                    time_t now, BlobSignedClaims *out) {
    const char *payload_text = NULL;
    size_t payload_len = 0;
    const char *mac_text = NULL;
    size_t mac_len = 0;
    unsigned char *payload = NULL;
    unsigned char *got = NULL;
    unsigned char *expect = NULL;
    size_t decoded_len = 0;
    size_t got_len = 0;
    unsigned int expect_len = 0;
    json_t *root = NULL;
    json_error_t error;
    const char *store_name;
    size_t index = 0;
    unsigned char key[BLOBS_KEY_LEN];
    BlobSignedStatus status = BLOB_SIGNED_INVALID;
    const char *signed_text;
    size_t signed_len;

    explicit_bzero(key, sizeof(key));
    if (out) {
        memset(out, 0, sizeof(*out));
    }
    if (!blobs || !out || !blob_signed_split(token, &payload_text, &payload_len,
                                             &mac_text, &mac_len)) {
        return BLOB_SIGNED_INVALID;
    }
    payload = blob_signed_decode_segment(payload_text, payload_len, &decoded_len);
    if (!payload || decoded_len == 0) {
        free(payload);
        return BLOB_SIGNED_INVALID;
    }
    root = json_loadb((const char *)payload, decoded_len, 0, &error);
    explicit_bzero(payload, decoded_len);
    free(payload);
    payload = NULL;
    if (!json_is_object(root)) {
        json_decref(root);
        return BLOB_SIGNED_INVALID;
    }
    store_name = json_string_value(json_object_get(root, "store"));
    if (!blobs_store_name_ok(store_name) ||
        !blob_api_find_store(blobs, store_name, &index) ||
        !blobs->Stores[index].SignedUploads.Enabled) {
        /* Name the result before json_decref. store_name points into root. */
        status = store_name && blobs_store_name_ok(store_name) ?
                 BLOB_SIGNED_NOT_FOUND : BLOB_SIGNED_INVALID;
        json_decref(root);
        return status;
    }
    if (!blob_signed_derive_key(&blobs->Stores[index], key)) {
        json_decref(root);
        explicit_bzero(key, sizeof(key));
        return BLOB_SIGNED_INVALID;
    }
    signed_text = token;
    signed_len = 3 + payload_len;
    expect = utils_hmac_sha256((const unsigned char *)signed_text, signed_len,
                               (const char *)key, BLOBS_KEY_LEN, &expect_len);
    explicit_bzero(key, sizeof(key));
    got = blob_signed_decode_segment(mac_text, mac_len, &got_len);
    if (!expect || expect_len != BLOBS_KEY_LEN || !got || got_len != BLOBS_KEY_LEN ||
        CRYPTO_memcmp(expect, got, BLOBS_KEY_LEN) != 0) {
        status = BLOB_SIGNED_INVALID;
    } else {
        status = blob_signed_read_claims(root, blobs, now, out);
    }
    if (expect) {
        explicit_bzero(expect, expect_len);
    }
    if (got && got_len > 0) {
        explicit_bzero(got, got_len);
    }
    free(expect);
    free(got);
    json_decref(root);
    if (status != BLOB_SIGNED_OK) {
        memset(out, 0, sizeof(*out));
    }
    return status;
}

int blob_signed_replay_find(const char *jti, const char *store) {
    size_t i;

    if (!jti || !store) {
        return -1;
    }
    for (i = 0; i < BLOBS_SIGNED_REPLAY_CAP; i++) {
        if (!g_blob_signed_replay[i].live) {
            continue;
        }
        if (strcmp(g_blob_signed_replay[i].jti, jti) == 0 &&
            strcmp(g_blob_signed_replay[i].store, store) == 0) {
            return (int)i;
        }
    }
    return -1;
}

bool blob_signed_replay_used(const BlobStoreConfig *store, const BlobSignedClaims *claims,
                             time_t now) {
    int found;
    bool used = false;

    if (!store || !claims || !claims->single_use) {
        return false;
    }
    if (store->SignedUploads.ReplayStore &&
        strcmp(store->SignedUploads.ReplayStore, "database") == 0) {
        return false;
    }
    if (pthread_mutex_lock(&g_blob_signed_replay_mu) != 0) {
        return false;
    }
    found = blob_signed_replay_find(claims->jti, claims->store);
    if (found >= 0 && g_blob_signed_replay[found].exp >= now) {
        used = true;
    }
    pthread_mutex_unlock(&g_blob_signed_replay_mu);
    return used;
}

void blob_signed_claim_capture(const BlobRepoResult *result, void *user) {
    BlobSignedClaimCapture *cap = user;

    if (!cap || !result) {
        return;
    }
    cap->called = true;
    cap->status = result->status;
    cap->affected_rows = result->affected_rows;
}

BlobSignedClaimKind blob_signed_claim_memory(const BlobSignedClaims *claims, time_t now) {
    int found;
    int slot;
    BlobSignedReplaySlot *row;

    if (pthread_mutex_lock(&g_blob_signed_replay_mu) != 0) {
        return BLOB_SIGNED_CLAIM_UNAVAILABLE;
    }
    found = blob_signed_replay_find(claims->jti, claims->store);
    if (found >= 0 && g_blob_signed_replay[found].exp >= now) {
        pthread_mutex_unlock(&g_blob_signed_replay_mu);
        return BLOB_SIGNED_CLAIM_USED;
    }
    if (found >= 0) {
        slot = found;
    } else {
        size_t i;
        int free_slot = -1;
        int soonest = 0;
        time_t soonest_exp = 0;
        bool any = false;

        for (i = 0; i < BLOBS_SIGNED_REPLAY_CAP; i++) {
            if (!g_blob_signed_replay[i].live) {
                if (free_slot < 0) {
                    free_slot = (int)i;
                }
                continue;
            }
            if (!any || g_blob_signed_replay[i].exp < soonest_exp) {
                soonest = (int)i;
                soonest_exp = g_blob_signed_replay[i].exp;
                any = true;
            }
        }
        if (free_slot >= 0) {
            slot = free_slot;
        } else if (any) {
            slot = soonest;
        } else {
            slot = 0;
        }
    }
    row = &g_blob_signed_replay[slot];
    memcpy(row->jti, claims->jti, sizeof(row->jti));
    memcpy(row->store, claims->store, sizeof(row->store));
    row->exp = claims->exp;
    row->live = true;
    pthread_mutex_unlock(&g_blob_signed_replay_mu);
    return BLOB_SIGNED_CLAIM_NEW;
}

BlobSignedClaimKind blob_signed_claim_database(const BlobStoreConfig *store,
                                               const BlobSignedClaims *claims) {
    json_t *params;
    json_t *strings;
    json_t *integers;
    BlobSignedClaimCapture cap;
    int query_ref;

    if (!store || !claims) {
        return BLOB_SIGNED_CLAIM_UNAVAILABLE;
    }
    query_ref = store->SignedUploads.ReplayQueryRefClaim;
    if (query_ref <= 0) {
        return BLOB_SIGNED_CLAIM_UNAVAILABLE;
    }
    params = blob_repo_params();
    if (!params) {
        return BLOB_SIGNED_CLAIM_UNAVAILABLE;
    }
    strings = json_object_get(params, "STRING");
    integers = json_object_get(params, "INTEGER");
    if (!strings || !integers ||
        json_object_set_new(strings, "JTI", json_string(claims->jti)) != 0 ||
        json_object_set_new(strings, "STORE", json_string(claims->store)) != 0 ||
        json_object_set_new(integers, "EXPIRES_UNIX",
                            json_integer((json_int_t)claims->exp)) != 0) {
        json_decref(params);
        return BLOB_SIGNED_CLAIM_UNAVAILABLE;
    }
    memset(&cap, 0, sizeof(cap));
    if (!blob_repo_execute_json(claims->database, query_ref, params,
                                blob_signed_claim_capture, &cap) || !cap.called) {
        return BLOB_SIGNED_CLAIM_UNAVAILABLE;
    }
    if (cap.status == BLOB_REPO_DUPLICATE) {
        return BLOB_SIGNED_CLAIM_USED;
    }
    if (cap.status == BLOB_REPO_OK && cap.affected_rows > 0) {
        return BLOB_SIGNED_CLAIM_NEW;
    }
    if (cap.status == BLOB_REPO_OK && cap.affected_rows == 0) {
        return BLOB_SIGNED_CLAIM_USED;
    }
    return BLOB_SIGNED_CLAIM_UNAVAILABLE;
}

BlobSignedClaimKind blob_signed_claim(const BlobStoreConfig *store,
                                      const BlobSignedClaims *claims, time_t now) {
    if (!store || !claims) {
        return BLOB_SIGNED_CLAIM_UNAVAILABLE;
    }
    if (!claims->single_use) {
        return BLOB_SIGNED_CLAIM_NEW;
    }
    if (store->SignedUploads.ReplayStore &&
        strcmp(store->SignedUploads.ReplayStore, "database") == 0) {
        return blob_signed_claim_database(store, claims);
    }
    return blob_signed_claim_memory(claims, now);
}

int blob_signed_rate_slot(const char *ip) {
    size_t i;
    int free_slot = -1;

    if (!ip) {
        return -1;
    }
    for (i = 0; i < BLOB_SIGNED_RATE_SLOTS; i++) {
        if (g_blob_signed_rate[i].live && strcmp(g_blob_signed_rate[i].ip, ip) == 0) {
            return (int)i;
        }
        if (!g_blob_signed_rate[i].live && free_slot < 0) {
            free_slot = (int)i;
        }
    }
    return free_slot;
}

bool blob_signed_rate_allow(const BlobStoreConfig *store, const char *client_ip, time_t now) {
    const char *ip = client_ip;
    int limit;
    int slot;
    BlobSignedRateSlot *row;
    bool allowed = true;

    if (!store) {
        return false;
    }
    limit = store->SignedUploads.RateLimitPerMinute;
    if (limit <= 0) {
        return true;
    }
    if (!ip || ip[0] == '\0') {
        ip = "unknown";
    }
    if (pthread_mutex_lock(&g_blob_signed_rate_mu) != 0) {
        return false;
    }
    slot = blob_signed_rate_slot(ip);
    if (slot < 0) {
        pthread_mutex_unlock(&g_blob_signed_rate_mu);
        return false;
    }
    row = &g_blob_signed_rate[slot];
    if (!row->live || strcmp(row->ip, ip) != 0 || now - row->window_start >= 60) {
        memset(row, 0, sizeof(*row));
        blob_copy_text(row->ip, sizeof(row->ip), ip);
        row->window_start = now;
        row->count = 0;
        row->live = true;
    }
    if (row->count >= limit) {
        allowed = false;
    } else {
        row->count++;
    }
    pthread_mutex_unlock(&g_blob_signed_rate_mu);
    return allowed;
}
