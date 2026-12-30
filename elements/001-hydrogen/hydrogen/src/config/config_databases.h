/*
 * Database configuration structures and defaults
 */

#ifndef CONFIG_DATABASES_H
#define CONFIG_DATABASES_H

#include <stdbool.h>
#include <jansson.h>

// Forward declarations
struct AppConfig;

// Structure for individual queue scaling configuration
typedef struct QueueScalingConfig {
    int start;             // Initial worker count
    int min;               // Minimum workers
    int max;               // Maximum workers
    int up;                // Queue length to trigger scale up
    int down;              // Queue length to trigger scale down
    int inactivity;        // Seconds of inactivity before scale down
} QueueScalingConfig;

// Structure for database queue configuration
typedef struct DatabaseQueues {
    QueueScalingConfig slow;     // Slow queue scaling config
    QueueScalingConfig medium;   // Medium queue scaling config
    QueueScalingConfig fast;     // Fast queue scaling config
    QueueScalingConfig cache;    // Cache queue scaling config
} DatabaseQueues;

/* One ClaimParams entry. name is the query parameter. path is user_id
 * or session.<identifier>. */
#define MAX_CLAIM_PARAMS 32
#define SESSION_CLAIMS_QUERY_REF_DEFAULT 184

typedef struct ClaimParam {
    char* name;
    char* path;
} ClaimParam;

// Structure for individual database connection
typedef struct DatabaseConnection {
    char* name;             // Database name from KNOWN_DATABASES
    char* connection_name;  // Connection name from JSON (e.g., "Acuranzo", "OIDC")
    bool enabled;           // Whether this database is enabled
    char* type;            // Database type (e.g., "postgres")
    char* database;        // Database name to connect to
    char* host;            // Database host
    char* port;            // Database port
    char* user;            // Database user
    char* pass;            // Database password
    char* bootstrap_query; // Bootstrap query to run after connection (loads QTC)
    char* schema;          // Database schema name (e.g., "app")
    bool auto_migration;   // Whether to automatically run migrations
    bool test_migration;   // Whether to run migrations in test mode
    char* migrations;      // Migration source (PAYLOAD:name or path)
    int prepared_statement_cache_size; // Size of prepared statement cache (default: 1000)
    int max_queries_per_request;       // Maximum queries allowed per request (default: MAX_QUERIES_PER_REQUEST (20), range: 1-100)
    int transaction_timeout_seconds;   // BEGIN/COMMIT/ROLLBACK timeout in seconds (default: 10)
    DatabaseQueues queues; // Queue configuration for this connection
    json_t* parameters;    // JSON object containing parameter values for queries
    // Chat service configuration (Phase 1) - simplified to boolean only
    bool chat;                  // Whether chat service is enabled for this database
    /* Session claims. All zero when ClaimParams is absent: the feature is off.
     * session_claims_query_ref is 184 when a path is session.<key> and
     * SessionClaimsQueryRef is omitted. It stays 0 when every path is user_id. */
    ClaimParam claim_params[MAX_CLAIM_PARAMS];
    int claim_param_count;
    char* required_auth_params[MAX_CLAIM_PARAMS];
    int required_auth_param_count;
    int session_claims_query_ref;
    /* Blob cells. blob_cell is NULL when the key is absent. It is the
     * session-object key name, such as tree_id, never session.tree_id.
     * blob_cell_quota_query_ref is 0 when no quota query is configured. */
    char* blob_cell;
    int blob_cell_quota_query_ref;
} DatabaseConnection;

// Structure for overall database configuration
typedef struct DatabaseConfig {
    DatabaseQueues default_queues;                  // Default queue configuration
    int connection_count;                           // Number of configured connections (auto-calculated)
    DatabaseConnection connections[MAX_DATABASES];  // Array of database connections (MAX_DATABASES, currently 10)
    /*
     * Bootstrap query timeout (seconds). Applied to the bootstrap
     * query and the orphan-DROP query in database_bootstrap.c.
     * Default 30s. Clamped to the [watchdog_min_seconds, watchdog_max_seconds]
     * range at the call site.
     */
    int bootstrap_timeout_seconds;
    /*
     * Number of times to retry the bootstrap query on transient
     * failure (transport/timeout errors). Default 3. Retry logic is
     * added in a later step; the knob is read here so production
     * configs can be tuned ahead of that work.
     */
    int bootstrap_retries;
    /*
     * Lower and upper bounds (seconds) for the per-query watchdog
     * timeout. Per-query timeouts from QueryRequest->timeout_seconds
     * are clamped to this range before being used. Defaults 30s and
     * 3600s. The watchdog refuses values where min > max or either
     * is non-positive.
     */
    int watchdog_min_seconds;
    int watchdog_max_seconds;
    /*
     * Maximum concurrent connections a single Hydrogen binary may hold
     * against one database (lead + worker queues). Enforced as the lead
     * queue's max_child_queues cap (see database_queue_init_children_management).
     * Default 32; override via Databases.MaxConnectionsPerDatabase in hydrogen.json.
     */
    int max_connections_per_database;
} DatabaseConfig;

// Initialize database configuration with defaults
void init_database_config(DatabaseConfig* config);

// Find database connection by name
const DatabaseConnection* find_database_connection(const DatabaseConfig* config, const char* database_name);

// Clean up a single database connection
void cleanup_database_connection(DatabaseConnection* conn);

// Clean up database configuration
void cleanup_database_config(DatabaseConfig* config);

// Merge database connection parameters with query parameters
json_t* merge_database_parameters(const DatabaseConnection* conn, json_t* query_params);

void dump_database_config(const DatabaseConfig* config);

// Load database configuration from JSON
bool load_database_config(json_t* root, struct AppConfig* config);

/* ClaimParams, RequiredAuthParams, SessionClaimsQueryRef, BlobCell, and
 * BlobCellQuotaQueryRef on one connection. Absent keys leave the fields
 * zero and return true. A present key of the wrong JSON type, a path that
 * is not user_id or session.<identifier>, or a BlobCell value that is not
 * a plain identifier logs LOG_LEVEL_ERROR and returns false. */
bool load_database_claim_config(const json_t* conn_obj, DatabaseConnection* conn);
bool database_claim_config_fail(DatabaseConnection* conn, const char* detail);
bool database_claim_token_ok(const char* token);
bool database_claim_path_ok(const char* path, bool* uses_session);
void cleanup_database_claim_config(DatabaseConnection* conn);
void dump_database_claim_config(const DatabaseConnection* conn);

#endif /* CONFIG_DATABASES_H */
