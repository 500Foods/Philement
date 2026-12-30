/*
 * HOD1 seal and open for the shared OIDC RP stores.
 * AES-256-GCM. Callers must not log plaintext, keys, or envelopes.
 */

#include <src/hydrogen.h>

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include "oidc_rp_crypto.h"

bool oidc_rp_crypto_key_id(const unsigned char key[OIDC_RP_CRYPTO_KEY_LEN],
                           unsigned char out[OIDC_RP_CRYPTO_KEY_ID_LEN]) {
    unsigned char hash[SHA256_DIGEST_LENGTH];

    if (!key || !out) {
        return false;
    }
    if (SHA256(key, OIDC_RP_CRYPTO_KEY_LEN, hash) == NULL) {
        return false;
    }
    memcpy(out, hash, OIDC_RP_CRYPTO_KEY_ID_LEN);
    explicit_bzero(hash, sizeof(hash));
    return true;
}

bool oidc_rp_crypto_build_aad(const unsigned char key_id[OIDC_RP_CRYPTO_KEY_ID_LEN],
                              const char *purpose,
                              const char *provider,
                              const char *primary_hash,
                              unsigned char *aad,
                              size_t aad_cap,
                              size_t *aad_len) {
    size_t purpose_len;
    size_t provider_len;
    size_t hash_len;
    size_t need;

    if (aad_len) {
        *aad_len = 0;
    }
    if (!key_id || !purpose || !provider || !primary_hash || !aad || !aad_len) {
        return false;
    }
    purpose_len = strlen(purpose);
    provider_len = strlen(provider);
    hash_len = strlen(primary_hash);
    need = (size_t)OIDC_RP_CRYPTO_MAGIC_LEN + (size_t)OIDC_RP_CRYPTO_KEY_ID_LEN
           + purpose_len + 1u + provider_len + 1u + hash_len;
    if (need > aad_cap || need > (size_t)INT_MAX) {
        return false;
    }
    memcpy(aad, OIDC_RP_CRYPTO_MAGIC, OIDC_RP_CRYPTO_MAGIC_LEN);
    memcpy(aad + OIDC_RP_CRYPTO_MAGIC_LEN, key_id, OIDC_RP_CRYPTO_KEY_ID_LEN);
    memcpy(aad + 8, purpose, purpose_len);
    aad[8 + purpose_len] = '|';
    memcpy(aad + 9 + purpose_len, provider, provider_len);
    aad[9 + purpose_len + provider_len] = '|';
    memcpy(aad + 10 + purpose_len + provider_len, primary_hash, hash_len);
    *aad_len = need;
    return true;
}

bool oidc_rp_crypto_seal(const unsigned char key[OIDC_RP_CRYPTO_KEY_LEN],
                         const char *purpose,
                         const char *provider,
                         const char *primary_hash,
                         const unsigned char *plain,
                         size_t plain_len,
                         unsigned char **out,
                         size_t *out_len) {
    EVP_CIPHER_CTX *ctx = NULL;
    unsigned char nonce[OIDC_RP_CRYPTO_NONCE_LEN];
    unsigned char tag[OIDC_RP_CRYPTO_TAG_LEN];
    unsigned char key_id[OIDC_RP_CRYPTO_KEY_ID_LEN];
    unsigned char aad[512];
    unsigned char *buf = NULL;
    const unsigned char *data = plain ? plain : (const unsigned char *)"";
    size_t aad_len = 0;
    size_t total;
    int written = 0;
    int final_len = 0;
    bool ok = false;

    if (out_len) {
        *out_len = 0;
    }
    if (out) {
        *out = NULL;
    }
    if (!key || !purpose || !provider || !primary_hash || !out || !out_len) {
        return false;
    }
    if (plain_len > 0 && !plain) {
        return false;
    }
    if (plain_len > (size_t)INT_MAX || plain_len > SIZE_MAX - (size_t)OIDC_RP_CRYPTO_OVERHEAD) {
        return false;
    }
    if (!oidc_rp_crypto_key_id(key, key_id) || RAND_bytes(nonce, OIDC_RP_CRYPTO_NONCE_LEN) != 1) {
        log_this(SR_AUTH, "OIDC RP store could not prepare an encryption header", LOG_LEVEL_ERROR, 0);
        explicit_bzero(nonce, sizeof(nonce));
        explicit_bzero(key_id, sizeof(key_id));
        return false;
    }
    if (!oidc_rp_crypto_build_aad(key_id, purpose, provider, primary_hash,
                                  aad, sizeof(aad), &aad_len)) {
        explicit_bzero(nonce, sizeof(nonce));
        explicit_bzero(key_id, sizeof(key_id));
        return false;
    }

    total = plain_len + (size_t)OIDC_RP_CRYPTO_OVERHEAD;
    buf = malloc(total);
    if (!buf) {
        explicit_bzero(nonce, sizeof(nonce));
        explicit_bzero(key_id, sizeof(key_id));
        explicit_bzero(aad, sizeof(aad));
        return false;
    }

    ctx = EVP_CIPHER_CTX_new();
    if (ctx &&
        EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, NULL, NULL) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, OIDC_RP_CRYPTO_NONCE_LEN, NULL) == 1 &&
        EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce) == 1 &&
        EVP_EncryptUpdate(ctx, NULL, &written, aad, (int)aad_len) == 1 &&
        EVP_EncryptUpdate(ctx, buf + OIDC_RP_CRYPTO_HEADER_LEN, &written, data, (int)plain_len) == 1 &&
        (size_t)written == plain_len &&
        EVP_EncryptFinal_ex(ctx, buf + OIDC_RP_CRYPTO_HEADER_LEN + written, &final_len) == 1 &&
        final_len == 0 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, OIDC_RP_CRYPTO_TAG_LEN, tag) == 1) {
        memcpy(buf, OIDC_RP_CRYPTO_MAGIC, OIDC_RP_CRYPTO_MAGIC_LEN);
        memcpy(buf + OIDC_RP_CRYPTO_MAGIC_LEN, key_id, OIDC_RP_CRYPTO_KEY_ID_LEN);
        memcpy(buf + OIDC_RP_CRYPTO_MAGIC_LEN + OIDC_RP_CRYPTO_KEY_ID_LEN, nonce, OIDC_RP_CRYPTO_NONCE_LEN);
        memcpy(buf + OIDC_RP_CRYPTO_HEADER_LEN + plain_len, tag, OIDC_RP_CRYPTO_TAG_LEN);
        *out = buf;
        *out_len = total;
        ok = true;
    }
    if (!ok) {
        explicit_bzero(buf, total);
        free(buf);
        log_this(SR_AUTH, "OIDC RP store encryption failed", LOG_LEVEL_ERROR, 0);
    }
    explicit_bzero(nonce, sizeof(nonce));
    explicit_bzero(tag, sizeof(tag));
    explicit_bzero(key_id, sizeof(key_id));
    explicit_bzero(aad, aad_len > 0 ? aad_len : sizeof(aad));
    EVP_CIPHER_CTX_free(ctx);
    return ok;
}

