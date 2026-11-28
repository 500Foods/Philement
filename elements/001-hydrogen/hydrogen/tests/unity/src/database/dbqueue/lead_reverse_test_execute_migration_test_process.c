/*
 * Unity Test File: lead_reverse_test_execute_migration_test_process
 * This file contains unit tests for database_queue_lead_execute_migration_test_process function
 * Testing the complete TestMigration workflow and error conditions
 */

// Define mocks BEFORE any includes
#define USE_MOCK_SYSTEM
#define USE_MOCK_DATABASE_ENGINE

// Mock headers
#include <tests/unity/mocks/mock_system.h>
#include <tests/unity/mocks/mock_database_engine.h>

// Project includes
#include <src/hydrogen.h>
#include <unity.h>

// Include necessary headers for the module being tested
#include <src/database/database.h>
#include <src/database/database_cache.h>
#include <src/database/migration/migration.h>

// Forward declarations for functions being tested
bool database_queue_lead_execute_migration_test_process(DatabaseQueue* lead_queue, const char* dqm_label);
long long database_queue_find_next_reverse_migration_to_apply(DatabaseQueue* lead_queue);
bool database_queue_apply_single_reverse_migration(DatabaseQueue* lead_queue, long long migration_id, const char* dqm_label);
void database_queue_execute_bootstrap_query(DatabaseQueue* db_queue);

// Test function prototypes
void test_execute_migration_test_process_no_applied_migrations(void);
void test_execute_migration_test_process_no_reverse_migration_found(void);
void test_execute_migration_test_process_apply_reverse_migration_failure(void);
void test_execute_migration_test_process_advances_in_memory(void);
void test_execute_migration_test_process_multiple_reversals_success(void);
void test_execute_migration_test_process_apply_reaches_zero(void);
void test_execute_migration_test_process_memory_failure(void);
void test_execute_migration_test_process_skips_applied_gap(void);

// Helper function to create a mock lead queue for testing
static DatabaseQueue* create_mock_lead_queue(const char* db_name) {
    DatabaseQueue* queue = calloc(1, sizeof(DatabaseQueue));
    if (!queue) return NULL;

    queue->database_name = strdup(db_name);
    queue->is_lead_queue = true;
    queue->queue_type = strdup("Lead");
    queue->latest_applied_migration = 0;
    queue->query_cache = NULL;
    queue->persistent_connection = NULL;

    return queue;
}

// Helper function to create a mock database handle
static DatabaseHandle* create_mock_database_handle(void) {
    DatabaseHandle* handle = calloc(1, sizeof(DatabaseHandle));
    if (!handle) return NULL;
    
    handle->status = DB_CONNECTION_CONNECTED;
    handle->engine_type = DB_ENGINE_POSTGRESQL;
    
    return handle;
}

// Helper function to destroy mock queue
static void destroy_mock_lead_queue(DatabaseQueue* queue) {
    if (!queue) return;

    free(queue->database_name);
    free(queue->queue_type);
    if (queue->query_cache) {
        query_cache_destroy(queue->query_cache, "testdb");
    }
    if (queue->persistent_connection) {
        free(queue->persistent_connection);
    }
    free(queue);
}

void setUp(void) {
    mock_system_reset_all();
    mock_database_engine_reset_all();
}

void tearDown(void) {
    // Clean up mocks
    mock_system_reset_all();
    mock_database_engine_reset_all();
}

// Test: No applied migrations to reverse (APPLY <= 0)
void test_execute_migration_test_process_no_applied_migrations(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    TEST_ASSERT_NOT_NULL(queue);
    
    // Set APPLY to 0 - no migrations to reverse
    queue->latest_applied_migration = 0;
    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();
    
    bool result = database_queue_lead_execute_migration_test_process(queue, "TEST");
    TEST_ASSERT_TRUE(result);  // Success - nothing to reverse
    
    destroy_mock_lead_queue(queue);
}

// Test: No reverse migration found for current APPLY value
void test_execute_migration_test_process_no_reverse_migration_found(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    TEST_ASSERT_NOT_NULL(queue);
    
    // Set APPLY to 5, but don't add any reverse migrations to cache
    queue->latest_applied_migration = 5;
    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();
    
    // No reverse migration entry in cache for ref=5, type=1001
    // So find_next_reverse_migration_to_apply will return 0
    
    bool result = database_queue_lead_execute_migration_test_process(queue, "TEST");
    TEST_ASSERT_TRUE(result);  // Success - gracefully handled
    
    destroy_mock_lead_queue(queue);
}

