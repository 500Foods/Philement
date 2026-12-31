/*
 * Per-pod MCP caller table. Another pod has its own table.
 * The slot array and the hash index are fixed until restart.
 *
 * Lookup is open addressing with linear probing. The index has twice
 * as many cells as slots, rounded up to a power of two. An empty cell
 * is -1 and ends a probe. Deletion slides later entries in that cluster
 * backward, so a hole does not hide a key that probed past it.
 *
 * Occupied slots are an intrusive list, head newest and tail oldest.
 * A periodic sweep walks back from the tail at most once a minute.
 * A new caller sweeps only when the free list is empty, then evicts
 * the oldest slot that has no request in flight.
 */

#include <src/hydrogen.h>

#include <src/mcp/mcp_limits.h>

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MCP_LIMIT_IDLE_MS 600000LL
#define MCP_LIMIT_SWEEP_MS 60000LL
#define MCP_LIMIT_WARN_MS 60000LL

typedef struct McpLimitSlot {
    char *client;
    double tokens;
    long long last_ms;
    long long active_ms;
    int user_id;
    unsigned int hash;
    int in_flight;
    int active_requests;
    int prev;
    int next;
    char kind[16];
} McpLimitSlot;

_Static_assert(sizeof(McpLimitSlot) == 72, "update MCP limiter memory documentation");

static McpLimitSlot *mcp_limit_slots = NULL;
static int *mcp_limit_index = NULL;
static unsigned int mcp_limit_mask = 0;
static int mcp_limit_capacity = 0;
static int mcp_limit_used = 0;
static int mcp_limit_head = -1;
static int mcp_limit_tail = -1;
static int mcp_limit_free = -1;
static long long mcp_limit_idle_ms = MCP_LIMIT_IDLE_MS;
static long long mcp_limit_last_sweep_ms = 0;
static bool mcp_limit_warned = false;
static long long mcp_limit_last_warn_ms = 0;
static unsigned long long mcp_limit_lru_evictions = 0;
static unsigned long long mcp_limit_idle_evictions = 0;
static unsigned long long mcp_limit_warnings_suppressed = 0;
static unsigned long long mcp_limit_lookup_calls = 0;
static unsigned long long mcp_limit_lookup_probes = 0;
static int mcp_limit_alloc_fail = 0;
static long long (*mcp_limit_clock)(void) = NULL;
static pthread_mutex_t mcp_limit_lock = PTHREAD_MUTEX_INITIALIZER;

const char *mcp_limit_kind(const McpAuthResult *auth) {
    if (!auth) {
        return "none";
    }
    if (auth->is_pat) {
        return "pat";
    }
    if (auth->kind == MCP_AUTH_KIND_OIDC_IDP) {
        return "oidc_idp";
    }
    if (auth->kind == MCP_AUTH_KIND_OIDC_RP) {
        return "oidc_rp";
    }
    if (auth->kind == MCP_AUTH_KIND_HYDROGEN_JWT) {
        return "hydrogen_jwt";
    }
    return "none";
}

long long mcp_limit_now_ms(void) {
    long long (*clock_fn)(void) = mcp_limit_clock;
    struct timespec ts;
    if (clock_fn) {
        return clock_fn();
    }
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return ((long long)ts.tv_sec * 1000LL) + ((long long)ts.tv_nsec / 1000000LL);
}

void mcp_limit_set_clock(long long (*clock_fn)(void)) {
    pthread_mutex_lock(&mcp_limit_lock);
    mcp_limit_clock = clock_fn;
    pthread_mutex_unlock(&mcp_limit_lock);
}

void mcp_limit_set_alloc_failure(int failure) {
    pthread_mutex_lock(&mcp_limit_lock);
    mcp_limit_alloc_fail = failure;
    pthread_mutex_unlock(&mcp_limit_lock);
}

void mcp_limit_copy_kind(const char *kind, char out[16]) {
    snprintf(out, 16, "%s", kind ? kind : "");
}

/* FNV-1a over the user id, the kind, and the client. The kind is the
 * same 15-byte truncation stored on the slot, then one zero separator. */
