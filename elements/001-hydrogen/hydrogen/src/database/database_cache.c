/*
 * Query Table Cache (QTC) Implementation
 *
 * Thread-safe in-memory cache for storing query templates loaded during bootstrap.
 */

// Project includes
#include <hydrogen.h>

// Local includes
#include "database_cache.h"

// Initial capacity for cache entries array
#define INITIAL_CACHE_CAPACITY 256

// Create a new query cache
QueryTableCache* query_cache_create(const char* dqm_label) {
    QueryTableCache* cache = (QueryTableCache*)malloc(sizeof(QueryTableCache));
    if (!cache) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to allocate memory for query cache", LOG_LEVEL_ERROR, 0);
        return NULL;
    }

    // Initialize structure
    cache->entries = NULL;
    cache->entry_count = 0;
    cache->capacity = 0;

    // Initialize reader-writer lock
    if (pthread_rwlock_init(&cache->cache_lock, NULL) != 0) {
        // The lock was never initialized, so it must not be destroyed here
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to initialize cache lock", LOG_LEVEL_ERROR, 0);
        free(cache);
        return NULL;
    }

    // Allocate initial entries array
    cache->entries = (QueryCacheEntry**)malloc(INITIAL_CACHE_CAPACITY * sizeof(QueryCacheEntry*));
    if (!cache->entries) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to allocate memory for cache entries", LOG_LEVEL_ERROR, 0);
        pthread_rwlock_destroy(&cache->cache_lock);
        free(cache);
        return NULL;
    }

    cache->capacity = INITIAL_CACHE_CAPACITY;

    // Initialize all entries to NULL
    memset(cache->entries, 0, INITIAL_CACHE_CAPACITY * sizeof(QueryCacheEntry*));

    log_this(dqm_label ? dqm_label : SR_DATABASE, "Query cache created successfully", LOG_LEVEL_DEBUG, 0);
    return cache;
}

// Destroy query cache and all entries
void query_cache_destroy(QueryTableCache* cache, const char* dqm_label) {
    if (!cache) return;

    // Acquire write lock for destruction
    pthread_rwlock_wrlock(&cache->cache_lock);

    // Free all entries
    for (size_t i = 0; i < cache->entry_count; i++) {
        if (cache->entries[i]) {
            query_cache_entry_destroy(cache->entries[i]);
        }
    }

    // Free entries array
    free(cache->entries);

    // Unlock before destroying
    pthread_rwlock_unlock(&cache->cache_lock);

    // Destroy lock
    pthread_rwlock_destroy(&cache->cache_lock);

    // Free cache structure
    free(cache);

    log_this(dqm_label ? dqm_label : SR_DATABASE, "Query cache destroyed", LOG_LEVEL_DEBUG, 0);
}

// Clear all entries from cache (but keep cache structure)
void query_cache_clear(QueryTableCache* cache, const char* dqm_label) {
    if (!cache) return;

    // Acquire write lock
    if (pthread_rwlock_wrlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to acquire write lock for cache clear", LOG_LEVEL_ERROR, 0);
        return;
    }

    // Free all entries
    for (size_t i = 0; i < cache->entry_count; i++) {
        if (cache->entries[i]) {
            query_cache_entry_destroy(cache->entries[i]);
            cache->entries[i] = NULL;
        }
    }

    // Reset count but keep capacity
    cache->entry_count = 0;

    // Release write lock
    pthread_rwlock_unlock(&cache->cache_lock);

    log_this(dqm_label ? dqm_label : SR_DATABASE, "Query cache cleared", LOG_LEVEL_DEBUG, 0);
}

// Create a new cache entry
QueryCacheEntry* query_cache_entry_create(int query_ref, int query_type, const char* sql_template,
                                         const char* description, const char* queue_type,
                                         int timeout_seconds, const char* dqm_label) {
    QueryCacheEntry* entry = (QueryCacheEntry*)malloc(sizeof(QueryCacheEntry));
    if (!entry) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to allocate memory for cache entry", LOG_LEVEL_ERROR, 0);
        return NULL;
    }

    // Initialize structure
    entry->query_ref = query_ref;
    entry->query_type = query_type;
    entry->timeout_seconds = timeout_seconds;
    entry->last_used = time(NULL);
    entry->usage_count = 0;

    // Duplicate strings
    entry->sql_template = sql_template ? strdup(sql_template) : NULL;
    entry->description = description ? strdup(description) : NULL;
    entry->queue_type = queue_type ? strdup(queue_type) : NULL;

    // Check for allocation failures
    if ((sql_template && !entry->sql_template) ||
        (description && !entry->description) ||
        (queue_type && !entry->queue_type)) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to allocate memory for cache entry strings", LOG_LEVEL_ERROR, 0);
        query_cache_entry_destroy(entry);
        return NULL;
    }

    return entry;
}

// Destroy a cache entry
void query_cache_entry_destroy(QueryCacheEntry* entry) {
    if (!entry) return;

    free(entry->sql_template);
    free(entry->description);
    free(entry->queue_type);
    free(entry);
}