// Test: Failed to apply reverse migration
void test_execute_migration_test_process_apply_reverse_migration_failure(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    TEST_ASSERT_NOT_NULL(queue);
    
    // Set APPLY to 1 and create a reverse migration entry
    queue->latest_applied_migration = 1;
    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();
    
    // Add reverse migration to cache
    QueryCacheEntry* entry = query_cache_entry_create(
        1, 1001, "SELECT 1;", "Test reverse migration", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry, "testdb");
    
    // Make the reverse migration application fail
    mock_database_engine_set_begin_result(false);
    
    bool result = database_queue_lead_execute_migration_test_process(queue, "TEST");
    TEST_ASSERT_FALSE(result);  // Failure - couldn't apply reverse migration
    
    destroy_mock_lead_queue(queue);
}

// Test: a successful reverse advances the in-memory APPLY cursor
void test_execute_migration_test_process_advances_in_memory(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    TEST_ASSERT_NOT_NULL(queue);
    
    // Set initial APPLY value
    queue->latest_applied_migration = 5;
    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();
    
    QueryCacheEntry* entry = query_cache_entry_create(
        5, 1001, "SELECT 1;", "Test reverse migration", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry, "testdb");
    entry = query_cache_entry_create(
        5, 1003, "SELECT 1;", "Applied 5", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry, "testdb");

    mock_database_engine_set_begin_result(true);
    mock_database_engine_set_execute_result(true);
    mock_database_engine_set_commit_result(true);

    bool result = database_queue_lead_execute_migration_test_process(queue, "TEST");
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_EQUAL(0, queue->latest_applied_migration);
    
    destroy_mock_lead_queue(queue);
}

// Test: Successful reverse of multiple migrations
void test_execute_migration_test_process_multiple_reversals_success(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    TEST_ASSERT_NOT_NULL(queue);
    
    // Set initial APPLY value to 3
    queue->latest_applied_migration = 3;
    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();
    
    // Add reverse migrations for 3, 2, 1
    QueryCacheEntry* entry3 = query_cache_entry_create(
        3, 1001, "SELECT 3;", "Reverse migration 3", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry3, "testdb");
    
    QueryCacheEntry* entry2 = query_cache_entry_create(
        2, 1001, "SELECT 2;", "Reverse migration 2", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry2, "testdb");
    
    QueryCacheEntry* entry1 = query_cache_entry_create(
        1, 1001, "SELECT 1;", "Reverse migration 1", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry1, "testdb");

    QueryCacheEntry* loaded3 = query_cache_entry_create(
        3, 1000, "SELECT 3;", "Forward 3", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, loaded3, "testdb");
    QueryCacheEntry* loaded2 = query_cache_entry_create(
        2, 1000, "SELECT 2;", "Forward 2", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, loaded2, "testdb");
    QueryCacheEntry* loaded1 = query_cache_entry_create(
        1, 1000, "SELECT 1;", "Forward 1", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, loaded1, "testdb");
    QueryCacheEntry* applied3 = query_cache_entry_create(
        3, 1003, "SELECT 3;", "Applied 3", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, applied3, "testdb");
    QueryCacheEntry* applied2 = query_cache_entry_create(
        2, 1003, "SELECT 2;", "Applied 2", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, applied2, "testdb");
    QueryCacheEntry* applied1 = query_cache_entry_create(
        1, 1003, "SELECT 1;", "Applied 1", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, applied1, "testdb");
    
    // Make all operations succeed
    mock_database_engine_set_begin_result(true);
    mock_database_engine_set_execute_result(true);
    mock_database_engine_set_commit_result(true);
    
    bool result = database_queue_lead_execute_migration_test_process(queue, "TEST");
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_EQUAL(0, queue->latest_applied_migration);
    
    destroy_mock_lead_queue(queue);
}