unsigned int mcp_limit_hash(int user_id, const char *kind, const char *client) {
    unsigned long long hash = 14695981039346656037ULL;
    const unsigned long long prime = 1099511628211ULL;
    unsigned int uid = (unsigned int)user_id;
    char kind_buf[16];
    const char *text;
    int n;
    mcp_limit_copy_kind(kind, kind_buf);
    for (n = 0; n < 4; n++) {
        hash ^= (unsigned long long)((uid >> (n * 8)) & 0xFFu);
        hash *= prime;
    }
    for (n = 0; n < 15 && kind_buf[n] != '\0'; n++) {
        hash ^= (unsigned long long)(unsigned char)kind_buf[n];
        hash *= prime;
    }
    hash *= prime;
    for (text = client ? client : ""; *text != '\0'; text++) {
        hash ^= (unsigned long long)(unsigned char)*text;
        hash *= prime;
    }
    return (unsigned int)(hash ^ (hash >> 32));
}

void mcp_limit_clear_locked(void) {
    if (mcp_limit_slots) {
        for (int i = 0; i < mcp_limit_capacity; i++) {
            free(mcp_limit_slots[i].client);
            mcp_limit_slots[i].client = NULL;
        }
    }
    free(mcp_limit_slots);
    free(mcp_limit_index);
    mcp_limit_slots = NULL;
    mcp_limit_index = NULL;
    mcp_limit_mask = 0;
    mcp_limit_capacity = 0;
    mcp_limit_used = 0;
    mcp_limit_head = -1;
    mcp_limit_tail = -1;
    mcp_limit_free = -1;
    mcp_limit_idle_ms = MCP_LIMIT_IDLE_MS;
    mcp_limit_last_sweep_ms = 0;
    mcp_limit_warned = false;
    mcp_limit_last_warn_ms = 0;
    mcp_limit_lru_evictions = 0;
    mcp_limit_idle_evictions = 0;
    mcp_limit_warnings_suppressed = 0;
    mcp_limit_lookup_calls = 0;
    mcp_limit_lookup_probes = 0;
}

bool mcp_limit_allocate_locked(int slots) {
    int capacity;
    unsigned int cells = 1U;
    unsigned int need;
    McpLimitSlot *table;
    int *index;
    int i;
    if (slots == 0) {
        capacity = MCP_LIMITER_SLOTS_DEFAULT;
    } else if (slots < MCP_LIMITER_SLOTS_MIN || slots > MCP_LIMITER_SLOTS_MAX) {
        return false;
    } else {
        capacity = slots;
    }
    need = (unsigned int)capacity << 1U;
    while (cells < need) {
        cells <<= 1U;
    }
    if (mcp_limit_alloc_fail == 1) {
        mcp_limit_alloc_fail = 0;
        table = NULL;
    } else {
        table = calloc((size_t)capacity, sizeof(*table));
    }
    if (!table) {
        mcp_limit_slots = NULL;
        mcp_limit_index = NULL;
        mcp_limit_capacity = 0;
        mcp_limit_mask = 0;
        return false;
    }
    if (mcp_limit_alloc_fail == 2) {
        mcp_limit_alloc_fail = 0;
        index = NULL;
    } else {
        index = calloc((size_t)cells, sizeof(*index));
    }
    if (!index) {
        free(table);
        mcp_limit_slots = NULL;
        mcp_limit_index = NULL;
        mcp_limit_capacity = 0;
        mcp_limit_mask = 0;
        return false;
    }
    for (i = 0; i < (int)cells; i++) {
        index[i] = -1;
    }
    for (i = 0; i < capacity; i++) {
        table[i].prev = -1;
        table[i].next = (i + 1 < capacity) ? (i + 1) : -1;
        table[i].client = NULL;
    }
    mcp_limit_slots = table;
    mcp_limit_index = index;
    mcp_limit_capacity = capacity;
    mcp_limit_mask = cells - 1U;
    mcp_limit_used = 0;
    mcp_limit_head = -1;
    mcp_limit_tail = -1;
    mcp_limit_free = 0;
    mcp_limit_idle_ms = MCP_LIMIT_IDLE_MS;
    mcp_limit_last_sweep_ms = mcp_limit_now_ms();
    return true;
}

bool mcp_limit_init(int slots) {
    bool ok;
    int logged = 0;
    pthread_mutex_lock(&mcp_limit_lock);
    mcp_limit_clear_locked();
    ok = mcp_limit_allocate_locked(slots);
    if (ok) {
        logged = mcp_limit_capacity;
    }
    pthread_mutex_unlock(&mcp_limit_lock);
    if (logged > 0) {
        log_this(SR_MCP, "MCP limiter initialized: slots=%d", LOG_LEVEL_STATE, 1, logged);
    }
    return ok;
}

