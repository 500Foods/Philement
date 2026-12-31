/*
 * Database Bootstrap Query Header
 *
 * Provides functions for executing bootstrap queries after database connection
 * establishment, primarily for Lead queues to initialize the Query Table Cache (QTC).
 */

#ifndef DATABASE_BOOTSTRAP_H
#define DATABASE_BOOTSTRAP_H

#include <src/hydrogen.h>

// Forward declaration from database_queue.h
typedef struct DatabaseQueue DatabaseQueue;

/*
 * queries.query_timeout is milliseconds. The engine budget is seconds.
 * A non-positive value stays 0 so the worker keeps its 30 second default.
 * Any positive value rounds up, so 1–999 ms becomes 1 second.
 */
int query_timeout_ms_to_seconds(int timeout_ms);

/*
 * Log one alert when a stored query_timeout is 1–999 ms.
 * The cache still keeps the converted seconds. 0, negative, and
 * values of 1000 ms or more are silent.
 */
void database_bootstrap_warn_short_timeout(const char *dqm_label, int query_ref,
                                           long long timeout_ms, int effective_seconds);

/*
 * Execute bootstrap query after successful Lead DQM connection
 * This ALWAYS loads migration information (AVAIL/LOAD/APPLY)
 * This ALWAYS populates QTC with query templates for Conduit and migrations
 *
 * @param db_queue The database queue to execute bootstrap on
 */
void database_queue_execute_bootstrap_query(DatabaseQueue* db_queue);

/*
 * Unused alternate QTC fill — bootstrap already populates QTC directly.
 *
 * @param db_queue Unused (API stability)
 */
void database_queue_populate_qtc_from_bootstrap(DatabaseQueue* db_queue);

#endif // DATABASE_BOOTSTRAP_H