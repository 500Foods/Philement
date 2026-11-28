/*
 * Hydrogen Database Subsystem Main Header
 *
 * This header provides the main interface for the Hydrogen database subsystem.
 * It implements the architecture described in DATABASE_PLAN.md.
 *
 * Phase 1 (Current): Queue-based processing with multi-queue system
 * Multi-engine interface layer: PostgreSQL, SQLite, MySQL, DB2
 * Phase 3: Query caching and bootstrap system
 * Phase 4: Acuranzo integration and testing
 */

#ifndef DATABASE_H
#define DATABASE_H

// Project includes
#include <src/hydrogen.h>

// Local includes
#include "database_types.h"
#include "dbqueue/dbqueue.h"

// Subsystem name for logging (defined in globals.h)

// Note: land_database_subsystem() is already declared in landing.h

// Forward declarations
typedef struct ConnectionConfig ConnectionConfig;
typedef struct QueryRequest QueryRequest;
typedef struct QueryResult QueryResult;
typedef struct PreparedStatement PreparedStatement;
typedef struct Transaction Transaction;
typedef struct DatabaseHandle DatabaseHandle;
typedef struct DatabaseEngineInterface DatabaseEngineInterface;

// Database connection status
typedef enum {
    DB_CONNECTION_DISCONNECTED = 0,
    DB_CONNECTION_CONNECTING,
    DB_CONNECTION_CONNECTED,
    DB_CONNECTION_ERROR,
    DB_CONNECTION_SHUTTING_DOWN
} DatabaseConnectionStatus;

// Query result status
typedef enum {
    DB_QUERY_SUCCESS = 0,
    DB_QUERY_ERROR,
    DB_QUERY_TIMEOUT,
    DB_QUERY_CANCELLED,
    DB_QUERY_CONNECTION_LOST
} DatabaseQueryStatus;

/*
 * Error class for the retry layer in database_engine_execute.
 * Engines set this on every QueryResult they return so the
 * abstraction layer can decide whether a failure is worth retrying.
 *
 * DB_ERR_NONE          - success or unset; never retry
 * DB_ERR_TRANSPORT     - network/connection error, may be transient;
 *                        retryable. Examples: connection reset, broken
 *                        pipe, server unreachable mid-query, deadlock
 *                        victim (40xxx in SQLSTATE terms).
 * DB_ERR_TIMEOUT       - query exceeded its timeout; may be transient
 *                        if the workload is bursty. Retryable.
 * DB_ERR_OTHER         - anything else (syntax error, schema mismatch,
 *                        constraint violation, auth failure, etc.).
 *                        The retry layer does NOT retry these - if we
 *                        generated the error on purpose in a test, or
 *                        if the SQL is bad, retrying just wastes time.
 */
typedef enum {
    DB_ERR_NONE = 0,
    DB_ERR_TRANSPORT,
    DB_ERR_TIMEOUT,
    DB_ERR_OTHER
} DatabaseErrorClass;

// Transaction isolation levels
typedef enum {
    DB_ISOLATION_READ_UNCOMMITTED = 0,
    DB_ISOLATION_READ_COMMITTED,
    DB_ISOLATION_REPEATABLE_READ,
    DB_ISOLATION_SERIALIZABLE
} DatabaseIsolationLevel;

// Connection configuration
struct ConnectionConfig {
    char* host;
    int port;
    char* database;
    char* username;
    char* password;
    char* connection_string;  // Alternative to individual fields
    int timeout_seconds;
    int transaction_timeout_seconds;  // BEGIN/COMMIT/ROLLBACK cap in seconds (default: 10)
    bool ssl_enabled;
    char* ssl_cert_path;
    char* ssl_key_path;
    char* ssl_ca_path;
    int prepared_statement_cache_size; // Size of prepared statement cache (default: 1000)
    char* schema;             // Optional default schema (e.g., DB2 CurrentSchema)
};

// Query request structure
struct QueryRequest {
    char* query_id;
    char* sql_template;
    char* parameters_json;
    int timeout_seconds;
    DatabaseIsolationLevel isolation_level;
    bool use_prepared_statement;
    char* prepared_statement_name;
    /*
     * Number of additional attempts the engine abstraction layer
     * will make on transport/timeout failures before giving up.
     * 0 (the default) means no retry. Each retry uses the same
     * timeout_seconds value as the initial attempt; the backoff
     * between attempts is 1s, 2s, 4s, ... (capped at 30s).
     *
     * The retry layer consults QueryResult.error_class to decide
     * whether a failure is worth retrying - syntax and constraint
     * errors are NOT retried, only DB_ERR_TRANSPORT and DB_ERR_TIMEOUT.
     */
    int max_retries;
};

