/*
 * Database Bootstrap Query Implementation
 *
 * Implements bootstrap query execution after database connection establishment
 * for Lead queues to initialize the Query Table Cache (QTC).
 */

/*
 * Database Bootstrap Query Implementation
 *
 * Implements bootstrap query execution after database connection establishment
 * for Lead queues to initialize the Query Table Cache (QTC).
 */

#include <src/hydrogen.h>

// Local includes
#include "dbqueue/dbqueue.h"
#include "database.h"
#include "database_bootstrap.h"
#include "database_cache.h"
#include "database_watchdog.h"
#include "migration/migration.h"
#include <src/api/wschat/helpers/engine_cache.h>
#include <src/config/config.h>

#ifdef USE_MOCK_DATABASE_ENGINE
#include <unity/mocks/mock_database_engine.h>
#endif

/*
 * queries.query_timeout is milliseconds. The engine budget is seconds.
 * A non-positive value stays 0 so the worker keeps its 30 second default.
 * Any positive value rounds up, so 1–999 ms becomes 1 second.
 * timeout_ms is promoted before adding 999 so the sum cannot overflow int.
 */
int query_timeout_ms_to_seconds(int timeout_ms) {
    if (timeout_ms <= 0) {
        return 0;
    }
    long long ms = (long long)timeout_ms;
    return (int)((ms + 999LL) / 1000LL);
}

/*
 * Warn once per cached query whose stored timeout is under one second.
 * Callers pass the original millisecond value. The cache stores only seconds.
 */
void database_bootstrap_warn_short_timeout(const char *dqm_label, int query_ref,
                                           long long timeout_ms, int effective_seconds) {
    if (timeout_ms < 1 || timeout_ms > 999) {
        return;
    }
    log_this(dqm_label,
             "Query %d has query_timeout %lld ms, under 1000 ms; effective timeout is %d s. query_timeout is stored in milliseconds",
             LOG_LEVEL_ALERT, 3, query_ref, timeout_ms, effective_seconds);
}

/*
 * Execute bootstrap query
 * This ALWAYS loads migration information (AVAIL/LOAD/APPLY)
 * This ALWAYS populates QTC with query templates for Conduit and migrations
 *
 * @param db_queue The database queue to execute bootstrap on
 */