bool mcp_limit_ensure(const MCPConfig *cfg) {
    bool ok = true;
    int logged = 0;
    pthread_mutex_lock(&mcp_limit_lock);
    if (!mcp_limit_slots) {
        int request = cfg ? cfg->LimiterSlots : 0;
        ok = mcp_limit_allocate_locked(request);
        if (ok) {
            logged = mcp_limit_capacity;
        }
    }
    pthread_mutex_unlock(&mcp_limit_lock);
    if (logged > 0) {
        log_this(SR_MCP, "MCP limiter initialized: slots=%d", LOG_LEVEL_STATE, 1, logged);
    }
    return ok;
}

void mcp_limit_reset(void) {
    pthread_mutex_lock(&mcp_limit_lock);
    mcp_limit_clear_locked();
    mcp_limit_alloc_fail = 0;
    pthread_mutex_unlock(&mcp_limit_lock);
}

int mcp_limit_find_locked(int user_id, const char *kind, const char *client,
                          unsigned int hash) {
    unsigned int pos;
    int cells;
    int steps;
    const char *use_kind = kind ? kind : "";
    const char *use_client = client ? client : "";
    if (!mcp_limit_index) {
        return -1;
    }
    cells = (int)mcp_limit_mask + 1;
    pos = hash & mcp_limit_mask;
    mcp_limit_lookup_calls++;
    for (steps = 0; steps < cells; steps++) {
        int slot = mcp_limit_index[pos];
        mcp_limit_lookup_probes++;
        if (slot < 0) {
            return -1;
        }
        if (mcp_limit_slots[slot].hash == hash &&
            mcp_limit_slots[slot].user_id == user_id &&
            strcmp(mcp_limit_slots[slot].kind, use_kind) == 0 &&
            mcp_limit_slots[slot].client &&
            strcmp(mcp_limit_slots[slot].client, use_client) == 0) {
            return slot;
        }
        pos = (pos + 1U) & mcp_limit_mask;
    }
    return -1;
}

void mcp_limit_hash_insert_locked(int slot) {
    unsigned int pos = mcp_limit_slots[slot].hash & mcp_limit_mask;
    int cells = (int)mcp_limit_mask + 1;
    int steps;
    for (steps = 0; steps < cells; steps++) {
        if (mcp_limit_index[pos] < 0) {
            mcp_limit_index[pos] = slot;
            return;
        }
        pos = (pos + 1U) & mcp_limit_mask;
    }
}

void mcp_limit_hash_delete_locked(int slot) {
    unsigned int mask;
    unsigned int pos;
    int cells;
    int steps;
    int hole = -1;

    if (!mcp_limit_index || slot < 0) {
        return;
    }
    mask = mcp_limit_mask;
    cells = (int)mask + 1;
    pos = mcp_limit_slots[slot].hash & mask;
    for (steps = 0; steps < cells && hole < 0; steps++) {
        if (mcp_limit_index[pos] == slot) {
            hole = (int)pos;
        } else if (mcp_limit_index[pos] < 0) {
            return;
        } else {
            pos = (pos + 1U) & mask;
        }
    }
    for (steps = 0; hole >= 0 && steps < cells; steps++) {
        unsigned int uh = (unsigned int)hole;
        int inner;
        mcp_limit_index[hole] = -1;
        pos = uh;
        for (inner = 0; inner < cells; inner++) {
            int idx;
            unsigned int home;
            bool between;

            pos = (pos + 1U) & mask;
            idx = mcp_limit_index[pos];
            if (idx < 0) {
                return;
            }
            home = mcp_limit_slots[idx].hash & mask;
            /* True when home still lies on the probe path after the hole.
             * Leave that entry. An entry whose home is outside that span
             * reached its cell by passing the hole, so move it back. */
            between = (uh <= pos) ? (uh < home && home <= pos) : (uh < home || home <= pos);
            if (!between) {
                mcp_limit_index[hole] = idx;
                hole = (int)pos;
                break;
            }
        }
        if (mcp_limit_index[hole] < 0) {
            return;
        }
    }
}

