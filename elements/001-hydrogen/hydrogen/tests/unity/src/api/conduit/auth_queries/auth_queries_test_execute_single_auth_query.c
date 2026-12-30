/*
 * Unity Test File: Auth Queries Execute Single Query
 * This file contains unit tests for the execute_single_auth_query function
 * in src/api/conduit/auth_queries/auth_queries.c
 *
 * Tests single query execution logic for authenticated queries.
 *
 * CHANGELOG:
 * 2026-02-18: Initial creation of unit tests for execute_single_auth_query
 *
 * TEST_VERSION: 1.0.0
 */

// Project includes
#include <src/hydrogen.h>
#include <unity.h>

// Enable mocks for external dependencies
#define USE_MOCK_LIBMICROHTTPD
#include <unity/mocks/mock_libmicrohttpd.h>

// Include source headers
#include <src/api/conduit/queries/queries.h>
#include <src/api/conduit/auth_queries/auth_queries.h>
#include <src/database/database_pending.h>
#include <unity/mocks/mock_dbqueue.h>
#include <unity/mocks/mock_generate_query_id.h>
#include <unity/mocks/mock_prepare_and_submit_query.h>

#include <pthread.h>
#include <time.h>

extern DatabaseQueueManager *global_queue_manager;

/* database_pending.c is built with USE_MOCK_SYSTEM, so gettimeofday stays at
 * the epoch unless a test sets it. pending_result_wait treats that as already
 * timed out. */
void mock_system_set_gettimeofday_time(time_t sec, suseconds_t usec);

// Function prototypes for test functions
void test_execute_single_auth_query_null_database(void);
void test_execute_single_auth_query_null_query_obj(void);
void test_execute_single_auth_query_missing_query_ref(void);
void test_execute_single_auth_query_invalid_query_ref_type(void);
void test_execute_single_auth_query_with_params(void);
void test_execute_single_auth_query_unused_claim_param_succeeds(void);
void test_execute_single_auth_query_unused_other_param_succeeds(void);
void test_execute_single_auth_query_missing_sql_param_fails(void);

static QueryCacheEntry mock_cache_entry;
static QueryTableCache mock_query_cache;
static DatabaseQueue mock_db_queue;
static DatabaseQueue *mock_db_queue_ptr;
static DatabaseQueueManager mock_queue_manager;
static DatabaseQueueManager *saved_global_queue_manager;
static void *watch_signal(void *arg) {
    int i;

    (void)arg;
    for (i = 0; i < 2000; i++) {
        PendingResultManager *manager = get_pending_result_manager();
        PendingQueryResult *pending = NULL;
        char *query_id = NULL;
        struct timespec delay = {0, 2000000};

        if (manager && manager->count > 0 && manager->results) {
            pending = manager->results[manager->count - 1];
            if (pending && pending->query_id && !pending->completed) {
                query_id = strdup(pending->query_id);
            }
        }
        if (query_id) {
            QueryResult *ready = calloc(1, sizeof(*ready));

            if (ready) {
                ready->success = true;
                ready->row_count = 1;
                ready->data_json = strdup("[{\"ok\":1}]");
                if (pending_result_signal_ready(manager, query_id, ready, NULL)) {
                    free(query_id);
                    return NULL;
                }
                free(ready->data_json);
                free(ready);
            }
            free(query_id);
        }
        nanosleep(&delay, NULL);
    }
    return NULL;
}

