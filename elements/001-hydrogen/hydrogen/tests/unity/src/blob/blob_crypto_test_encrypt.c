/*
 * Unity Test File: blob_encrypt
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/blob/blob.h>

#include <string.h>

static void fill_key(unsigned char key[BLOBS_KEY_LEN], unsigned char byte);
static void test_blob_encrypt_round_trip(void);
static void test_blob_encrypt_rejects_bad_arguments(void);
static void test_blob_decrypt_rejects_tampering(void);

void setUp(void) {
}

void tearDown(void) {
}

static void fill_key(unsigned char key[BLOBS_KEY_LEN], unsigned char byte) {
    memset(key, byte, BLOBS_KEY_LEN);
}

static void test_blob_encrypt_round_trip(void) {
    unsigned char key[BLOBS_KEY_LEN];
    unsigned char key_id[BLOB_KEY_ID_LEN];
    unsigned char other[BLOBS_KEY_LEN];
    const unsigned char plain[] = "accounts";
    unsigned char cipher[64];
    unsigned char back[32];
    size_t cipher_len = 0;
    size_t back_len = 0;
    size_t plain_len = sizeof(plain) - 1;

    fill_key(key, 'A');
    fill_key(other, 'B');
    TEST_ASSERT_TRUE(blob_key_id(key, key_id));
    TEST_ASSERT_TRUE(blob_encrypt(key, plain, plain_len, cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_EQUAL_UINT((unsigned)(plain_len + BLOB_OVERHEAD), (unsigned)cipher_len);
    TEST_ASSERT_EQUAL_INT(36, BLOB_OVERHEAD);
    TEST_ASSERT_EQUAL_MEMORY(BLOB_MAGIC, cipher, BLOB_MAGIC_LEN);
    TEST_ASSERT_EQUAL_MEMORY(key_id, cipher + BLOB_MAGIC_LEN, BLOB_KEY_ID_LEN);
    TEST_ASSERT_TRUE(blob_decrypt(key, cipher, cipher_len, back, sizeof(back), &back_len));
    TEST_ASSERT_EQUAL_UINT((unsigned)plain_len, (unsigned)back_len);
    TEST_ASSERT_EQUAL_MEMORY(plain, back, plain_len);
    TEST_ASSERT_FALSE(blob_decrypt(other, cipher, cipher_len, back, sizeof(back), &back_len));
    explicit_bzero(key, sizeof(key));
    explicit_bzero(other, sizeof(other));
    explicit_bzero(back, sizeof(back));
}

static void test_blob_encrypt_rejects_bad_arguments(void) {
    unsigned char key[BLOBS_KEY_LEN];
    unsigned char cipher[80];
    unsigned char back[8];
    size_t cipher_len = 99;
    size_t back_len = 99;
    const unsigned char plain[] = "x";

    fill_key(key, 'A');
    TEST_ASSERT_FALSE(blob_encrypt(NULL, plain, 1, cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_FALSE(blob_encrypt(key, NULL, 1, cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_FALSE(blob_encrypt(key, plain, 1, NULL, sizeof(cipher), &cipher_len));
    TEST_ASSERT_FALSE(blob_encrypt(key, plain, 1, cipher, sizeof(cipher), NULL));
    TEST_ASSERT_FALSE(blob_encrypt(key, plain, 1, cipher, BLOB_OVERHEAD, &cipher_len));
    TEST_ASSERT_FALSE(blob_encrypt(key, plain, (size_t)BLOBS_MAX_BYTES_CEILING + 1,
                                   cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_TRUE(blob_encrypt(key, NULL, 0, cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_EQUAL_UINT((unsigned)BLOB_OVERHEAD, (unsigned)cipher_len);
    TEST_ASSERT_TRUE(blob_decrypt(key, cipher, cipher_len, back, sizeof(back), &back_len));
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)back_len);
    TEST_ASSERT_FALSE(blob_key_id(NULL, cipher));
    TEST_ASSERT_FALSE(blob_key_id(key, NULL));
    TEST_ASSERT_FALSE(blob_decrypt(NULL, cipher, cipher_len, back, sizeof(back), &back_len));
    TEST_ASSERT_FALSE(blob_decrypt(key, cipher, 10, back, sizeof(back), &back_len));
    TEST_ASSERT_TRUE(blob_encrypt(key, plain, 1, cipher, sizeof(cipher), &cipher_len));
    TEST_ASSERT_FALSE(blob_decrypt(key, cipher, cipher_len, back, 0, &back_len));
    explicit_bzero(key, sizeof(key));
}

static void test_blob_decrypt_rejects_tampering(void) {
    unsigned char key[BLOBS_KEY_LEN];
    const unsigned char plain[] = "accounts";
    unsigned char cipher[64];
    unsigned char back[32];
    size_t cipher_len = 0;
    size_t back_len = 0;
    size_t plain_len = sizeof(plain) - 1;

    fill_key(key, 'C');
    TEST_ASSERT_TRUE(blob_encrypt(key, plain, plain_len, cipher, sizeof(cipher), &cipher_len));
    cipher[BLOB_HEADER_LEN] ^= 0x01;
    TEST_ASSERT_FALSE(blob_decrypt(key, cipher, cipher_len, back, sizeof(back), &back_len));
    cipher[BLOB_HEADER_LEN] ^= 0x01;
    cipher[0] ^= 0x01;
    TEST_ASSERT_FALSE(blob_decrypt(key, cipher, cipher_len, back, sizeof(back), &back_len));
    cipher[0] ^= 0x01;
    cipher[BLOB_MAGIC_LEN] ^= 0x01;
    TEST_ASSERT_FALSE(blob_decrypt(key, cipher, cipher_len, back, sizeof(back), &back_len));
    cipher[BLOB_MAGIC_LEN] ^= 0x01;
    cipher[cipher_len - 1] ^= 0x01;
    TEST_ASSERT_FALSE(blob_decrypt(key, cipher, cipher_len, back, sizeof(back), &back_len));
    explicit_bzero(key, sizeof(key));
    explicit_bzero(back, sizeof(back));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_encrypt_round_trip);
    RUN_TEST(test_blob_encrypt_rejects_bad_arguments);
    RUN_TEST(test_blob_decrypt_rejects_tampering);
    return UNITY_END();
}