void mcp_limit_unlink_locked(int slot) {
    McpLimitSlot *entry;
    if (slot < 0 || !mcp_limit_slots) {
        return;
    }
    entry = &mcp_limit_slots[slot];
    if (entry->prev < 0 && entry->next < 0 &&
        mcp_limit_head != slot && mcp_limit_tail != slot) {
        return;
    }
    if (entry->prev >= 0) {
        mcp_limit_slots[entry->prev].next = entry->next;
    } else {
        mcp_limit_head = entry->next;
    }
    if (entry->next >= 0) {
        mcp_limit_slots[entry->next].prev = entry->prev;
    } else {
        mcp_limit_tail = entry->prev;
    }
    entry->prev = -1;
    entry->next = -1;
}

void mcp_limit_touch_locked(int slot, long long now) {
    McpLimitSlot *entry = &mcp_limit_slots[slot];
    if (now >= entry->active_ms) {
        entry->active_ms = now;
    }
    if (mcp_limit_head == slot) {
        return;
    }
    mcp_limit_unlink_locked(slot);
    entry->prev = -1;
    entry->next = mcp_limit_head;
    if (mcp_limit_head >= 0) {
        mcp_limit_slots[mcp_limit_head].prev = slot;
    } else {
        mcp_limit_tail = slot;
    }
    mcp_limit_head = slot;
}

void mcp_limit_remove_locked(int slot) {
    char *client;
    if (slot < 0 || !mcp_limit_slots) {
        return;
    }
    client = mcp_limit_slots[slot].client;
    mcp_limit_hash_delete_locked(slot);
    mcp_limit_unlink_locked(slot);
    memset(&mcp_limit_slots[slot], 0, sizeof(mcp_limit_slots[slot]));
    free(client);
    mcp_limit_slots[slot].client = NULL;
    mcp_limit_slots[slot].prev = -1;
    mcp_limit_slots[slot].next = mcp_limit_free;
    mcp_limit_free = slot;
    if (mcp_limit_used > 0) {
        mcp_limit_used--;
    }
}

bool mcp_limit_expired_locked(int slot, long long now) {
    McpLimitSlot *entry = &mcp_limit_slots[slot];
    if (entry->active_requests != 0 || now <= entry->active_ms) {
        return false;
    }
    return (now - entry->active_ms) >= mcp_limit_idle_ms;
}

void mcp_limit_sweep_locked(long long now) {
    int slot = mcp_limit_tail;
    int guard = 0;
    while (slot >= 0 && guard < mcp_limit_capacity) {
        int prev = mcp_limit_slots[slot].prev;
        long long active = mcp_limit_slots[slot].active_ms;
        guard++;
        /* The head side is at least this recent, so the walk can stop. */
        if (now <= active || (now - active) < mcp_limit_idle_ms) {
            break;
        }
        if (mcp_limit_slots[slot].active_requests > 0) {
            slot = prev;
            continue;
        }
        mcp_limit_remove_locked(slot);
        mcp_limit_idle_evictions++;
        slot = prev;
    }
}

void mcp_limit_maybe_sweep_locked(long long now) {
    if (now < mcp_limit_last_sweep_ms) {
        mcp_limit_last_sweep_ms = now;
        return;
    }
    if ((now - mcp_limit_last_sweep_ms) >= MCP_LIMIT_SWEEP_MS) {
        mcp_limit_sweep_locked(now);
        mcp_limit_last_sweep_ms = now;
    }
}

void mcp_limit_idle_update_locked(const MCPConfig *cfg) {
    long long idle = MCP_LIMIT_IDLE_MS;
    int rate = cfg ? cfg->ConnectionRatePerMinute : 0;
    if (rate > 0) {
        int burst = (cfg->ConnectionRateBurst > 0) ? cfg->ConnectionRateBurst : rate;
        long long refill = ((long long)burst * 60000LL + (long long)rate - 1LL) / (long long)rate;
        if (refill > idle) {
            idle = refill;
        }
    }
    mcp_limit_idle_ms = idle;
}

int mcp_limit_lru_victim_locked(void) {
    int slot = mcp_limit_tail;
    int guard = 0;
    while (slot >= 0 && guard < mcp_limit_capacity) {
        if (mcp_limit_slots[slot].active_requests == 0) {
            return slot;
        }
        slot = mcp_limit_slots[slot].prev;
        guard++;
    }
    return -1;
}

