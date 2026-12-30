/*
 * Unity Test File: blob cell tokens
 *
 * Cell 0 keeps today's signed text. A positive cell binds the database
 * and the cell, so a token from one cell does not verify in another.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/api/blob/blob_api.h>
#include <src/blob/blob.h>

#include <stdio.h>
#include <string.h>

static const unsigned char k_body[] = { 'c', 'e', 'l', 'l', '-', 't', 'o', 'k' };
static char g_secret[] = "blob-test-secret";
static char g_store[] = "mail";
static char g_db[] = "acuranzo";
static char g_id[BLOB_ID_TEXT_LEN + 1];

static void test_cell_zero_matches_legacy(void);
static void test_cell_token_is_bound(void);

void setUp(void) {
    memset(g_id, 0, sizeof(g_id));
    TEST_ASSERT_TRUE(blob_plaintext_id(k_body, sizeof(k_body), g_id, sizeof(g_id)));
}

void tearDown(void) {
}

static void test_cell_zero_matches_legacy(void) {
    char legacy[256];
    char cell_text[256];
    char signed_legacy[BLOB_API_TOKEN_MAX];
    char signed_cell[BLOB_API_TOKEN_MAX];
    time_t exp = 1700000900;

    TEST_ASSERT_TRUE(blob_api_canonical(g_store, g_id, 8, exp, legacy, sizeof(legacy)));
    TEST_ASSERT_TRUE(blob_api_canonical_for(g_db, 0, g_store, g_id, 8, exp,
                                            cell_text, sizeof(cell_text)));
    TEST_ASSERT_EQUAL_STRING(legacy, cell_text);
    TEST_ASSERT_TRUE(blob_api_token_sign(g_secret, g_store, g_id, 8, exp,
                                         signed_legacy, sizeof(signed_legacy)));
    TEST_ASSERT_TRUE(blob_api_token_sign_for(g_db, 0, g_secret, g_store, g_id, 8, exp,
                                             signed_cell, sizeof(signed_cell)));
    TEST_ASSERT_EQUAL_STRING(signed_legacy, signed_cell);
    TEST_ASSERT_TRUE(blob_api_token_accept(g_secret, g_store, g_id, 8,
                                           signed_legacy, exp - 1));
    TEST_ASSERT_FALSE(blob_api_canonical_for(NULL, 1, g_store, g_id, 8, exp,
                                             cell_text, sizeof(cell_text)));
    TEST_ASSERT_FALSE(blob_api_canonical_for(g_db, -1, g_store, g_id, 8, exp,
                                             cell_text, sizeof(cell_text)));
}

static void test_cell_token_is_bound(void) {
    char message[256];
    char expect[256];
    char token[BLOB_API_TOKEN_MAX];
    char legacy[BLOB_API_TOKEN_MAX];
    time_t exp = 1700000900;
    int wrote;

    wrote = snprintf(expect, sizeof(expect), "%s\n%d\n%s\n%s\n%d\n%lld",
                     g_db, 1, g_store, g_id, 8, (long long)exp);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(expect));
    TEST_ASSERT_TRUE(blob_api_canonical_for(g_db, 1, g_store, g_id, 8, exp,
                                            message, sizeof(message)));
    TEST_ASSERT_EQUAL_STRING(expect, message);
    TEST_ASSERT_TRUE(blob_api_token_sign_for(g_db, 1, g_secret, g_store, g_id, 8, exp,
                                             token, sizeof(token)));
    TEST_ASSERT_TRUE(blob_api_token_accept_for(g_db, 1, g_secret, g_store, g_id, 8,
                                               token, exp - 1));
    TEST_ASSERT_FALSE(blob_api_token_accept_for(g_db, 2, g_secret, g_store, g_id, 8,
                                                token, exp - 1));
    TEST_ASSERT_FALSE(blob_api_token_accept_for("other", 1, g_secret, g_store, g_id, 8,
                                                token, exp - 1));
    TEST_ASSERT_FALSE(blob_api_token_accept(g_secret, g_store, g_id, 8, token, exp - 1));
    TEST_ASSERT_TRUE(blob_api_token_sign(g_secret, g_store, g_id, 8, exp,
                                         legacy, sizeof(legacy)));
    TEST_ASSERT_FALSE(blob_api_token_accept_for(g_db, 1, g_secret, g_store, g_id, 8,
                                                legacy, exp - 1));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_cell_zero_matches_legacy);
    RUN_TEST(test_cell_token_is_bound);
    return UNITY_END();
}