// Query result structure
struct QueryResult {
    bool success;
    char* data_json;          // JSON result data
    size_t row_count;
    size_t column_count;
    char** column_names;
    char* error_message;
    time_t execution_time_ms;
    int affected_rows;
    /*
     * Coarse classification of the failure (when success is false).
     * The retry layer in database_engine_execute inspects this to
     * decide whether to retry. See DatabaseErrorClass for the full
     * taxonomy. Always DB_ERR_NONE for a successful result.
     */
    DatabaseErrorClass error_class;
};

// Prepared statement structure
struct PreparedStatement {
    char* name;
    char* sql_template;
    void* engine_specific_handle;  // Engine-specific prepared statement handle
    time_t created_at;
    volatile int usage_count;
};

// Transaction structure
struct Transaction {
    char* transaction_id;
    DatabaseIsolationLevel isolation_level;
    time_t started_at;
    bool active;
    void* engine_specific_handle;  // Engine-specific transaction handle
};

// Database connection handle structure
struct DatabaseHandle {
    DatabaseEngine engine_type;
    void* connection_handle;              // Engine-specific handle (PGconn, sqlite3, etc.)
    ConnectionConfig* config;
    char* designator;                     // DQM designator for logging (e.g., "DQM-ACZ-00-SMFC")
    DatabaseConnectionStatus status;
    time_t connected_since;
    Transaction* current_transaction;
    PreparedStatement** prepared_statements;  // Array of prepared statements
    size_t prepared_statement_count;
    uint64_t* prepared_statement_lru_counter; // LRU tracking for prepared statements
    pthread_mutex_t connection_lock;      // Thread safety for connection operations
    volatile bool in_use;                 // Connection pool management
    time_t last_health_check;
    int consecutive_failures;
};

/* Return the BEGIN/COMMIT/ROLLBACK timeout for this handle, default 10. */
int database_transaction_timeout_seconds(const DatabaseHandle* connection);

// Database engine interface structure
struct DatabaseEngineInterface {
    DatabaseEngine engine_type;
    char* name;                           // Engine identifier ("postgresql", "sqlite", etc.)

    // Core connection management
    bool (*connect)(ConnectionConfig* config, DatabaseHandle** connection, const char* designator);
    bool (*disconnect)(DatabaseHandle* connection);
    bool (*health_check)(DatabaseHandle* connection);
    bool (*reset_connection)(DatabaseHandle* connection);

    // Query execution
    bool (*execute_query)(DatabaseHandle* connection, QueryRequest* request, QueryResult** result);
    bool (*execute_prepared)(DatabaseHandle* connection, const PreparedStatement* stmt, QueryRequest* request, QueryResult** result);

    // Transaction management
    bool (*begin_transaction)(DatabaseHandle* connection, DatabaseIsolationLevel level, Transaction** transaction);
    bool (*commit_transaction)(DatabaseHandle* connection, Transaction* transaction);
    bool (*rollback_transaction)(DatabaseHandle* connection, Transaction* transaction);

    // Prepared statement management
    bool (*prepare_statement)(DatabaseHandle* connection, const char* name, const char* sql, PreparedStatement** stmt, bool add_to_cache);
    bool (*unprepare_statement)(DatabaseHandle* connection, PreparedStatement* stmt);

    // Engine-specific utilities
    char* (*get_connection_string)(const ConnectionConfig* config);
    bool (*validate_connection_string)(const char* connection_string);
    char* (*escape_string)(const DatabaseHandle* connection, const char* input);

    /*
     * Best-effort cancel of any in-flight query on this connection.
     * Called by the database watchdog from its timer thread when a
     * registered query's age exceeds its timeout. May be NULL if the
     * engine has no supported cancel mechanism.
     *
     * Implementations must be safe to call from a different thread
     * than the one running the query (the watchdog thread). The
     * intent is to give the server a chance to stop work on the
     * query so the connection is not left holding a long-running
     * server-side computation.
     *
     * For engines where no reliable cross-thread cancel exists, the
     * implementation may log that cancel is unsupported and return
     * without taking action; the watchdog will continue to log the
     * ALERT heartbeat so the hang is at least visible.
     */
    void (*cancel_inflight)(DatabaseHandle* connection);
};