int mcp_limit_take_token_locked(int slot, int rate, int bucket, long long now) {
    McpLimitSlot *entry = &mcp_limit_slots[slot];
    if (rate <= 0) {
        return 0;
    }
    if (entry->last_ms == 0) {
        entry->tokens = (double)bucket;
        entry->last_ms = now > 0 ? now : 1;
    } else if (now > entry->last_ms) {
        entry->tokens += ((double)(now - entry->last_ms) * (double)rate) / 60000.0;
        if (entry->tokens > (double)bucket) {
            entry->tokens = (double)bucket;
        }
        entry->last_ms = now;
    }
    if (entry->tokens < 1.0) {
        double deficit = 1.0 - entry->tokens;
        double seconds_d = (deficit * 60.0) / (double)rate;
        int seconds = (int)seconds_d;
        if ((double)seconds < seconds_d) {
            seconds++;
        }
        if (seconds < 1) {
            seconds = 1;
        }
        return seconds;
    }
    entry->tokens -= 1.0;
    return 0;
}

void mcp_limit_note_warning_locked(McpLimitWarn *out, const char *reason, long long now) {
    bool due = false;
    if (!out) {
        return;
    }
    out->emit = false;
    out->reason = reason;
    out->used = mcp_limit_used;
    out->capacity = mcp_limit_capacity;
    out->lru_evictions = mcp_limit_lru_evictions;
    out->suppressed = mcp_limit_warnings_suppressed;
    if (!mcp_limit_warned) {
        due = true;
    } else if (now >= mcp_limit_last_warn_ms &&
               (now - mcp_limit_last_warn_ms) >= MCP_LIMIT_WARN_MS) {
        due = true;
    }
    if (!due) {
        mcp_limit_warnings_suppressed++;
        return;
    }
    out->emit = true;
    out->suppressed = mcp_limit_warnings_suppressed;
    mcp_limit_warnings_suppressed = 0;
    mcp_limit_warned = true;
    mcp_limit_last_warn_ms = now;
}

int mcp_limit_pop_insert_locked(int user_id, const char *kind_buf, char *client_copy,
                                unsigned int hash) {
    int slot = mcp_limit_free;
    mcp_limit_free = mcp_limit_slots[slot].next;
    memset(&mcp_limit_slots[slot], 0, sizeof(mcp_limit_slots[slot]));
    mcp_limit_slots[slot].client = client_copy;
    mcp_limit_slots[slot].user_id = user_id;
    mcp_limit_slots[slot].hash = hash;
    memcpy(mcp_limit_slots[slot].kind, kind_buf, 16);
    mcp_limit_slots[slot].prev = -1;
    mcp_limit_slots[slot].next = -1;
    mcp_limit_hash_insert_locked(slot);
    mcp_limit_used++;
    return slot;
}

int mcp_limit_slot(int user_id, const char *kind, const char *client, bool create) {
    char kind_buf[16];
    const char *use_client = client ? client : "";
    unsigned int hash;
    int index;
    char *copied;
    if (!mcp_limit_slots) {
        return -1;
    }
    mcp_limit_copy_kind(kind, kind_buf);
    hash = mcp_limit_hash(user_id, kind_buf, use_client);
    index = mcp_limit_find_locked(user_id, kind_buf, use_client, hash);
    if (index >= 0 || !create) {
        return index;
    }
    if (mcp_limit_free < 0) {
        return -1;
    }
    if (mcp_limit_alloc_fail == 3) {
        mcp_limit_alloc_fail = 0;
        return -1;
    }
    copied = strdup(use_client);
    if (!copied) {
        return -1;
    }
    /* pop_insert leaves prev and next at -1. Link the slot or a sweep
     * never sees it. Nothing calls this create path today. The caller
     * holds mcp_limit_lock; this function does not lock. */
    {
        int created = mcp_limit_pop_insert_locked(user_id, kind_buf, copied, hash);
        mcp_limit_touch_locked(created, mcp_limit_now_ms());
        return created;
    }
}

bool mcp_limit_applies(const MCPConfig *cfg, const McpAuthResult *auth) {
    if (!cfg || !auth || auth->user_id <= 0) {
        return false;
    }
    if (cfg->ConnectionMaxInFlight <= 0 && cfg->ConnectionRatePerMinute <= 0) {
        return false;
    }
    if (auth->is_pat) {
        return true;
    }
    if (auth->kind == MCP_AUTH_KIND_OIDC_IDP || auth->kind == MCP_AUTH_KIND_OIDC_RP) {
        return true;
    }
    if (auth->kind == MCP_AUTH_KIND_HYDROGEN_JWT && cfg->ConnectionPolicyAppliesToHydrogenJWT) {
        return true;
    }
    return false;
}