// Add entry to cache (assumes write lock is held)
 bool database_cache_add_entry_locked(QueryTableCache* cache, QueryCacheEntry* entry, const char* dqm_label) {
    // Check if we need to resize
    if (cache->entry_count >= cache->capacity) {
        // A zero capacity means the array was never allocated (or was emptied by
        // realloc(ptr, 0)); start over at the initial capacity instead of
        // reallocating to zero bytes, which would not hold the new entry.
        size_t new_capacity = cache->capacity > 0 ? cache->capacity * 2 : INITIAL_CACHE_CAPACITY;
        QueryCacheEntry** new_entries = (QueryCacheEntry**)realloc(cache->entries,
                                                                    new_capacity * sizeof(QueryCacheEntry*));
        if (!new_entries) {
            log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to resize cache entries array", LOG_LEVEL_ERROR, 0);
            return false;
        }

        cache->entries = new_entries;
        cache->capacity = new_capacity;

        // Initialize new entries to NULL
        memset(cache->entries + cache->entry_count, 0,
               (new_capacity - cache->entry_count) * sizeof(QueryCacheEntry*));
    }

    // Add entry to array
    cache->entries[cache->entry_count++] = entry;

    return true;
}

// Add entry to cache with proper locking
bool query_cache_add_entry(QueryTableCache* cache, QueryCacheEntry* entry, const char* dqm_label) {
    if (!cache || !entry) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Invalid parameters for cache add entry", LOG_LEVEL_ERROR, 0);
        return false;
    }

    // Acquire write lock
    if (pthread_rwlock_wrlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to acquire write lock for cache", LOG_LEVEL_ERROR, 0);
        return false;
    }

    bool result = database_cache_add_entry_locked(cache, entry, dqm_label);

    // Release write lock
    pthread_rwlock_unlock(&cache->cache_lock);

    // if (result) {
    //     log_this(dqm_label ? dqm_label : SR_DATABASE, "Added query entry to cache", LOG_LEVEL_DEBUG, 0);
    // }

    return result;
}

// Lookup entry by query_ref (read lock)
QueryCacheEntry* query_cache_lookup(QueryTableCache* cache, int query_ref, const char* dqm_label) {
    if (!cache) return NULL;

    // Acquire read lock
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to acquire read lock for cache lookup", LOG_LEVEL_ERROR, 0);
        return NULL;
    }

    QueryCacheEntry* result = NULL;

    // Linear search (could be optimized with hash map if needed)
    for (size_t i = 0; i < cache->entry_count; i++) {
        if (cache->entries[i] && cache->entries[i]->query_ref == query_ref) {
            result = cache->entries[i];
            break;
        }
    }

    // Release read lock
    pthread_rwlock_unlock(&cache->cache_lock);

    if (result) {
        // Update usage statistics (this is a race condition but acceptable for stats)
        result->last_used = time(NULL);
        __sync_fetch_and_add(&result->usage_count, 1);
    }

    return result;
}

// Lookup entry by query_ref AND query_type (read lock)
// This is needed for migrations where multiple entries may have same ref but different types
// (e.g., ref=1001 could be type=1000 forward migration, type=1001 reverse, type=1002 diagram)
QueryCacheEntry* query_cache_lookup_by_ref_and_type(QueryTableCache* cache, int query_ref, int query_type, const char* dqm_label) {
    if (!cache) return NULL;

    // Acquire read lock
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE, "Failed to acquire read lock for cache lookup", LOG_LEVEL_ERROR, 0);
        return NULL;
    }

    QueryCacheEntry* result = NULL;

    // Linear search for matching ref AND type
    for (size_t i = 0; i < cache->entry_count; i++) {
        if (cache->entries[i] &&
            cache->entries[i]->query_ref == query_ref &&
            cache->entries[i]->query_type == query_type) {
            result = cache->entries[i];
            break;
        }
    }

    // Release read lock
    pthread_rwlock_unlock(&cache->cache_lock);

    if (result) {
        // Update usage statistics (this is a race condition but acceptable for stats)
        result->last_used = time(NULL);
        __sync_fetch_and_add(&result->usage_count, 1);
    }

    return result;
}

/*
 * Shared scan used by query_cache_next_ref_of_type and query_cache_next_ref_between.
 * The caller is responsible for holding the cache read lock (or otherwise having
 * exclusive access) and for validating the cache pointer and the bound ordering.
 *
 * Returns the smallest query_ref greater than after_ref and not greater than
 * max_ref among the entries matching query_type, or 0 when there is none.
 * Pass LLONG_MAX for max_ref when no upper bound should apply.
 */
long long query_cache_next_ref_scan_locked(QueryTableCache* cache, int query_type, long long after_ref,
                                           long long max_ref) {
    long long best = 0;

    for (size_t i = 0; i < cache->entry_count; i++) {
        QueryCacheEntry* entry = cache->entries[i];
        long long ref;

        if (!entry || entry->query_type != query_type) {
            continue;
        }
        ref = (long long)entry->query_ref;
        if (ref <= after_ref || ref > max_ref) {
            continue;
        }
        if (best == 0 || ref < best) {
            best = ref;
        }
    }

    return best;
}

