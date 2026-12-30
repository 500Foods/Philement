/*
 * OIDC RP shared-store encryption (HOD1).
 *
 * Wire layout before base64: magic "HOD1" (4), key id (4), nonce (12),
 * ciphertext, GCM tag (16). Overhead is 36 bytes. The key id is the first
 * four bytes of SHA-256 of the 32-byte key.
 *
 * Additional data is magic || key id || purpose || "|" || provider || "|"
 * || primary-key hash. purpose is "state", "handoff", or "idp_tokens".
 * A mismatched key id fails closed and does not return plaintext.
 */

#ifndef OIDC_RP_CRYPTO_H
#define OIDC_RP_CRYPTO_H

#include <stdbool.h>
#include <stddef.h>

#define OIDC_RP_CRYPTO_MAGIC "HOD1"
#define OIDC_RP_CRYPTO_MAGIC_LEN 4
#define OIDC_RP_CRYPTO_KEY_ID_LEN 4
#define OIDC_RP_CRYPTO_NONCE_LEN 12
#define OIDC_RP_CRYPTO_TAG_LEN 16
#define OIDC_RP_CRYPTO_HEADER_LEN 20
#define OIDC_RP_CRYPTO_OVERHEAD 36
#define OIDC_RP_CRYPTO_KEY_LEN 32

bool oidc_rp_crypto_key_id(const unsigned char key[OIDC_RP_CRYPTO_KEY_LEN],
                           unsigned char out[OIDC_RP_CRYPTO_KEY_ID_LEN]);

bool oidc_rp_crypto_build_aad(const unsigned char key_id[OIDC_RP_CRYPTO_KEY_ID_LEN],
                              const char *purpose,
                              const char *provider,
                              const char *primary_hash,
                              unsigned char *aad,
                              size_t aad_cap,
                              size_t *aad_len);

/*
 * Seal plaintext. On success *out is a malloc'd envelope of *out_len bytes.
 * On failure *out is NULL. The caller frees *out.
 */
bool oidc_rp_crypto_seal(const unsigned char key[OIDC_RP_CRYPTO_KEY_LEN],
                         const char *purpose,
                         const char *provider,
                         const char *primary_hash,
                         const unsigned char *plain,
                         size_t plain_len,
                         unsigned char **out,
                         size_t *out_len);

/*
 * Open an envelope. *out must be NULL on entry. On success *out is a
 * malloc'd buffer of *out_len bytes plus a trailing NUL that is not
 * counted. On failure *out is NULL and any partial plaintext is wiped.
 */
bool oidc_rp_crypto_open(const unsigned char key[OIDC_RP_CRYPTO_KEY_LEN],
                         const char *purpose,
                         const char *provider,
                         const char *primary_hash,
                         const unsigned char *in,
                         size_t in_len,
                         unsigned char **out,
                         size_t *out_len);

#endif /* OIDC_RP_CRYPTO_H */
