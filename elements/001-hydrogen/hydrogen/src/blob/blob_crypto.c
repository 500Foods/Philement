/*
 * Blob encryption at rest.
 *
 * Layout: magic HBL1 (4), key id (4), nonce (12), ciphertext, tag (16).
 * Overhead is 36 bytes. The key id is the first four bytes of SHA-256
 * of the 32-byte key. Magic and key id are GCM additional data.
 */

#include <src/hydrogen.h>

#include <limits.h>
#include <string.h>

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <src/blob/blob.h>

bool blob_key_id(const unsigned char key[BLOBS_KEY_LEN],
                 unsigned char out[BLOB_KEY_ID_LEN]) {
    unsigned char hash[SHA256_DIGEST_LENGTH];

    if (!key || !out) {
        return false;
    }
    if (SHA256(key, BLOBS_KEY_LEN, hash) == NULL) {
        return false;
    }
    memcpy(out, hash, BLOB_KEY_ID_LEN);
    explicit_bzero(hash, sizeof(hash));
    return true;
}

bool blob_encrypt(const unsigned char key[BLOBS_KEY_LEN],
                  const unsigned char *plain, size_t plain_len,
                  unsigned char *out, size_t out_cap, size_t *out_len) {
    EVP_CIPHER_CTX *ctx = NULL;
    unsigned char nonce[BLOB_NONCE_LEN];
    unsigned char tag[BLOB_TAG_LEN];
    unsigned char key_id[BLOB_KEY_ID_LEN];
    unsigned char aad[BLOB_MAGIC_LEN + BLOB_KEY_ID_LEN];
    const unsigned char *data = plain ? plain : (const unsigned char *)"";
    int written = 0;
    int final_len = 0;
    bool ok = false;

    if (out_len) {
        *out_len = 0;
    }
    if (!key || !out || !out_len) {
        return false;
    }
    if (plain_len > 0 && !plain) {
        return false;
    }
    if (plain_len > (size_t)BLOBS_MAX_BYTES_CEILING || plain_len > (size_t)INT_MAX) {
        return false;
    }
    if (out_cap < plain_len + BLOB_OVERHEAD) {
        return false;
    }
    if (!blob_key_id(key, key_id) || RAND_bytes(nonce, BLOB_NONCE_LEN) != 1) {
        log_this(SR_BLOB, "Blobs could not prepare an encryption header", LOG_LEVEL_ERROR, 0);
        return false;
    }

    memcpy(aad, BLOB_MAGIC, BLOB_MAGIC_LEN);
    memcpy(aad + BLOB_MAGIC_LEN, key_id, BLOB_KEY_ID_LEN);
    ctx = EVP_CIPHER_CTX_new();
    if (ctx &&
        EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, NULL, NULL) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, BLOB_NONCE_LEN, NULL) == 1 &&
        EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce) == 1 &&
        EVP_EncryptUpdate(ctx, NULL, &written, aad, (int)sizeof(aad)) == 1 &&
        EVP_EncryptUpdate(ctx, out + BLOB_HEADER_LEN, &written, data, (int)plain_len) == 1 &&
        (size_t)written == plain_len &&
        EVP_EncryptFinal_ex(ctx, out + BLOB_HEADER_LEN + written, &final_len) == 1 &&
        final_len == 0 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, BLOB_TAG_LEN, tag) == 1) {
        memcpy(out, BLOB_MAGIC, BLOB_MAGIC_LEN);
        memcpy(out + BLOB_MAGIC_LEN, key_id, BLOB_KEY_ID_LEN);
        memcpy(out + BLOB_MAGIC_LEN + BLOB_KEY_ID_LEN, nonce, BLOB_NONCE_LEN);
        memcpy(out + BLOB_HEADER_LEN + plain_len, tag, BLOB_TAG_LEN);
        *out_len = plain_len + BLOB_OVERHEAD;
        ok = true;
    }
    if (!ok) {
        explicit_bzero(out, plain_len + BLOB_OVERHEAD);
        log_this(SR_BLOB, "Blobs encryption failed", LOG_LEVEL_ERROR, 0);
    }
    explicit_bzero(nonce, sizeof(nonce));
    explicit_bzero(tag, sizeof(tag));
    explicit_bzero(key_id, sizeof(key_id));
    explicit_bzero(aad, sizeof(aad));
    EVP_CIPHER_CTX_free(ctx);
    return ok;
}

bool blob_decrypt(const unsigned char key[BLOBS_KEY_LEN],
                  const unsigned char *in, size_t in_len,
                  unsigned char *out, size_t out_cap, size_t *out_len) {
    EVP_CIPHER_CTX *ctx = NULL;
    unsigned char expect_id[BLOB_KEY_ID_LEN];
    unsigned char aad[BLOB_MAGIC_LEN + BLOB_KEY_ID_LEN];
    unsigned char tag[BLOB_TAG_LEN];
    size_t plain_len;
    int written = 0;
    int final_len = 0;
    bool ok = false;

    if (out_len) {
        *out_len = 0;
    }
    if (!key || !in || !out || !out_len || in_len < BLOB_OVERHEAD) {
        return false;
    }
    plain_len = in_len - BLOB_OVERHEAD;
    if (plain_len > (size_t)BLOBS_MAX_BYTES_CEILING || plain_len > (size_t)INT_MAX ||
        out_cap < plain_len) {
        return false;
    }
    if (memcmp(in, BLOB_MAGIC, BLOB_MAGIC_LEN) != 0 || !blob_key_id(key, expect_id)) {
        return false;
    }
    if (memcmp(in + BLOB_MAGIC_LEN, expect_id, BLOB_KEY_ID_LEN) != 0) {
        explicit_bzero(expect_id, sizeof(expect_id));
        return false;
    }

    memcpy(aad, in, sizeof(aad));
    memcpy(tag, in + BLOB_HEADER_LEN + plain_len, BLOB_TAG_LEN);
    ctx = EVP_CIPHER_CTX_new();
    if (ctx &&
        EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, NULL, NULL) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, BLOB_NONCE_LEN, NULL) == 1 &&
        EVP_DecryptInit_ex(ctx, NULL, NULL, key,
                           in + BLOB_MAGIC_LEN + BLOB_KEY_ID_LEN) == 1 &&
        EVP_DecryptUpdate(ctx, NULL, &written, aad, (int)sizeof(aad)) == 1 &&
        EVP_DecryptUpdate(ctx, out, &written, in + BLOB_HEADER_LEN, (int)plain_len) == 1 &&
        (size_t)written == plain_len &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, BLOB_TAG_LEN, tag) == 1 &&
        EVP_DecryptFinal_ex(ctx, out + written, &final_len) == 1 &&
        final_len == 0) {
        *out_len = plain_len;
        ok = true;
    }
    if (!ok) {
        explicit_bzero(out, plain_len);
    }
    explicit_bzero(expect_id, sizeof(expect_id));
    explicit_bzero(aad, sizeof(aad));
    explicit_bzero(tag, sizeof(tag));
    EVP_CIPHER_CTX_free(ctx);
    return ok;
}