static void setup_auth_db(const char *sql) {
    memset(&mock_cache_entry, 0, sizeof(mock_cache_entry));
    mock_cache_entry.query_ref = 30;
    mock_cache_entry.query_type = 10;
    mock_cache_entry.sql_template = (char *)sql;
    mock_cache_entry.queue_type = (char *)"fast";
    mock_cache_entry.timeout_seconds = 3;
    mock_cache_entry.description = (char *)"pat bind";

    memset(&mock_query_cache, 0, sizeof(mock_query_cache));
    memset(&mock_db_queue, 0, sizeof(mock_db_queue));
    mock_db_queue.database_name = (char *)"testdb";
    mock_db_queue.queue_type = (char *)"fast";
    mock_db_queue.engine_type = DB_ENGINE_POSTGRESQL;
    mock_db_queue.query_cache = &mock_query_cache;

    mock_db_queue_ptr = &mock_db_queue;
    memset(&mock_queue_manager, 0, sizeof(mock_queue_manager));
    mock_queue_manager.database_count = 1;
    mock_queue_manager.max_databases = 1;
    mock_queue_manager.databases = &mock_db_queue_ptr;
    global_queue_manager = &mock_queue_manager;

    mock_dbqueue_reset_all();
    mock_dbqueue_set_get_database_result(&mock_db_queue);
    mock_dbqueue_set_query_cache_lookup_result(&mock_cache_entry);
    mock_generate_query_id_reset();
    mock_generate_query_id_set_result("pat-bind-q");
    mock_prepare_and_submit_query_set_result(true);
    mock_system_set_gettimeofday_time(time(NULL), 0);
}

static json_t *auth_query_obj(json_t *params) {
    json_t *query_obj = json_object();

    json_object_set_new(query_obj, "query_ref", json_integer(30));
    if (params) {
        json_object_set_new(query_obj, "params", params);
    }
    return query_obj;
}

static json_t *integer_params(const char *name, int value, const char *extra, int extra_value) {
    json_t *params = json_object();
    json_t *integers = json_object();

    if (name) {
        json_object_set_new(integers, name, json_integer(value));
    }
    if (extra) {
        json_object_set_new(integers, extra, json_integer(extra_value));
    }
    json_object_set_new(params, "INTEGER", integers);
    return params;
}

// Test fixtures
void setUp(void) {
    mock_mhd_reset_all();
    mock_dbqueue_reset_all();
    mock_generate_query_id_reset();
    mock_prepare_and_submit_query_reset();
    saved_global_queue_manager = global_queue_manager;
    global_queue_manager = NULL;
}

void tearDown(void) {
    global_queue_manager = saved_global_queue_manager;
    mock_mhd_reset_all();
    mock_dbqueue_reset_all();
    mock_generate_query_id_reset();
    mock_prepare_and_submit_query_reset();
}

// Test execute_single_auth_query with NULL database
void test_execute_single_auth_query_null_database(void) {
    json_t *query_obj = json_object();
    json_object_set_new(query_obj, "query_ref", json_integer(1));

    json_t *result = execute_single_auth_query(NULL, query_obj);

    TEST_ASSERT_NOT_NULL(result);
    TEST_ASSERT_FALSE(json_is_true(json_object_get(result, "success")));
    
    json_t *error = json_object_get(result, "error");
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_TRUE(json_is_string(error));

    json_decref(result);
    json_decref(query_obj);
}

// Test execute_single_auth_query with NULL query object
void test_execute_single_auth_query_null_query_obj(void) {
    json_t *result = execute_single_auth_query("testdb", NULL);

    TEST_ASSERT_NOT_NULL(result);
    TEST_ASSERT_FALSE(json_is_true(json_object_get(result, "success")));
    
    json_t *error = json_object_get(result, "error");
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_TRUE(json_is_string(error));

    json_decref(result);
}

// Test execute_single_auth_query with missing query_ref
void test_execute_single_auth_query_missing_query_ref(void) {
    json_t *query_obj = json_object();
    // Don't add query_ref field
    json_object_set_new(query_obj, "some_field", json_integer(123));

    json_t *result = execute_single_auth_query("testdb", query_obj);

    TEST_ASSERT_NOT_NULL(result);
    TEST_ASSERT_FALSE(json_is_true(json_object_get(result, "success")));
    
    json_t *error = json_object_get(result, "error");
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_TRUE(json_is_string(error));

    json_decref(result);
    json_decref(query_obj);
}

// Test execute_single_auth_query with invalid query_ref type
void test_execute_single_auth_query_invalid_query_ref_type(void) {
    json_t *query_obj = json_object();
    // query_ref should be integer, not string
    json_object_set_new(query_obj, "query_ref", json_string("not_a_number"));

    json_t *result = execute_single_auth_query("testdb", query_obj);

    TEST_ASSERT_NOT_NULL(result);
    TEST_ASSERT_FALSE(json_is_true(json_object_get(result, "success")));
    
    json_t *error = json_object_get(result, "error");
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_TRUE(json_is_string(error));

    json_decref(result);
    json_decref(query_obj);
}

