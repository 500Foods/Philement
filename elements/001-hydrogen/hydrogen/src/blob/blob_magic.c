/*
 * Magic-byte names for signed uploads and URL import.
 *
 * This is a signature check, not a decoder. An unknown prefix is NULL.
 * blob_sniff_content_type still falls back to text or octet-stream.
 */

#include <src/hydrogen.h>

#include <string.h>

#include <src/blob/blob.h>

bool blob_magic_is(const unsigned char *plain, size_t plain_len,
                   const void *sig, size_t sig_len) {
    if (!plain || !sig || plain_len < sig_len) {
        return false;
    }
    return memcmp(plain, sig, sig_len) == 0;
}

const char *blob_magic_brand(const unsigned char *plain, size_t plain_len) {
    if (!plain || plain_len < 12 || memcmp(plain + 4, "ftyp", 4) != 0) {
        return NULL;
    }
    if (memcmp(plain + 8, "heic", 4) == 0 || memcmp(plain + 8, "heix", 4) == 0) {
        return "image/heic";
    }
    if (memcmp(plain + 8, "mif1", 4) == 0) {
        return "image/heif";
    }
    return NULL;
}

const char *blob_magic_mime(const unsigned char *plain, size_t plain_len) {
    const char *brand;

    if (!plain || plain_len == 0) {
        return NULL;
    }
    if (blob_magic_is(plain, plain_len, "\x89PNG\r\n\x1a\n", 8)) {
        return "image/png";
    }
    if (plain_len >= 3 && plain[0] == 0xFF && plain[1] == 0xD8 && plain[2] == 0xFF) {
        return "image/jpeg";
    }
    if (blob_magic_is(plain, plain_len, "GIF87a", 6) ||
        blob_magic_is(plain, plain_len, "GIF89a", 6)) {
        return "image/gif";
    }
    if (plain_len >= 12 && memcmp(plain, "RIFF", 4) == 0 &&
        memcmp(plain + 8, "WEBP", 4) == 0) {
        return "image/webp";
    }
    if (plain_len >= 4 &&
        ((plain[0] == 'I' && plain[1] == 'I' && plain[2] == '*' && plain[3] == 0) ||
         (plain[0] == 'M' && plain[1] == 'M' && plain[2] == 0 && plain[3] == '*'))) {
        return "image/tiff";
    }
    brand = blob_magic_brand(plain, plain_len);
    if (brand) {
        return brand;
    }
    if (blob_magic_is(plain, plain_len, "%PDF-", 5)) {
        return "application/pdf";
    }
    if (blob_magic_is(plain, plain_len, "PK\x03\x04", 4)) {
        return "application/zip";
    }
    return NULL;
}
