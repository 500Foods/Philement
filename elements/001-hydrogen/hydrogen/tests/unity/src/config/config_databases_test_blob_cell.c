/*
 * Unity Test File: BlobCell configuration
 *
 * BlobCell is the session-object key. BlobCellQuotaQueryRef is optional.
 * Neither key is defaulted. 190 is Release Cell Lock and is not implied.
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <src/config/config_databases.h>

#include <string.h>

#include "mock_logging.h"

static char g_conn_name[] = "TestDB";

static json_t *claims_with(const char *name, const char *path);
static void expect_fail(json_t *obj, const char *detail);
static void test_blob_cell_config_stores_key_and_quota(void);
static void test_blob_cell_config_rejects_identifier(void);
static void test_blob_cell_config_requires_claim_params(void);
static void test_blob_cell_config_rejects_quota(void);
static void test_blob_cell_config_absent_and_dump(void);

void setUp(void) {
    mock_logging_reset_all();
}

void tearDown(void) {
}

static json_t *claims_with(const char *name, const char *path) {
    json_t *obj = json_object();
    json_t *claims = json_object();

    json_object_set_new(claims, name, json_string(path));
    json_object_set_new(obj, "ClaimParams", claims);
    return obj;
}

static void expect_fail(json_t *obj, const char *detail) {
    DatabaseConnection conn;
    bool ok;
    bool saw;
    bool cleared;

    mock_logging_reset_all();
    memset(&conn, 0, sizeof(conn));
    conn.connection_name = g_conn_name;
    ok = load_database_claim_config(obj, &conn);
    saw = mock_logging_message_contains(detail);
    cleared = conn.blob_cell == NULL && conn.blob_cell_quota_query_ref == 0;
    cleanup_database_claim_config(&conn);
    json_decref(obj);
    TEST_ASSERT_FALSE(ok);
    TEST_ASSERT_TRUE(saw);
    TEST_ASSERT_TRUE(cleared);
}

static void test_blob_cell_config_stores_key_and_quota(void) {
    DatabaseConnection conn;
    json_t *obj = claims_with("TREE_ID", "session.tree_id");
    char long_name[65];
    size_t i;

    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(192));
    memset(&conn, 0, sizeof(conn));
    conn.connection_name = g_conn_name;
    TEST_ASSERT_TRUE(load_database_claim_config(obj, &conn));
    TEST_ASSERT_EQUAL_STRING("tree_id", conn.blob_cell);
    TEST_ASSERT_EQUAL_INT(192, conn.blob_cell_quota_query_ref);
    TEST_ASSERT_EQUAL_INT(SESSION_CLAIMS_QUERY_REF_DEFAULT, conn.session_claims_query_ref);
    TEST_ASSERT_EQUAL_INT(1, conn.claim_param_count);
    cleanup_database_claim_config(&conn);
    json_decref(obj);
    TEST_ASSERT_NULL(conn.blob_cell);
    TEST_ASSERT_EQUAL_INT(0, conn.blob_cell_quota_query_ref);

    obj = claims_with("ACCOUNT_ID", "user_id");
    json_object_set_new(obj, "BlobCell", json_string("_tree"));
    memset(&conn, 0, sizeof(conn));
    conn.connection_name = g_conn_name;
    TEST_ASSERT_TRUE(load_database_claim_config(obj, &conn));
    TEST_ASSERT_EQUAL_STRING("_tree", conn.blob_cell);
    TEST_ASSERT_EQUAL_INT(0, conn.blob_cell_quota_query_ref);
    TEST_ASSERT_EQUAL_INT(0, conn.session_claims_query_ref);
    cleanup_database_claim_config(&conn);
    json_decref(obj);

    long_name[0] = 'A';
    for (i = 1; i < 64; i++) {
        long_name[i] = 'b';
    }
    long_name[64] = '\0';
    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string(long_name));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(999999));
    memset(&conn, 0, sizeof(conn));
    conn.connection_name = g_conn_name;
    TEST_ASSERT_TRUE(load_database_claim_config(obj, &conn));
    TEST_ASSERT_EQUAL_STRING(long_name, conn.blob_cell);
    TEST_ASSERT_EQUAL_INT(999999, conn.blob_cell_quota_query_ref);
    cleanup_database_claim_config(&conn);
    json_decref(obj);
}

static void test_blob_cell_config_rejects_identifier(void) {
    json_t *obj;
    char too_long[66];
    size_t i;

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("session.tree_id"));
    expect_fail(obj, "BlobCell must be an identifier");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string(""));
    expect_fail(obj, "BlobCell must be an identifier");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("1tree"));
    expect_fail(obj, "BlobCell must be an identifier");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree-id"));
    expect_fail(obj, "BlobCell must be an identifier");

    too_long[0] = 'A';
    for (i = 1; i < 65; i++) {
        too_long[i] = 'b';
    }
    too_long[65] = '\0';
    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string(too_long));
    expect_fail(obj, "BlobCell must be an identifier");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_integer(1));
    expect_fail(obj, "BlobCell must be a string");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_null());
    expect_fail(obj, "BlobCell must be a string");
}

static void test_blob_cell_config_requires_claim_params(void) {
    json_t *obj = json_object();

    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    expect_fail(obj, "BlobCell requires ClaimParams");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(192));
    expect_fail(obj, "BlobCellQuotaQueryRef requires BlobCell");

    obj = json_object();
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(192));
    expect_fail(obj, "BlobCellQuotaQueryRef requires BlobCell");
}

static void test_blob_cell_config_rejects_quota(void) {
    json_t *obj;

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(0));
    expect_fail(obj, "BlobCellQuotaQueryRef must be a positive integer");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(-1));
    expect_fail(obj, "BlobCellQuotaQueryRef must be a positive integer");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(1000000));
    expect_fail(obj, "BlobCellQuotaQueryRef must be a positive integer");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_string("192"));
    expect_fail(obj, "BlobCellQuotaQueryRef must be a JSON integer");

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_real(192.0));
    expect_fail(obj, "BlobCellQuotaQueryRef must be a JSON integer");
}

static void test_blob_cell_config_absent_and_dump(void) {
    DatabaseConnection conn;
    json_t *obj = claims_with("TREE_ID", "session.tree_id");
    bool saw_off;
    bool saw_name;
    bool saw_unused;
    bool saw_quota;

    memset(&conn, 0, sizeof(conn));
    conn.connection_name = g_conn_name;
    TEST_ASSERT_TRUE(load_database_claim_config(obj, &conn));
    TEST_ASSERT_NULL(conn.blob_cell);
    TEST_ASSERT_EQUAL_INT(0, conn.blob_cell_quota_query_ref);
    mock_logging_reset_all();
    dump_database_claim_config(&conn);
    saw_off = mock_logging_message_contains("BlobCell: off");
    cleanup_database_claim_config(&conn);
    json_decref(obj);
    TEST_ASSERT_TRUE(saw_off);

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    memset(&conn, 0, sizeof(conn));
    conn.connection_name = g_conn_name;
    TEST_ASSERT_TRUE(load_database_claim_config(obj, &conn));
    mock_logging_reset_all();
    dump_database_claim_config(&conn);
    saw_name = mock_logging_message_contains("BlobCell: tree_id");
    saw_unused = mock_logging_message_contains("BlobCellQuotaQueryRef: (not used)");
    cleanup_database_claim_config(&conn);
    json_decref(obj);
    TEST_ASSERT_TRUE(saw_name);
    TEST_ASSERT_TRUE(saw_unused);

    obj = claims_with("TREE_ID", "session.tree_id");
    json_object_set_new(obj, "BlobCell", json_string("tree_id"));
    json_object_set_new(obj, "BlobCellQuotaQueryRef", json_integer(192));
    memset(&conn, 0, sizeof(conn));
    conn.connection_name = g_conn_name;
    TEST_ASSERT_TRUE(load_database_claim_config(obj, &conn));
    mock_logging_reset_all();
    dump_database_claim_config(&conn);
    saw_quota = mock_logging_message_contains("BlobCellQuotaQueryRef: 192");
    cleanup_database_claim_config(&conn);
    json_decref(obj);
    TEST_ASSERT_TRUE(saw_quota);

    memset(&conn, 0, sizeof(conn));
    TEST_ASSERT_FALSE(load_database_claim_config(NULL, NULL));
    TEST_ASSERT_TRUE(load_database_claim_config(NULL, &conn));
    obj = json_array();
    TEST_ASSERT_TRUE(load_database_claim_config(obj, &conn));
    TEST_ASSERT_NULL(conn.blob_cell);
    json_decref(obj);
    dump_database_claim_config(NULL);
    cleanup_database_claim_config(NULL);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_blob_cell_config_stores_key_and_quota);
    RUN_TEST(test_blob_cell_config_rejects_identifier);
    RUN_TEST(test_blob_cell_config_requires_claim_params);
    RUN_TEST(test_blob_cell_config_rejects_quota);
    RUN_TEST(test_blob_cell_config_absent_and_dump);
    return UNITY_END();
}