// Test execute_single_auth_query with params field
void test_execute_single_auth_query_with_params(void) {
    json_t *query_obj = json_object();
    json_object_set_new(query_obj, "query_ref", json_integer(1));
    
    json_t *params = json_object();
    json_t *int_params = json_object();
    json_object_set_new(int_params, "id", json_integer(123));
    json_object_set_new(params, "INTEGER", int_params);
    json_object_set_new(query_obj, "params", params);

    json_t *result = execute_single_auth_query("testdb", query_obj);

    // Query will fail because database is not configured, but function should handle it gracefully
    TEST_ASSERT_NOT_NULL(result);
    
    json_decref(result);
    json_decref(query_obj);
}

static void assert_unused_success(const char *sql, json_t *params, const char *unused_name) {
    pthread_t watcher;
    json_t *query_obj;
    json_t *result;
    json_t *message;
    int started;

    setup_auth_db(sql);
    started = pthread_create(&watcher, NULL, watch_signal, NULL);
    TEST_ASSERT_EQUAL_INT(0, started);
    query_obj = auth_query_obj(params);
    result = execute_single_auth_query("testdb", query_obj);
    pthread_join(watcher, NULL);

    TEST_ASSERT_NOT_NULL(result);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(result, "success")));
    TEST_ASSERT_NOT_NULL(json_object_get(result, "rows"));
    message = json_object_get(result, "message");
    TEST_ASSERT_NOT_NULL(message);
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(message), "Unused Parameters"));
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(message), unused_name));
    json_decref(result);
    json_decref(query_obj);
}

void test_execute_single_auth_query_unused_claim_param_succeeds(void) {
    json_t *params = integer_params("TREE_ID", 1, "PERSON_ID", 2);
    json_t *integers = json_object_get(params, "INTEGER");

    json_object_set_new(integers, "ACCOUNT_ID", json_integer(9));
    assert_unused_success(
        "SELECT * FROM t WHERE tree = :TREE_ID AND person = :PERSON_ID",
        params,
        "ACCOUNT_ID");
}

void test_execute_single_auth_query_unused_other_param_succeeds(void) {
    assert_unused_success(
        "SELECT * FROM t WHERE person = :PERSON_ID",
        integer_params("PERSON_ID", 2, "EXTRA_ID", 3),
        "EXTRA_ID");
}

void test_execute_single_auth_query_missing_sql_param_fails(void) {
    json_t *query_obj;
    json_t *result;
    const char *message;

    setup_auth_db("SELECT * FROM t WHERE tree = :TREE_ID");
    query_obj = auth_query_obj(integer_params("ACCOUNT_ID", 9, NULL, 0));
    result = execute_single_auth_query("testdb", query_obj);
    TEST_ASSERT_NOT_NULL(result);
    TEST_ASSERT_FALSE(json_is_true(json_object_get(result, "success")));
    TEST_ASSERT_EQUAL_STRING("Parameter processing failed",
                             json_string_value(json_object_get(result, "error")));
    message = json_string_value(json_object_get(result, "message"));
    TEST_ASSERT_NOT_NULL(message);
    TEST_ASSERT_NOT_NULL(strstr(message, "TREE_ID"));
    json_decref(result);
    json_decref(query_obj);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_execute_single_auth_query_null_database);
    RUN_TEST(test_execute_single_auth_query_null_query_obj);
    RUN_TEST(test_execute_single_auth_query_missing_query_ref);
    RUN_TEST(test_execute_single_auth_query_invalid_query_ref_type);
    RUN_TEST(test_execute_single_auth_query_with_params);
    RUN_TEST(test_execute_single_auth_query_unused_claim_param_succeeds);
    RUN_TEST(test_execute_single_auth_query_unused_other_param_succeeds);
    RUN_TEST(test_execute_single_auth_query_missing_sql_param_fails);

    return UNITY_END();
}
