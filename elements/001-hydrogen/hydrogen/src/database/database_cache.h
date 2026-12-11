/*
 * Query Table Cache (QTC) Implementation
 *
 * Implements in-memory cache for storing query templates loaded during bootstrap.
 * Provides thread-safe lookup and management of pre-defined SQL queries.
 */

#ifndef DATABASE_CACHE_H
#define DATABASE_CACHE_H

// Project includes
#include <src/hydrogen.h>

// Query cache entry structure
typedef struct QueryCacheEntry {
    int query_ref;                 // Unique query identifier (same as ref in database)
    int query_type;                // Query type: 1000=loaded migration, 1003=applied migration, 999=regular query
    char* sql_template;            // SQL with named parameters (e.g., :userId)
    char* description;             // Human-readable description for logging
    char* queue_type;              // Recommended queue: "slow", "medium", "fast", "cache"
    int timeout_seconds;           // Engine budget in seconds (loaded from query_timeout ms)
    time_t last_used;              // last access time (optional LRU)
    volatile int usage_count;      // Usage statistics
} QueryCacheEntry;

// Query table cache structure
typedef struct QueryTableCache {
    QueryCacheEntry** entries;     // Array of cache entries
    size_t entry_count;            // Number of entries
    size_t capacity;               // Allocated capacity
    pthread_rwlock_t cache_lock;   // Reader-writer lock for concurrent access
} QueryTableCache;

// Function prototypes

// Create and destroy cache
QueryTableCache* query_cache_create(const char* dqm_label);
void query_cache_destroy(QueryTableCache* cache, const char* dqm_label);
void query_cache_clear(QueryTableCache* cache, const char* dqm_label);

// Entry management
bool query_cache_add_entry(QueryTableCache* cache, QueryCacheEntry* entry, const char* dqm_label);
QueryCacheEntry* query_cache_lookup(QueryTableCache* cache, int query_ref, const char* dqm_label);
QueryCacheEntry* query_cache_lookup_by_ref_and_type(QueryTableCache* cache, int query_ref, int query_type, const char* dqm_label);
long long query_cache_next_ref_of_type(QueryTableCache* cache, int query_type, long long after_ref,
                                       const char* dqm_label);
long long query_cache_next_ref_between(QueryTableCache* cache, int query_type, long long after_ref,
                                       long long max_ref, const char* dqm_label);
long long query_cache_prev_ref_of_type(QueryTableCache* cache, int query_type, long long before_ref,
                                       const char* dqm_label);
long long query_cache_prev_ref_between(QueryTableCache* cache, int query_type, long long before_ref,
                                       long long min_ref, const char* dqm_label);
void query_cache_update_usage(QueryTableCache* cache, int query_ref, const char* dqm_label);

// Entry creation and cleanup
QueryCacheEntry* query_cache_entry_create(int query_ref, int query_type, const char* sql_template,
                                         const char* description, const char* queue_type,
                                         int timeout_seconds, const char* dqm_label);
void query_cache_entry_destroy(QueryCacheEntry* entry);

// Statistics and monitoring
size_t query_cache_get_entry_count(QueryTableCache* cache);
void query_cache_get_stats(QueryTableCache* cache, char* buffer, size_t buffer_size);

/* ----------------------------------------------------------------------------
 * The following helpers are NOT part of the stable public API. They are exposed
 * (non-static) solely so the Unity test framework can call them directly.
 * -------------------------------------------------------------------------- */
bool database_cache_add_entry_locked(QueryTableCache* cache, QueryCacheEntry* entry, const char* dqm_label);

/* Shared scan behind query_cache_next_ref_of_type / query_cache_next_ref_between.
 * The caller must hold the cache read lock, validate the cache pointer, and
 * order the bounds. Pass LLONG_MAX for max_ref to leave the upper bound open. */
long long query_cache_next_ref_scan_locked(QueryTableCache* cache, int query_type, long long after_ref,
                                           long long max_ref);

/* Shared scan behind query_cache_prev_ref_of_type / query_cache_prev_ref_between.
 * The caller must hold the cache read lock and validate the cache pointer.
 * Returns the highest matching ref in [min_ref, before_ref). */
long long query_cache_prev_ref_scan_locked(QueryTableCache* cache, int query_type, long long before_ref,
                                           long long min_ref);

#endif // DATABASE_CACHE_H