void database_queue_execute_bootstrap_query(DatabaseQueue* db_queue) {
    if (!db_queue || !db_queue->is_lead_queue) {
        return;
    }

    char* dqm_label = database_queue_generate_label(db_queue);

    // Use the configured bootstrap query from database configuration
    // This will fail on empty databases (expected), then succeed after migrations create the queries table
    // Updated to include Conduit QTC fields: sql_template, description, queue_type, timeout_seconds
    const char* bootstrap_query = db_queue->bootstrap_query;

    // Create query request
    QueryRequest* request = calloc(1, sizeof(QueryRequest));
    if (!request) {
        log_this(dqm_label, "Failed to allocate query request for bootstrap", LOG_LEVEL_ERROR, 0);
        free(dqm_label);
        return;
    }

    // At this point request is guaranteed to be non-NULL

    request->query_id = strdup("bootstrap_query");
    if (!request->query_id) {
        log_this(dqm_label, "Failed to allocate query_id for bootstrap", LOG_LEVEL_ERROR, 0);
        free(request);
        free(dqm_label);
        return;
    }

    request->sql_template = strdup(bootstrap_query);
    if (!request->sql_template) {
        log_this(dqm_label, "Failed to allocate sql_template for bootstrap", LOG_LEVEL_ERROR, 0);
        free(request->query_id);
        free(request);
        free(dqm_label);
        return;
    }

    request->parameters_json = strdup("{}");
    if (!request->parameters_json) {
        log_this(dqm_label, "Failed to allocate parameters_json for bootstrap", LOG_LEVEL_ERROR, 0);
        free(request->sql_template);
        free(request->query_id);
        free(request);
        free(dqm_label);
        return;
    }

    /*
     * Timeout comes from app_config->databases.bootstrap_timeout_seconds
     * (default 30s). The watchdog's own set_bounds at init time has
     * already clamped the config value to the [min, max] window so the
     * raw value here is safe to pass through to register().
     *
     * max_retries is read from app_config->databases.bootstrap_retries
     * (default 3) so a transient network hiccup doesn't fail the
     * entire bootstrap. The engine abstraction layer's retry path
     * only retries on DB_ERR_TRANSPORT and DB_ERR_TIMEOUT - schema,
     * syntax, and constraint errors fail immediately.
     */
    request->timeout_seconds = app_config
                                   ? app_config->databases.bootstrap_timeout_seconds
                                   : 30;
    request->max_retries = app_config
                               ? app_config->databases.bootstrap_retries
                               : 3;
    request->isolation_level = DB_ISOLATION_READ_COMMITTED;
    request->use_prepared_statement = false;

    // Execute query using persistent connection
    log_this(dqm_label, "Bootstrap query submitted", LOG_LEVEL_TRACE, 0);

    // Declare result variable in function scope for cleanup
    QueryResult* result = NULL;

    // Since Lead DQM is single-threaded for bootstrap operations, skip mutex entirely
    // log_this(dqm_label, "MUTEX: Skipping connection lock for bootstrap query (single-threaded context)", LOG_LEVEL_TRACE, 0);
    if (db_queue->persistent_connection) {
        /* Drop loaded/applied marks and refill them from this result. AVAIL stays. */
        if (db_queue->migration_range_count > 0) {
            migration_ranges_clear_progress(db_queue);
        }
        // Parse bootstrap query results for migration information
        long long latest_available_migration = db_queue->latest_available_migration; // Preserve AVAIL from validation
        long long latest_loaded_migration = 0;
        long long latest_applied_migration = 0;
        bool empty_database = true;

        /*
         * Register the bootstrap query with the watchdog so a hang is
         * detected and an ALERT (with 30s heartbeat) is logged. The
         * handle is always deregistered on the way out, success or
         * failure.
         */
        DatabaseWatchdogHandle* watchdog_handle =
            database_watchdog_register(db_queue->persistent_connection, request);
        bool query_success = database_engine_execute(db_queue->persistent_connection, request, &result);
        database_watchdog_deregister(watchdog_handle);

        if (query_success && result && result->success) {
            log_this(dqm_label, "Bootstrap query succeeded: %zu rows, %zu columns", LOG_LEVEL_DEBUG, 2, result->row_count, result->column_count);

            bool should_process_results;

            // Check if bootstrap returned 0 rows - indicates orphaned table that needs cleanup
            if (result->row_count == 0) {
                log_this(dqm_label, "Bootstrap query returned 0 rows - orphaned table detected, attempting cleanup", LOG_LEVEL_ALERT, 0);

                // Extract table name from bootstrap query (pattern: FROM [schema.]table [WHERE|;])
                // Look for "FROM " followed by the table name, then either " WHERE" or ";" or end of string
                const char* from_keyword = "FROM ";
                char* from_pos = strcasestr(bootstrap_query, from_keyword);
                if (from_pos) {
                    from_pos += strlen(from_keyword);
                    // Skip any whitespace
                    while (*from_pos == ' ' || *from_pos == '\t') from_pos++;

                    // Find end of table name (space before WHERE, semicolon, or end of string)
                    char* end_pos = from_pos;
                    while (*end_pos && *end_pos != ' ' && *end_pos != ';' && *end_pos != '\t') {
                        end_pos++;
                    }

                    size_t table_name_len = (size_t)(end_pos - from_pos);
                    if (table_name_len > 0 && table_name_len < 128) {
                        char table_name[128];
                        strncpy(table_name, from_pos, table_name_len);
                        table_name[table_name_len] = '\0';

                        // Trim trailing whitespace
                        while (table_name_len > 0 && (table_name[table_name_len - 1] == ' ' || table_name[table_name_len - 1] == '\t')) {
                            table_name[--table_name_len] = '\0';
                        }

                        // Build and execute DROP TABLE IF EXISTS
                        char drop_sql[256];
                        snprintf(drop_sql, sizeof(drop_sql), "DROP TABLE IF EXISTS %s", table_name);
                        log_this(dqm_label, "Dropping orphaned table: %s", LOG_LEVEL_STATE, 1, table_name);

                        QueryRequest* drop_request = calloc(1, sizeof(QueryRequest));
                        if (drop_request) {
                            drop_request->query_id = strdup("drop_orphaned_table");
                            drop_request->sql_template = strdup(drop_sql);
                            drop_request->parameters_json = strdup("{}");
                            drop_request->timeout_seconds = request->timeout_seconds;
                            drop_request->max_retries = request->max_retries;
                            drop_request->isolation_level = DB_ISOLATION_READ_COMMITTED;
                            drop_request->use_prepared_statement = false;

                            QueryResult* drop_result = NULL;
                            DatabaseWatchdogHandle* drop_watchdog =
                                database_watchdog_register(db_queue->persistent_connection, drop_request);
                            bool drop_success = database_engine_execute(db_queue->persistent_connection, drop_request, &drop_result);
                            database_watchdog_deregister(drop_watchdog);

                            if (drop_success && drop_result && drop_result->success) {
                                log_this(dqm_label, "Successfully dropped orphaned table: %s", LOG_LEVEL_STATE, 1, table_name);
                                db_queue->orphaned_table_dropped = true;
                            } else {
                                log_this(dqm_label, "Failed to drop orphaned table: %s", LOG_LEVEL_ERROR, 1,
                                         drop_result && drop_result->error_message ? drop_result->error_message : "Unknown error");
                            }

                            // Cleanup drop request and result
                            if (drop_request->query_id) free(drop_request->query_id);
                            if (drop_request->sql_template) free(drop_request->sql_template);
                            if (drop_request->parameters_json) free(drop_request->parameters_json);
                            free(drop_request);
                            if (drop_result) database_engine_cleanup_result(drop_result);
                        }
                    }
                }

                // Treat as empty database to trigger migrations
                empty_database = true;
                latest_available_migration = 0;
                latest_loaded_migration = 0;
                latest_applied_migration = 0;

                // Skip processing results since we have no data
                should_process_results = false;
            } else {
                // We have rows to process
                should_process_results = true;
            }

            // Initialize QTC if not already done, or clear it if it exists
            if (should_process_results) {
            if (!db_queue->query_cache) {
                db_queue->query_cache = query_cache_create(dqm_label);
                if (!db_queue->query_cache) {
                    log_this(dqm_label, "Failed to create query cache", LOG_LEVEL_ERROR, 0);
                }
            } else {
                // Clear existing QTC before repopulating from fresh bootstrap results
                query_cache_clear(db_queue->query_cache, dqm_label);
            }

            // Parse bootstrap query results for migration information and QTC
            if (result->row_count > 0 && result->data_json) {
                empty_database = false;

                log_this(dqm_label, "About to parse JSON data (length=%zu bytes)",
                         LOG_LEVEL_DEBUG, 1, strlen(result->data_json));

                json_t* root;
                json_error_t error;
                root = json_loads(result->data_json, 0, &error);

                if (!root) {
                    log_this(dqm_label, "JSON parsing failed: %s (line %d, column %d)",
                             LOG_LEVEL_ERROR, 3, error.text, error.line, error.column);
                } else if (!json_is_array(root)) {
                    log_this(dqm_label, "JSON root is not an array (unexpected)", LOG_LEVEL_ERROR, 0);
                }

                if (root && json_is_array(root)) {
                      size_t row_count = json_array_size(root);
                      log_this(dqm_label, "Processing %zu bootstrap query rows for QTC and migrations", LOG_LEVEL_DEBUG, 1, row_count);

                      for (size_t i = 0; i < row_count; i++) {
                          json_t* row = json_array_get(root, i);
                          if (json_is_object(row)) {
                             // Debug: Log first row to see JSON structure
                             if (i == 0) {
                                 char* row_str = json_dumps(row, JSON_COMPACT);
                                 if (row_str) {
                                     log_this(dqm_label, "First bootstrap row JSON: %s", LOG_LEVEL_DEBUG, 1, row_str);
                                     free(row_str);
                                 }
                             }

                             // Extract all fields from bootstrap query
                             // Support both lowercase and uppercase field names (different database engines)
                             json_t* query_ref_obj = json_object_get(row, "ref");
                             if (!query_ref_obj) query_ref_obj = json_object_get(row, "REF");

                             json_t* query_type_obj = json_object_get(row, "type");
                             if (!query_type_obj) query_type_obj = json_object_get(row, "TYPE");

                             json_t* sql_template_obj = json_object_get(row, "query");
                             if (!sql_template_obj) sql_template_obj = json_object_get(row, "QUERY");

                             json_t* description_obj = json_object_get(row, "name");
                             if (!description_obj) description_obj = json_object_get(row, "NAME");

                             json_t* queue_type_obj = json_object_get(row, "queue");
                             if (!queue_type_obj) queue_type_obj = json_object_get(row, "QUEUE");

                             json_t* timeout_seconds_obj = json_object_get(row, "timeout");
                             if (!timeout_seconds_obj) timeout_seconds_obj = json_object_get(row, "TIMEOUT");

                             // Process QTC entry if all required fields present
                             if (query_ref_obj && json_is_integer(query_ref_obj) &&
                                 query_type_obj && json_is_integer(query_type_obj) &&
                                 sql_template_obj && json_is_string(sql_template_obj) &&
                                 description_obj && json_is_string(description_obj) &&
                                 queue_type_obj && json_is_integer(queue_type_obj) &&
                                 timeout_seconds_obj && json_is_integer(timeout_seconds_obj)) {

                                 int query_ref = (int)json_integer_value(query_ref_obj);
                                 int query_type = (int)json_integer_value(query_type_obj);
                                 const char* sql_template = json_string_value(sql_template_obj);
                                 const char* description = json_string_value(description_obj);
                                 int queue_type_int = (int)json_integer_value(queue_type_obj);
                                 int timeout_seconds = query_timeout_ms_to_seconds(
                                     (int)json_integer_value(timeout_seconds_obj));
                                 
                                  // Cache useful queries:
                                  // - type 0-3: Regular queries (internal_sql=0, system_sql=1, system_ddl=2, reporting_sql=3)
                                  // - type 10: Public queries (used by Conduit public endpoints)
                                  // - type 11: Cap-protected queries (used by Conduit cap_query endpoint)
                                  // - type 1000: Forward migrations (needed during APPLY phase)
                                  // - type 1001: Reverse migrations (needed during TEST phase)
                                  // - type 1003: Applied-migration rows (needed so TestMigration can walk the
                                  //   next lower applied ref in memory without re-bootstrapping after each reverse)
                                  // Skip type=1002 (diagrams)
                                  if (query_type <= 3 || query_type == 10 || query_type == 11 || query_type == 1000 || query_type == 1001 || query_type == 1003) {
                                      // Convert integer queue type to string (0=slow, 1=medium, 2=fast, 3=cache)
                                      const char* queue_type_str = NULL;
                                      switch (queue_type_int) {
                                          case 0: queue_type_str = "slow"; break;
                                          case 1: queue_type_str = "medium"; break;
                                          case 2: queue_type_str = "fast"; break;
                                          case 3: queue_type_str = "cache"; break;
                                          default: queue_type_str = "slow"; break; // Default fallback
                                      }

                                     // Create and add QTC entry with type field
                                     QueryCacheEntry* entry = query_cache_entry_create(
                                         query_ref, query_type, sql_template, description, queue_type_str, timeout_seconds, dqm_label);

                                     if (entry && db_queue->query_cache) {
                                         if (query_cache_add_entry(db_queue->query_cache, entry, dqm_label)) {
                                             database_bootstrap_warn_short_timeout(dqm_label, query_ref,
                                                 (long long)json_integer_value(timeout_seconds_obj),
                                                 timeout_seconds);
                                         } else {
                                             log_this(dqm_label, "Failed to add QTC entry: ref=%d", LOG_LEVEL_ERROR, 1, query_ref);
                                             query_cache_entry_destroy(entry);
                                         }
                                     } else {
                                         log_this(dqm_label, "Failed to create QTC entry: ref=%d", LOG_LEVEL_ERROR, 1, query_ref);
                                     }
                                 }
                             }

                             // Track migration status from type and ref fields (independent of QTC)
                             // query_type_obj and query_ref_obj are already extracted above
                             if (query_type_obj && json_is_integer(query_type_obj) &&
                                 query_ref_obj && json_is_integer(query_ref_obj)) {
                                 
                                 long long query_type_ll = (long long)json_integer_value(query_type_obj);
                                 long long query_ref_ll = (long long)json_integer_value(query_ref_obj);

                                 // Debug: Log extraction on first row
                                 if (i == 0) {
                                     log_this(dqm_label, "First row extraction: query_type=%lld, query_ref=%lld",
                                              LOG_LEVEL_DEBUG, 2, query_type_ll, query_ref_ll);
                                 }

                                 // Track migration status based on type
                                 if (query_type_ll > 0 && query_ref_ll > 0) {
                                     if (query_type_ll == 1000) {
                                         // Track the highest version found for loaded migrations (type = 1000)
                                         if (query_ref_ll > latest_loaded_migration) {
                                             latest_loaded_migration = query_ref_ll;
                                             if (i < 3) {
                                                 log_this(dqm_label, "Updated LOAD: row %zu, type=%lld, ref=%lld, new LOAD=%lld",
                                                          LOG_LEVEL_DEBUG, 4, i, query_type_ll, query_ref_ll, latest_loaded_migration);
                                             }
                                         }
                                     } else if (query_type_ll == 1003) {
                                         // Track the highest version found for applied migrations (type = 1003)
                                         if (query_ref_ll > latest_applied_migration) {
                                             latest_applied_migration = query_ref_ll;
                                             if (i < 3) {
                                                 log_this(dqm_label, "Updated APPLY: row %zu, type=%lld, ref=%lld, new APPLY=%lld",
                                                          LOG_LEVEL_DEBUG, 4, i, query_type_ll, query_ref_ll, latest_applied_migration);
                                             }
                                         }
                                     }
                                     if (db_queue->migration_range_count > 0) {
                                         migration_ranges_note_query(db_queue, query_ref_ll, query_type_ll);
                                     }
                                 }
                             }
                         }
                     }
                     json_decref(root);

                       // Log QTC population completion
                       if (db_queue->query_cache) {
                           size_t qtc_count = query_cache_get_entry_count(db_queue->query_cache);
                           log_this(dqm_label, "QTC population completed: %zu queries loaded", LOG_LEVEL_TRACE, 1, qtc_count);
                       }

                       // Populate Chat Engine Cache (CEC) if chat is enabled
                       // This uses QueryRef #061 which was loaded into QTC above
                       chat_engine_cache_bootstrap_for_database(db_queue->database_name);
                  }
              }
              } // End of should_process_results block
         } else {
            // Bootstrap failed - expected for empty databases
            log_this(dqm_label, "Bootstrap query failed (expected for empty DB): %s", LOG_LEVEL_DEBUG, 1,
                     result && result->error_message ? result->error_message : "Unknown error");
            empty_database = true;
            latest_available_migration = 0;
            latest_loaded_migration = 0;
            latest_applied_migration = 0;
        }

            // Store migration information in the queue structure.
            // With payload bands, sync from those bands so an out-of-payload row
            // cannot raise the global mark or wipe AVAIL on an empty result.
            // latest_available_migration tracks AVAIL from Lua scripts
            // latest_loaded_migration tracks LOAD from bootstrap query (type 1000)
            // latest_applied_migration tracks APPLY from bootstrap query (type 1003)
            if (db_queue->migration_range_count > 0) {
                migration_ranges_sync_globals(db_queue);
            } else {
                db_queue->latest_available_migration = latest_available_migration;
                db_queue->latest_loaded_migration = latest_loaded_migration;
                db_queue->latest_applied_migration = latest_applied_migration;
            }
            db_queue->empty_database = empty_database;

            // Log clear decision
            if (empty_database) {
                log_this(dqm_label, "Migration status: Empty database", LOG_LEVEL_DEBUG, 0);
            } else if (db_queue->migration_range_count > 0) {
                migration_ranges_log(db_queue, dqm_label, "status", LOG_LEVEL_DEBUG);
            } else {
                log_this(dqm_label, "Migration status: AVAIL=%lld, LOAD=%lld, APPLY=%lld",
                         LOG_LEVEL_DEBUG, 3, latest_available_migration, latest_loaded_migration, latest_applied_migration);
            }

            // Signal bootstrap completion
            MutexResult bootstrap_lock_result = MUTEX_LOCK(&db_queue->bootstrap_lock, dqm_label);
            if (bootstrap_lock_result == MUTEX_SUCCESS) {
                db_queue->bootstrap_completed = true;
                pthread_cond_broadcast(&db_queue->bootstrap_cond);
                mutex_unlock(&db_queue->bootstrap_lock);
            }

            // DECISION: Comment out verbose bootstrap completion logging - keep only essential decision messages
            // log_this(dqm_label, "Bootstrap complete for %s - migration decision made", LOG_LEVEL_TRACE, 1, db_queue->database_name);
    }

    // Clean up (request is guaranteed to be non-NULL at this point)
    if (request->query_id) free(request->query_id);
    if (request->sql_template) free(request->sql_template);
    if (request->parameters_json) free(request->parameters_json);
    free(request);

    if (result) {
        database_engine_cleanup_result(result);
    }

    free(dqm_label);
}

/*
 * Alternate QTC fill path — unused. Bootstrap already writes QTC directly.
 * Kept for API stability / Unity linkage.
 */
void database_queue_populate_qtc_from_bootstrap(DatabaseQueue* db_queue) {
    (void)db_queue;
}