bool mcp_limit_reserve(const MCPConfig *cfg, McpAuthResult *auth,
                       int *retry_after, const char **reason_out) {
    McpLimitWarn warn;
    char kind_buf[16];
    const char *client_key = "";
    unsigned int hash;
    long long now = 0;
    int rate;
    int bucket;
    int max_in_flight;
    int startup_slots = 0;
    bool ok = true;
    const char *fail_reason = NULL;
    int fail_retry = 0;
    char *copied = NULL;
    const char *pressure = NULL;
    memset(&warn, 0, sizeof(warn));
    if (retry_after) {
        *retry_after = 0;
    }
    if (reason_out) {
        *reason_out = NULL;
    }
    if (!mcp_limit_applies(cfg, auth)) {
        return true;
    }
    if (!cfg->ConnectionLimitScope || strcmp(cfg->ConnectionLimitScope, "account") != 0) {
        client_key = auth->client_id ? auth->client_id : "";
    }
    mcp_limit_copy_kind(mcp_limit_kind(auth), kind_buf);
    hash = mcp_limit_hash(auth->user_id, kind_buf, client_key);
    max_in_flight = cfg->ConnectionMaxInFlight;
    rate = cfg->ConnectionRatePerMinute;
    bucket = cfg->ConnectionRateBurst > 0 ? cfg->ConnectionRateBurst : rate;
    pthread_mutex_lock(&mcp_limit_lock);
    now = mcp_limit_now_ms();
    if (!mcp_limit_slots) {
        if (!mcp_limit_allocate_locked(cfg->LimiterSlots)) {
            pressure = "memory";
            ok = false;
            fail_reason = "concurrency";
            fail_retry = 1;
        } else {
            startup_slots = mcp_limit_capacity;
        }
    }
    if (ok) {
        int index;
        mcp_limit_idle_update_locked(cfg);
        mcp_limit_maybe_sweep_locked(now);
        index = mcp_limit_find_locked(auth->user_id, kind_buf, client_key, hash);
        if (index >= 0) {
            if (mcp_limit_expired_locked(index, now)) {
                mcp_limit_slots[index].tokens = 0;
                mcp_limit_slots[index].last_ms = 0;
                mcp_limit_idle_evictions++;
            }
        } else if (mcp_limit_alloc_fail == 3) {
            mcp_limit_alloc_fail = 0;
            pressure = "memory";
            ok = false;
            fail_reason = "concurrency";
            fail_retry = 1;
        } else {
            copied = strdup(client_key);
            if (!copied) {
                pressure = "memory";
                ok = false;
                fail_reason = "concurrency";
                fail_retry = 1;
            } else {
                bool evicted = false;
                bool evicted_live = false;
                /* Free slots remain: do not walk the list. The periodic
                 * sweep above already ran when its minute was due. */
                if (mcp_limit_free < 0) {
                    mcp_limit_sweep_locked(now);
                }
                if (mcp_limit_free < 0) {
                    int victim = mcp_limit_lru_victim_locked();
                    if (victim < 0) {
                        free(copied);
                        copied = NULL;
                        pressure = "exhausted";
                        ok = false;
                        fail_reason = "concurrency";
                        fail_retry = 1;
                    } else {
                        evicted = true;
                        evicted_live = !mcp_limit_expired_locked(victim, now);
                        mcp_limit_remove_locked(victim);
                        mcp_limit_lru_evictions++;
                    }
                }
                if (ok) {
                    index = mcp_limit_pop_insert_locked(auth->user_id, kind_buf, copied, hash);
                    copied = NULL;
                    if (evicted_live) {
                        pressure = "lru";
                    } else if (!evicted && mcp_limit_used == mcp_limit_capacity) {
                        pressure = "full";
                    } else if ((long long)mcp_limit_used * 10LL >=
                               (long long)mcp_limit_capacity * 9LL) {
                        pressure = "high";
                    }
                }
            }
        }
        if (ok && index >= 0) {
            mcp_limit_touch_locked(index, now);
            if (max_in_flight > 0 && mcp_limit_slots[index].in_flight >= max_in_flight) {
                ok = false;
                fail_reason = "concurrency";
                fail_retry = 1;
            } else {
                int retry_rate = mcp_limit_take_token_locked(index, rate, bucket, now);
                if (retry_rate > 0) {
                    ok = false;
                    fail_reason = "rate";
                    fail_retry = retry_rate;
                } else {
                    mcp_limit_slots[index].active_requests++;
                    if (max_in_flight > 0) {
                        mcp_limit_slots[index].in_flight++;
                    }
                    auth->limit_held = true;
                }
            }
        }
    }
    if (copied) {
        free(copied);
    }
    if (pressure) {
        mcp_limit_note_warning_locked(&warn, pressure, now);
    }
    pthread_mutex_unlock(&mcp_limit_lock);
    if (startup_slots > 0) {
        log_this(SR_MCP, "MCP limiter initialized: slots=%d", LOG_LEVEL_STATE, 1, startup_slots);
    }
    if (warn.emit && warn.reason) {
        log_this(SR_MCP,
                 "MCP limiter pressure: reason=%s used=%d capacity=%d "
                 "lru_evictions=%llu suppressed=%llu; consider raising MCP.LimiterSlots",
                 LOG_LEVEL_ALERT, 5, warn.reason, warn.used, warn.capacity,
                 warn.lru_evictions, warn.suppressed);
    }
    if (!ok) {
        if (retry_after) {
            *retry_after = fail_retry;
        }
        if (reason_out) {
            *reason_out = fail_reason;
        }
        return false;
    }
    return true;
}