// Main database subsystem structure
typedef struct {
    // Global state
    bool initialized;
    bool shutdown_requested;

    // Connection management
    DatabaseQueueManager* queue_manager;

    // Engine registry
    DatabaseEngineInterface* engines[DB_ENGINE_MAX];

    // Global statistics
    time_t start_time;
    volatile long long total_queries_processed;
    volatile long long successful_queries;
    volatile long long failed_queries;
    volatile long long timeout_queries;

    // Configuration
    int max_connections_per_database;
    int default_worker_threads;
    int query_timeout_seconds;

} DatabaseSubsystem;

// Global database subsystem instance
extern DatabaseSubsystem* database_subsystem;

/*
 * Database Subsystem Core API
 */

// Initialize the database subsystem
bool database_subsystem_init(void);

// Shut down the database subsystem
void database_subsystem_shutdown(void);

// Add a database configuration
bool database_add_database(const char* name, const char* engine, const char* connection_string);

// Remove a database
bool database_remove_database(const char* name);

// Get database statistics
void database_get_stats(char* buffer, size_t buffer_size);

// Health check for entire subsystem
bool database_health_check(void);

/*
 * Query Processing API (name-based façade over queue + pending results)
 */

// Submit a query to the database subsystem
bool database_submit_query(const char* database_name,
                          const char* query_id,
                          const char* query_template,
                          const char* parameters_json,
                          int queue_type_hint);

// Check query result status
DatabaseQueryStatus database_query_status(const char* query_id);

// Get query result JSON into caller buffer (completed pending only)
bool database_get_result(const char* query_id, char* result_buffer, size_t buffer_size);

// Cancel a running query
bool database_cancel_query(const char* query_id);

/*
 * Configuration and Maintenance API
 */

// Reload database configurations
bool database_reload_config(void);

// Test database connectivity
bool database_test_connection(const char* database_name);

// Get supported database engines
void database_get_supported_engines(char* buffer, size_t buffer_size);

/*
 * Integration points for other subsystems
 */

// For API subsystem integration (synchronous submit+wait convenience)
bool database_process_api_query(const char* database, const char* query_path,
                               const char* parameters, char* result_buffer, size_t buffer_size);

// For launch/landing subsystem integration
int launch_database_subsystem(void);     // Already in launch_database.c
// Note: land_database_subsystem() already declared in landing.h

/*
 * Utility Functions
 */

// Validate query template
bool database_validate_query(const char* query_template);

// Escape query parameters
char* database_escape_parameter(const char* parameter);

// Get query processing time
time_t database_get_query_age(const char* query_id);

// Cleanup old query results; returns number of pending entries removed
size_t database_cleanup_old_results(time_t max_age_seconds);

/*
 * Database Engine Interface Management
 */

// Initialize database engine registry
bool database_engine_init(void);

// Register a database engine
bool database_engine_register(DatabaseEngineInterface* engine);

// Get engine interface by type
DatabaseEngineInterface* database_engine_get(DatabaseEngine engine_type);
DatabaseEngineInterface* database_engine_get_with_designator(DatabaseEngine engine_type, const char* designator);

// Get engine interface by name
DatabaseEngineInterface* database_engine_get_by_name(const char* name);

// Create database connection using engine
bool database_engine_connect(DatabaseEngine engine_type, ConnectionConfig* config, DatabaseHandle** connection);
bool database_engine_connect_with_designator(DatabaseEngine engine_type, ConnectionConfig* config, DatabaseHandle** connection, const char* designator);

// Execute query using engine abstraction
bool database_engine_execute(DatabaseHandle* connection, QueryRequest* request, QueryResult** result);

// Health check using engine abstraction
bool database_engine_health_check(DatabaseHandle* connection);

// Transaction management using engine abstraction
bool database_engine_begin_transaction(DatabaseHandle* connection, DatabaseIsolationLevel level, Transaction** transaction);
bool database_engine_commit_transaction(DatabaseHandle* connection, Transaction* transaction);
bool database_engine_rollback_transaction(DatabaseHandle* connection, Transaction* transaction);

// Connection string utilities
char* database_engine_build_connection_string(DatabaseEngine engine_type, ConnectionConfig* config);
bool database_engine_validate_connection_string(DatabaseEngine engine_type, const char* connection_string);

// Cleanup functions
void database_engine_cleanup_connection(DatabaseHandle* connection);
void database_engine_cleanup_result(QueryResult* result);
void database_engine_cleanup_transaction(Transaction* transaction);
void database_engine_clear_prepared_statements(DatabaseHandle* connection);

// Prepared statement management helper functions (formerly static in database_engine.c)
PreparedStatement* find_prepared_statement(DatabaseHandle* connection, const char* name);
bool store_prepared_statement(DatabaseHandle* connection, PreparedStatement* stmt);

