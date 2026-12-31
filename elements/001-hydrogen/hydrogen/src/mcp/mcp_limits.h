#ifndef HYDROGEN_MCP_LIMITS_H
#define HYDROGEN_MCP_LIMITS_H

#include <stdbool.h>

#include <src/mcp/mcp_auth.h>

/* Per-pod token bucket and in-flight cap. Not shared across processes. */
void mcp_limit_reset(void);
bool mcp_limit_applies(const MCPConfig *cfg, const McpAuthResult *auth);
bool mcp_limit_reserve(const MCPConfig *cfg, McpAuthResult *auth,
                       int *retry_after, const char **reason_out);
void mcp_limit_release(McpAuthResult *auth);
char *mcp_limit_rate_body(const char *reason, int retry_after);
const char *mcp_limit_kind(const McpAuthResult *auth);
long long mcp_limit_now_ms(void);
int mcp_limit_slot(int user_id, const char *kind, const char *client, bool create);

/* Replace the table while no request is running. 0 selects the default. */
bool mcp_limit_init(int slots);
/* Allocate before listening if the table does not exist. */
bool mcp_limit_ensure(const MCPConfig *cfg);
void mcp_limit_set_clock(long long (*clock_fn)(void));
/* 0 = none, 1 = fail the slot array, 2 = fail the hash index,
 * 3 = fail the next client string copy. One-shot. */
void mcp_limit_set_alloc_failure(int failure);

typedef struct McpLimitSnapshot {
    int capacity;
    int used;
    int active_requests;
    unsigned long long lru_evictions;
    unsigned long long idle_evictions;
    unsigned long long warnings_suppressed;
} McpLimitSnapshot;

typedef struct McpLimitEntry {
    int in_flight;
    int active_requests;
    double tokens;
    long long active_ms;
} McpLimitEntry;

typedef struct McpLimitWarn {
    bool emit;
    const char *reason;
    int used;
    int capacity;
    unsigned long long lru_evictions;
    unsigned long long suppressed;
} McpLimitWarn;

void mcp_limit_snapshot(McpLimitSnapshot *out);
bool mcp_limit_validate(void);
void mcp_limit_probe_stats(unsigned long long *lookups, unsigned long long *probes,
                           bool reset);
bool mcp_limit_inspect(int user_id, const char *kind, const char *client,
                       McpLimitEntry *out);
unsigned int mcp_limit_hash(int user_id, const char *kind, const char *client);

/* Caller holds mcp_limit_lock. These never lock or unlock. */
void mcp_limit_clear_locked(void);
bool mcp_limit_allocate_locked(int slots);
void mcp_limit_copy_kind(const char *kind, char out[16]);
int mcp_limit_find_locked(int user_id, const char *kind, const char *client,
                          unsigned int hash);
void mcp_limit_hash_insert_locked(int slot);
void mcp_limit_hash_delete_locked(int slot);
void mcp_limit_unlink_locked(int slot);
void mcp_limit_touch_locked(int slot, long long now);
void mcp_limit_remove_locked(int slot);
void mcp_limit_sweep_locked(long long now);
void mcp_limit_maybe_sweep_locked(long long now);
void mcp_limit_idle_update_locked(const MCPConfig *cfg);
bool mcp_limit_expired_locked(int slot, long long now);
int mcp_limit_lru_victim_locked(void);
int mcp_limit_take_token_locked(int slot, int rate, int bucket, long long now);
int mcp_limit_pop_insert_locked(int user_id, const char *kind_buf, char *client_copy,
                                unsigned int hash);
void mcp_limit_note_warning_locked(McpLimitWarn *out, const char *reason, long long now);

#endif