void mcp_limit_release(McpAuthResult *auth) {
    char kind_buf[16];
    const char *client_key = "";
    int index;
    long long now;
    if (!auth || !auth->limit_held) {
        return;
    }
    if (app_config && app_config->mcp.ConnectionLimitScope &&
        strcmp(app_config->mcp.ConnectionLimitScope, "account") == 0) {
        client_key = "";
    } else if (auth->client_id) {
        client_key = auth->client_id;
    }
    mcp_limit_copy_kind(mcp_limit_kind(auth), kind_buf);
    pthread_mutex_lock(&mcp_limit_lock);
    now = mcp_limit_now_ms();
    index = mcp_limit_slot(auth->user_id, kind_buf, client_key, false);
    if (index >= 0) {
        bool released = false;
        if (mcp_limit_slots[index].active_requests > 0) {
            mcp_limit_slots[index].active_requests--;
            released = true;
        }
        if (mcp_limit_slots[index].in_flight > 0) {
            mcp_limit_slots[index].in_flight--;
        }
        if (released) {
            mcp_limit_touch_locked(index, now);
        }
    }
    pthread_mutex_unlock(&mcp_limit_lock);
    auth->limit_held = false;
}

char *mcp_limit_rate_body(const char *reason, int retry_after) {
    json_t *root = json_object();
    char *out;
    if (!root) {
        return NULL;
    }
    if (!reason || reason[0] == '\0') {
        reason = "rate";
    }
    if (retry_after < 1) {
        retry_after = 1;
    }
    json_object_set_new(root, "error", json_string("rate_limited"));
    json_object_set_new(root, "reason", json_string(reason));
    json_object_set_new(root, "retry_after", json_integer(retry_after));
    out = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    return out;
}

void mcp_limit_snapshot(McpLimitSnapshot *out) {
    int active = 0;
    if (!out) {
        return;
    }
    pthread_mutex_lock(&mcp_limit_lock);
    out->capacity = mcp_limit_capacity;
    out->used = mcp_limit_used;
    out->lru_evictions = mcp_limit_lru_evictions;
    out->idle_evictions = mcp_limit_idle_evictions;
    out->warnings_suppressed = mcp_limit_warnings_suppressed;
    if (mcp_limit_slots) {
        for (int i = 0; i < mcp_limit_capacity; i++) {
            if (mcp_limit_slots[i].client) {
                active += mcp_limit_slots[i].active_requests;
            }
        }
    }
    out->active_requests = active;
    pthread_mutex_unlock(&mcp_limit_lock);
}