// Statistics and counting functions
int database_get_total_queue_count(void);
void database_get_queue_counts_by_type(int* lead_count, int* slow_count, int* medium_count, int* fast_count, int* cache_count);
void database_get_counts_by_type(int* postgres_count, int* mysql_count, int* sqlite_count, int* db2_count, int* firebird_count, int* mariadb_count, int* mssql_count);

// Readiness reporting
// Per-database readiness snapshot used to build the readiness signal and the
// /api/system/readiness endpoint. A database is considered "started" once its
// Lead DQM has completed the full conductor sequence (connect -> bootstrap ->
// migration -> additional queues).
#define DATABASE_READINESS_MAX MAX_DATABASES
typedef struct DatabaseReadinessEntry {
    char name[128];   // Database name (e.g. "Lithium")
    bool ready;       // True once the Lead DQM conductor sequence has completed
} DatabaseReadinessEntry;

typedef struct DatabaseReadiness {
    int expected;                                          // Configured (enabled) databases
    int started;                                           // Lead DQMs that have completed their sequence
    bool all_ready;                                        // True only when started >= expected (and expected > 0 covered by caller)
    int count;                                             // Number of populated entries
    DatabaseReadinessEntry entries[DATABASE_READINESS_MAX]; // Per-database snapshot
} DatabaseReadiness;

// Fills the provided snapshot with per-database readiness. Thread-safe.
// Returns true if every enabled database's Lead DQM has completed its sequence.
bool database_get_readiness(DatabaseReadiness* readiness);

// Convenience wrapper: returns true only when all enabled databases are ready.
bool database_all_leads_ready(void);

// Evaluate overall readiness and, the first time ALL enabled databases are ready,
// atomically set the global server_ready flag and emit the canonical
// "READY FOR REQUESTS" log line exactly once. Safe to call from multiple threads.
// Returns true if the server is (now) ready for requests.
bool database_signal_ready_if_complete(void);

// Helper functions for database_add_database (for testing)
DatabaseEngineInterface* database_get_engine_interface(const char* engine);
const DatabaseConnection* database_find_connection_config(const char* name);
char* database_build_connection_string(const char* engine, const DatabaseConnection* conn_config);
DatabaseQueue* database_create_and_start_queue(const char* name, const char* conn_str, const char* bootstrap_query);
bool database_register_queue(DatabaseQueue* db_queue);

// Helper functions for database_queue_create_lead (for testing)
DatabaseQueue* database_queue_allocate_basic(const char* database_name, const char* connection_string, const char* bootstrap_query);
bool database_queue_init_lead_properties(DatabaseQueue* db_queue);
bool database_queue_create_underlying_queue(DatabaseQueue* db_queue, const char* database_name);
bool database_queue_init_lead_sync_primitives(DatabaseQueue* db_queue, const char* database_name);
void database_queue_init_lead_final_flags(DatabaseQueue* db_queue);

// Helper functions for database_queue_create_worker (for testing)
DatabaseQueue* database_queue_allocate_worker_basic(const char* database_name, const char* connection_string, const char* queue_type);
bool database_queue_init_worker_properties(DatabaseQueue* db_queue, const char* queue_type);
bool database_queue_create_worker_underlying_queue(DatabaseQueue* db_queue, const char* database_name, const char* queue_type, const char* dqm_label);
bool database_queue_init_worker_sync_primitives(DatabaseQueue* db_queue, const char* queue_type);
void database_queue_init_worker_final_flags(DatabaseQueue* db_queue);

/*
 * Database Metrics for Prometheus instrumentation
 */
typedef struct {
    // Query execution counters
    volatile unsigned long long queries_executed_total;
    volatile unsigned long long queries_successful;
    volatile unsigned long long queries_failed;
    volatile unsigned long long queries_prepared_executed;
    volatile unsigned long long queries_direct_executed;

    // Data transfer counters
    volatile unsigned long long bytes_sent_total;
    volatile unsigned long long bytes_received_total;

    // Prepared statement cache metrics
    volatile unsigned long long prepared_statements_cached;
    volatile unsigned long long prepared_statements_evicted;
    volatile unsigned long long prepared_statement_cache_hits;
    volatile unsigned long long prepared_statement_cache_misses;

    // Connection metrics
    volatile unsigned long long connections_created;
    volatile unsigned long long connections_closed;
    volatile unsigned long long connection_errors;
} DatabaseMetrics;

// Global database metrics instance
extern DatabaseMetrics database_metrics;

// Get database metrics for leak investigation
void get_database_metrics(DatabaseMetrics *metrics);

#endif // DATABASE_H