// Test: Edge case - APPLY exactly at 0 after one reversal
void test_execute_migration_test_process_apply_reaches_zero(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    TEST_ASSERT_NOT_NULL(queue);
    
    // Set APPLY to 1 - after reversal should go to 0
    queue->latest_applied_migration = 1;
    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();
    
    // Add reverse migration for ref=1
    QueryCacheEntry* entry = query_cache_entry_create(
        1, 1001, "SELECT 1;", "Last reverse migration", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry, "testdb");
    entry = query_cache_entry_create(
        1, 1003, "SELECT 1;", "Applied 1", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry, "testdb");
    
    // Make operations succeed
    mock_database_engine_set_begin_result(true);
    mock_database_engine_set_execute_result(true);
    mock_database_engine_set_commit_result(true);
    
    bool result = database_queue_lead_execute_migration_test_process(queue, "TEST");
    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_EQUAL(0, queue->latest_applied_migration);
    
    destroy_mock_lead_queue(queue);
}

// Test: a gap in applied refs (1364 then 1343, nothing at 1363) must not stop reverse.
// Seed type=1003 rows the way a post-APPLY bootstrap would, including a second band
// so finishing 1343 jumps APPLY correctly after the acuranzo band is empty.
void test_execute_migration_test_process_skips_applied_gap(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    QueryCacheEntry* entry;
    TEST_ASSERT_NOT_NULL(queue);

    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();
    queue->migration_ranges[0].band = 1;
    queue->migration_ranges[0].applied = 1364;
    queue->migration_ranges[0].loaded = 1364;
    queue->migration_ranges[1].band = 2;
    queue->migration_ranges[1].applied = 2069;
    queue->migration_ranges[1].loaded = 2069;
    queue->migration_range_count = 2;
    queue->latest_applied_migration = 2069;

    entry = query_cache_entry_create(1364, 1000, "SELECT 1364;", "Forward 1364", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(1343, 1000, "SELECT 1343;", "Forward 1343", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(2069, 1000, "SELECT 2069;", "Forward 2069", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(1364, 1001, "SELECT 1364;", "Reverse 1364", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(1343, 1001, "SELECT 1343;", "Reverse 1343", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(2069, 1001, "SELECT 2069;", "Reverse 2069", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(1364, 1003, "SELECT 1364;", "Applied 1364", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(1343, 1003, "SELECT 1343;", "Applied 1343", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));
    entry = query_cache_entry_create(2069, 1003, "SELECT 2069;", "Applied 2069", "slow", 30, "testdb");
    TEST_ASSERT_TRUE(query_cache_add_entry(queue->query_cache, entry, "testdb"));

    mock_database_engine_set_begin_result(true);
    mock_database_engine_set_execute_result(true);
    mock_database_engine_set_commit_result(true);

    TEST_ASSERT_TRUE(database_queue_lead_execute_migration_test_process(queue, "TEST"));
    TEST_ASSERT_EQUAL(0, queue->latest_applied_migration);
    TEST_ASSERT_EQUAL(0, queue->migration_ranges[0].applied);
    TEST_ASSERT_EQUAL(0, queue->migration_ranges[1].applied);

    destroy_mock_lead_queue(queue);
}

// Test: Memory allocation failure while duplicating reverse-migration SQL
void test_execute_migration_test_process_memory_failure(void) {
    DatabaseQueue* queue = create_mock_lead_queue("testdb");
    TEST_ASSERT_NOT_NULL(queue);

    queue->latest_applied_migration = 1;
    queue->query_cache = query_cache_create("testdb");
    queue->persistent_connection = create_mock_database_handle();

    QueryCacheEntry* entry = query_cache_entry_create(
        1, 1001, "SELECT 1;", "Test reverse migration", "slow", 30, "testdb");
    query_cache_add_entry(queue->query_cache, entry, "testdb");

    // Fail the first alloc in apply_single_reverse_migration, which is the
    // strdup of the SQL template. The full TEST loop would spend that first
    // alloc on a DQM label and then succeed, so call the apply helper directly.
    mock_system_set_malloc_failure(1);

    bool result = database_queue_apply_single_reverse_migration(queue, 1, "TEST");
    TEST_ASSERT_FALSE(result);

    destroy_mock_lead_queue(queue);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_execute_migration_test_process_no_applied_migrations);
    RUN_TEST(test_execute_migration_test_process_no_reverse_migration_found);
    RUN_TEST(test_execute_migration_test_process_apply_reverse_migration_failure);
    RUN_TEST(test_execute_migration_test_process_advances_in_memory);
    RUN_TEST(test_execute_migration_test_process_multiple_reversals_success);
    RUN_TEST(test_execute_migration_test_process_apply_reaches_zero);
    RUN_TEST(test_execute_migration_test_process_skips_applied_gap);
    RUN_TEST(test_execute_migration_test_process_memory_failure);

    return UNITY_END();
}