long long query_cache_next_ref_of_type(QueryTableCache* cache, int query_type, long long after_ref,
                                       const char* dqm_label) {
    long long best = 0;

    if (!cache) {
        return 0;
    }
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE,
                 "Failed to acquire read lock for next-ref lookup", LOG_LEVEL_ERROR, 0);
        return 0;
    }
    best = query_cache_next_ref_scan_locked(cache, query_type, after_ref, LLONG_MAX);
    pthread_rwlock_unlock(&cache->cache_lock);
    return best;
}

long long query_cache_next_ref_between(QueryTableCache* cache, int query_type, long long after_ref,
                                       long long max_ref, const char* dqm_label) {
    long long best = 0;

    if (!cache || max_ref <= after_ref) {
        return 0;
    }
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE,
                 "Failed to acquire read lock for next-ref lookup", LOG_LEVEL_ERROR, 0);
        return 0;
    }
    best = query_cache_next_ref_scan_locked(cache, query_type, after_ref, max_ref);
    pthread_rwlock_unlock(&cache->cache_lock);
    return best;
}

/* Highest matching ref in [min_ref, before_ref). Caller holds the read lock. */
long long query_cache_prev_ref_scan_locked(QueryTableCache* cache, int query_type, long long before_ref,
                                           long long min_ref) {
    long long best = 0;
    size_t i;

    for (i = 0; i < cache->entry_count; i++) {
        QueryCacheEntry* entry = cache->entries[i];
        long long ref;

        if (!entry || entry->query_type != query_type) {
            continue;
        }
        ref = (long long)entry->query_ref;
        if (ref >= before_ref || ref < min_ref) {
            continue;
        }
        if (best == 0 || ref > best) {
            best = ref;
        }
    }

    return best;
}

long long query_cache_prev_ref_of_type(QueryTableCache* cache, int query_type, long long before_ref,
                                       const char* dqm_label) {
    long long best = 0;

    if (!cache) {
        return 0;
    }
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE,
                 "Failed to acquire read lock for prev-ref lookup", LOG_LEVEL_ERROR, 0);
        return 0;
    }
    best = query_cache_prev_ref_scan_locked(cache, query_type, before_ref, 0);
    pthread_rwlock_unlock(&cache->cache_lock);
    return best;
}

long long query_cache_prev_ref_between(QueryTableCache* cache, int query_type, long long before_ref,
                                       long long min_ref, const char* dqm_label) {
    long long best = 0;

    if (!cache || before_ref <= min_ref) {
        return 0;
    }
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        log_this(dqm_label ? dqm_label : SR_DATABASE,
                 "Failed to acquire read lock for prev-ref lookup", LOG_LEVEL_ERROR, 0);
        return 0;
    }
    best = query_cache_prev_ref_scan_locked(cache, query_type, before_ref, min_ref);
    pthread_rwlock_unlock(&cache->cache_lock);
    return best;
}

// Update usage statistics for a query
void query_cache_update_usage(QueryTableCache* cache, int query_ref, const char* dqm_label) {
    QueryCacheEntry* entry = query_cache_lookup(cache, query_ref, dqm_label);
    if (entry) {
        entry->last_used = time(NULL);
        __sync_fetch_and_add(&entry->usage_count, 1);
    }
}

// Get entry count
size_t query_cache_get_entry_count(QueryTableCache* cache) {
    if (!cache) return 0;

    // Acquire read lock
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        return 0;
    }

    size_t count = cache->entry_count;

    // Release read lock
    pthread_rwlock_unlock(&cache->cache_lock);

    return count;
}

// Get cache statistics
void query_cache_get_stats(QueryTableCache* cache, char* buffer, size_t buffer_size) {
    if (!cache || !buffer || buffer_size == 0) return;

    // Acquire read lock
    if (pthread_rwlock_rdlock(&cache->cache_lock) != 0) {
        snprintf(buffer, buffer_size, "Failed to acquire cache lock");
        return;
    }

    size_t total_usage = 0;
    time_t oldest = time(NULL);
    time_t newest = 0;

    for (size_t i = 0; i < cache->entry_count; i++) {
        if (cache->entries[i]) {
            total_usage += (size_t)cache->entries[i]->usage_count;
            if (cache->entries[i]->last_used < oldest) oldest = cache->entries[i]->last_used;
            if (cache->entries[i]->last_used > newest) newest = cache->entries[i]->last_used;
        }
    }

    // Release read lock
    pthread_rwlock_unlock(&cache->cache_lock);

    snprintf(buffer, buffer_size,
             "Cache entries: %zu, Total usage: %zu, Oldest: %ld, Newest: %ld",
             cache->entry_count, total_usage, oldest, newest);
}