bool mcp_limit_inspect(int user_id, const char *kind, const char *client, McpLimitEntry *out) {
    char kind_buf[16];
    const char *use_client = client ? client : "";
    unsigned int hash;
    int index;
    if (!out) {
        return false;
    }
    mcp_limit_copy_kind(kind, kind_buf);
    hash = mcp_limit_hash(user_id, kind_buf, use_client);
    pthread_mutex_lock(&mcp_limit_lock);
    index = mcp_limit_find_locked(user_id, kind_buf, use_client, hash);
    if (index < 0) {
        pthread_mutex_unlock(&mcp_limit_lock);
        return false;
    }
    out->in_flight = mcp_limit_slots[index].in_flight;
    out->active_requests = mcp_limit_slots[index].active_requests;
    out->tokens = mcp_limit_slots[index].tokens;
    out->active_ms = mcp_limit_slots[index].active_ms;
    pthread_mutex_unlock(&mcp_limit_lock);
    return true;
}

void mcp_limit_probe_stats(unsigned long long *lookups, unsigned long long *probes, bool reset) {
    pthread_mutex_lock(&mcp_limit_lock);
    if (lookups) {
        *lookups = mcp_limit_lookup_calls;
    }
    if (probes) {
        *probes = mcp_limit_lookup_probes;
    }
    if (reset) {
        mcp_limit_lookup_calls = 0;
        mcp_limit_lookup_probes = 0;
    }
    pthread_mutex_unlock(&mcp_limit_lock);
}

bool mcp_limit_validate(void) {
    unsigned char *seen = NULL;
    int free_count = 0;
    int lru_count = 0;
    int slot = -1;
    int prev = -1;
    int guard;
    bool ok = true;
    pthread_mutex_lock(&mcp_limit_lock);
    if (!mcp_limit_slots) {
        ok = mcp_limit_index == NULL && mcp_limit_capacity == 0 && mcp_limit_used == 0 &&
             mcp_limit_head < 0 && mcp_limit_tail < 0 && mcp_limit_free < 0;
    } else {
        seen = calloc((size_t)mcp_limit_capacity, 1);
        if (!seen) {
            ok = false;
        }
    }
    for (guard = 0, slot = mcp_limit_free; ok && seen && slot >= 0 && guard < mcp_limit_capacity; guard++) {
        if (slot >= mcp_limit_capacity || seen[slot] != 0 || mcp_limit_slots[slot].client != NULL) {
            ok = false;
        } else {
            seen[slot] = 1;
            free_count++;
            slot = mcp_limit_slots[slot].next;
        }
    }
    if (seen && slot >= 0) {
        ok = false;
    }
    for (guard = 0, slot = mcp_limit_head; ok && seen && slot >= 0 && guard < mcp_limit_capacity; guard++) {
        McpLimitSlot *entry = &mcp_limit_slots[slot];
        if (slot >= mcp_limit_capacity || seen[slot] != 0 || entry->client == NULL || entry->prev != prev) {
            ok = false;
        } else {
            seen[slot] = 2;
            lru_count++;
            prev = slot;
            slot = entry->next;
        }
    }
    if (seen) {
        int cells = (int)mcp_limit_mask + 1;
        int hash_count = 0;
        int i;
        if (slot >= 0 || prev != mcp_limit_tail || lru_count != mcp_limit_used ||
            free_count + lru_count != mcp_limit_capacity) {
            ok = false;
        }
        for (i = 0; ok && i < cells; i++) {
            int idx = mcp_limit_index[i];
            unsigned int pos;
            int steps;
            bool found = false;
            if (idx < 0) {
                continue;
            }
            if (idx >= mcp_limit_capacity || seen[idx] != 2) {
                ok = false;
                continue;
            }
            pos = mcp_limit_slots[idx].hash & mcp_limit_mask;
            for (steps = 0; steps < cells && !found; steps++) {
                if (mcp_limit_index[pos] < 0) {
                    break;
                }
                if (mcp_limit_index[pos] == idx) {
                    found = true;
                } else {
                    pos = (pos + 1U) & mcp_limit_mask;
                }
            }
            if (!found) {
                ok = false;
            } else {
                seen[idx] = 3;
                hash_count++;
            }
        }
        if (hash_count != mcp_limit_used) {
            ok = false;
        }
        for (i = 0; ok && i < mcp_limit_capacity; i++) {
            unsigned char want = mcp_limit_slots[i].client ? (unsigned char)3 : (unsigned char)1;
            if (seen[i] != want) {
                ok = false;
            }
        }
    }
    free(seen);
    pthread_mutex_unlock(&mcp_limit_lock);
    return ok;
}