bool oidc_rp_crypto_open(const unsigned char key[OIDC_RP_CRYPTO_KEY_LEN],
                         const char *purpose,
                         const char *provider,
                         const char *primary_hash,
                         const unsigned char *in,
                         size_t in_len,
                         unsigned char **out,
                         size_t *out_len) {
    EVP_CIPHER_CTX *ctx = NULL;
    unsigned char expect_id[OIDC_RP_CRYPTO_KEY_ID_LEN];
    unsigned char aad[512];
    unsigned char tag[OIDC_RP_CRYPTO_TAG_LEN];
    unsigned char *buf = NULL;
    size_t aad_len = 0;
    size_t plain_len;
    int written = 0;
    int final_len = 0;
    bool ok = false;

    if (out_len) {
        *out_len = 0;
    }
    if (!key || !purpose || !provider || !primary_hash || !in || !out || !out_len) {
        if (out) {
            *out = NULL;
        }
        return false;
    }
    *out = NULL;
    if (in_len < (size_t)OIDC_RP_CRYPTO_OVERHEAD) {
        return false;
    }
    plain_len = in_len - (size_t)OIDC_RP_CRYPTO_OVERHEAD;
    if (plain_len > (size_t)INT_MAX) {
        return false;
    }
    if (memcmp(in, OIDC_RP_CRYPTO_MAGIC, OIDC_RP_CRYPTO_MAGIC_LEN) != 0) {
        log_this(SR_AUTH, "OIDC RP store decrypt failed", LOG_LEVEL_ERROR, 0);
        return false;
    }
    if (!oidc_rp_crypto_key_id(key, expect_id)) {
        return false;
    }
    if (memcmp(in + OIDC_RP_CRYPTO_MAGIC_LEN, expect_id, OIDC_RP_CRYPTO_KEY_ID_LEN) != 0) {
        log_this(SR_AUTH, "OIDC RP store key id mismatch", LOG_LEVEL_ERROR, 0);
        explicit_bzero(expect_id, sizeof(expect_id));
        return false;
    }
    if (!oidc_rp_crypto_build_aad(expect_id, purpose, provider, primary_hash,
                                  aad, sizeof(aad), &aad_len)) {
        explicit_bzero(expect_id, sizeof(expect_id));
        return false;
    }

    buf = malloc(plain_len + 1u);
    if (!buf) {
        explicit_bzero(expect_id, sizeof(expect_id));
        explicit_bzero(aad, aad_len);
        return false;
    }
    memcpy(tag, in + OIDC_RP_CRYPTO_HEADER_LEN + plain_len, OIDC_RP_CRYPTO_TAG_LEN);
    ctx = EVP_CIPHER_CTX_new();
    if (ctx &&
        EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, NULL, NULL) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, OIDC_RP_CRYPTO_NONCE_LEN, NULL) == 1 &&
        EVP_DecryptInit_ex(ctx, NULL, NULL, key,
                           in + OIDC_RP_CRYPTO_MAGIC_LEN + OIDC_RP_CRYPTO_KEY_ID_LEN) == 1 &&
        EVP_DecryptUpdate(ctx, NULL, &written, aad, (int)aad_len) == 1 &&
        EVP_DecryptUpdate(ctx, buf, &written,
                          in + OIDC_RP_CRYPTO_HEADER_LEN, (int)plain_len) == 1 &&
        (size_t)written == plain_len &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, OIDC_RP_CRYPTO_TAG_LEN, tag) == 1 &&
        EVP_DecryptFinal_ex(ctx, buf + written, &final_len) == 1 &&
        final_len == 0) {
        buf[plain_len] = '\0';
        *out = buf;
        *out_len = plain_len;
        ok = true;
    }
    if (!ok) {
        explicit_bzero(buf, plain_len + 1u);
        free(buf);
        log_this(SR_AUTH, "OIDC RP store decrypt failed", LOG_LEVEL_ERROR, 0);
    }
    explicit_bzero(expect_id, sizeof(expect_id));
    explicit_bzero(tag, sizeof(tag));
    explicit_bzero(aad, aad_len > 0 ? aad_len : sizeof(aad));
    EVP_CIPHER_CTX_free(ctx);
    return ok;
}
