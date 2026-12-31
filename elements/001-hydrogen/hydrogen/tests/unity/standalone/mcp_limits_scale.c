/*
 * MCP limiter scale cases shared by the standalone bench and the Unity embed.
 * Define MCP_LIMITS_SCALE_EMBEDDED before including this file from a test.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#ifndef MCP_LIMITS_SCALE_EMBEDDED
#include <src/hydrogen.h>

AppConfig *app_config = NULL;

void log_this(const char *subsystem, const char *format, int priority, int num_args, ...) {
    (void)subsystem;
    (void)format;
    (void)priority;
    (void)num_args;
}
#endif

#include <src/mcp/mcp_limits.h>

static char scale_err[192];
static void *scale_block = NULL;
static void *scale_block2 = NULL;
static long long scale_now = 0;
static MCPConfig g_cfg;
static volatile unsigned long long scale_checksum = 0;

static long long scale_clock(void) {
    return scale_now;
}

static void scale_fail(const char *msg) {
    free(scale_block);
    free(scale_block2);
    scale_block = NULL;
    scale_block2 = NULL;
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
#ifdef MCP_LIMITS_SCALE_EMBEDDED
    TEST_FAIL_MESSAGE(msg);
#else
    fprintf(stderr, "MCP limiter scale: %s\n", msg);
#endif
}

static void cfg_set(int slots, int max_in, int rate, int burst) {
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.LimiterSlots = slots;
    g_cfg.ConnectionMaxInFlight = max_in;
    g_cfg.ConnectionRatePerMinute = rate;
    g_cfg.ConnectionRateBurst = burst;
}

static int begin_table(int slots, int max_in, int rate, int burst) {
    cfg_set(slots, max_in, rate, burst);
    scale_now = 1000000;
    mcp_limit_set_clock(scale_clock);
    if (!mcp_limit_init(slots)) {
        snprintf(scale_err, sizeof(scale_err), "init %d failed", slots);
        return -1;
    }
    return 0;
}

static int touch_id(int user, char *client) {
    McpAuthResult auth;
    int retry = 0;
    const char *reason = NULL;

    memset(&auth, 0, sizeof(auth));
    auth.user_id = user;
    auth.is_pat = true;
    auth.client_id = client;
    if (!mcp_limit_reserve(&g_cfg, &auth, &retry, &reason)) {
        snprintf(scale_err, sizeof(scale_err), "touch %d failed", user);
        return -1;
    }
    mcp_limit_release(&auth);
    return 0;
}

static int hold_id(McpAuthResult *auth, int user, char *client) {
    int retry = 0;
    const char *reason = NULL;

    memset(auth, 0, sizeof(*auth));
    auth->user_id = user;
    auth->is_pat = true;
    auth->client_id = client;
    if (!mcp_limit_reserve(&g_cfg, auth, &retry, &reason)) {
        snprintf(scale_err, sizeof(scale_err), "hold %d failed", user);
        return -1;
    }
    return 0;
}

static unsigned int table_mask(int capacity) {
    unsigned int cells = 1U;
    unsigned int need = (unsigned int)capacity << 1U;

    while (cells < need) {
        cells <<= 1U;
    }
    return cells - 1U;
}

static int collide_at(int capacity) {
    static char cluster[] = "cluster";
    unsigned int mask = table_mask(capacity);
    int homes[4];
    int victims[3];
    int found = 0;
    int user;
    int round;
    McpAuthResult *holds;

    for (user = 1; user < 2000000 && found < 4; user++) {
        unsigned int hash = mcp_limit_hash(user, "pat", cluster);
        if ((hash & mask) == mask) {
            homes[found++] = user;
        }
    }
    if (found != 4) {
        snprintf(scale_err, sizeof(scale_err), "capacity %d missing collision homes", capacity);
        return -1;
    }
    victims[0] = homes[1];
    victims[1] = homes[0];
    victims[2] = homes[2];
    holds = calloc((size_t)capacity, sizeof(*holds));
    scale_block = holds;
    if (!holds) {
        snprintf(scale_err, sizeof(scale_err), "capacity %d hold alloc", capacity);
        return -1;
    }
    for (round = 0; round < 3; round++) {
        int victim = victims[round];
        int nhold = 0;
        int filler = 3000000;
        int fresh = 4000000 + round;
        int i;
        McpLimitSnapshot snap;

        if (begin_table(capacity, 2, 0, 0) != 0) {
            return -1;
        }
        for (i = 0; i < 4; i++) {
            if (homes[i] == victim) {
                if (touch_id(homes[i], cluster) != 0) {
                    return -1;
                }
            } else if (hold_id(&holds[nhold], homes[i], cluster) != 0) {
                return -1;
            } else {
                nhold++;
            }
        }
        while (nhold < capacity - 1) {
            if (hold_id(&holds[nhold], filler, cluster) != 0) {
                return -1;
            }
            nhold++;
            filler++;
        }
        if (touch_id(fresh, cluster) != 0) {
            return -1;
        }
        for (i = 0; i < 4; i++) {
            McpLimitEntry entry;
            int here = mcp_limit_inspect(homes[i], "pat", cluster, &entry) ? 1 : 0;
            int expect = homes[i] == victim ? 0 : 1;
            if (here != expect) {
                snprintf(scale_err, sizeof(scale_err),
                         "capacity %d round %d user %d present %d",
                         capacity, round, homes[i], here);
                return -1;
            }
        }
        if (!mcp_limit_validate()) {
            snprintf(scale_err, sizeof(scale_err), "capacity %d round %d invalid", capacity, round);
            return -1;
        }
        for (i = 0; i < nhold; i++) {
            mcp_limit_release(&holds[i]);
        }
        if (round == 2) {
            int only = fresh + 50;
            scale_now += 600000;
            if (touch_id(only, cluster) != 0) {
                return -1;
            }
            mcp_limit_snapshot(&snap);
            if (snap.used != 1 || snap.idle_evictions != (unsigned long long)capacity) {
                snprintf(scale_err, sizeof(scale_err),
                         "capacity %d idle used %d idle %llu",
                         capacity, snap.used, snap.idle_evictions);
                return -1;
            }
            if (!mcp_limit_inspect(only, "pat", cluster, &(McpLimitEntry){0}) ||
                mcp_limit_inspect(homes[0], "pat", cluster, &(McpLimitEntry){0})) {
                snprintf(scale_err, sizeof(scale_err), "capacity %d idle survivors", capacity);
                return -1;
            }
            if (!mcp_limit_validate()) {
                snprintf(scale_err, sizeof(scale_err), "capacity %d idle invalid", capacity);
                return -1;
            }
        }
    }
    free(holds);
    scale_block = NULL;
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
    return 0;
}

static int mcp_limits_scale_collision(void) {
    if (collide_at(128) != 0 || collide_at(300) != 0) {
        scale_fail(scale_err);
        return -1;
    }
    return 0;
}

static int mcp_limits_scale_eviction(void) {
    static char client[] = "evict";
    McpAuthResult first;
    McpAuthResult second;
    McpLimitSnapshot snap;
    McpLimitEntry entry;
    int user;

    if (begin_table(32768, 2, 0, 0) != 0) {
        scale_fail(scale_err);
        return -1;
    }
    for (user = 1; user <= 32768; user++) {
        if (touch_id(user, client) != 0) {
            scale_fail(scale_err);
            return -1;
        }
    }
    if (hold_id(&first, 1, client) != 0 || hold_id(&second, 2, client) != 0 ||
        touch_id(3, client) != 0) {
        scale_fail(scale_err);
        return -1;
    }
    for (user = 32769; user <= 32868; user++) {
        if (touch_id(user, client) != 0) {
            scale_fail(scale_err);
            return -1;
        }
    }
    mcp_limit_snapshot(&snap);
    if (snap.lru_evictions != 100u ||
        !mcp_limit_inspect(1, "pat", client, &entry) ||
        !mcp_limit_inspect(2, "pat", client, &entry) ||
        !mcp_limit_inspect(3, "pat", client, &entry) ||
        mcp_limit_inspect(4, "pat", client, &entry) ||
        mcp_limit_inspect(103, "pat", client, &entry) ||
        !mcp_limit_inspect(104, "pat", client, &entry)) {
        snprintf(scale_err, sizeof(scale_err), "evict lru %llu", snap.lru_evictions);
        scale_fail(scale_err);
        return -1;
    }
    mcp_limit_release(&first);
    mcp_limit_release(&second);
    scale_now += 599999;
    mcp_limit_snapshot(&snap);
    if (snap.idle_evictions != 0u || snap.used != 32768) {
        snprintf(scale_err, sizeof(scale_err), "early idle %llu used %d",
                 snap.idle_evictions, snap.used);
        scale_fail(scale_err);
        return -1;
    }
    scale_now += 1;
    if (touch_id(32869, client) != 0) {
        scale_fail(scale_err);
        return -1;
    }
    mcp_limit_snapshot(&snap);
    if (snap.used != 1 || snap.idle_evictions != 32768u || snap.lru_evictions != 100u ||
        !mcp_limit_inspect(32869, "pat", client, &entry) ||
        mcp_limit_inspect(1, "pat", client, &entry) ||
        !mcp_limit_validate()) {
        snprintf(scale_err, sizeof(scale_err), "final used %d idle %llu lru %llu",
                 snap.used, snap.idle_evictions, snap.lru_evictions);
        scale_fail(scale_err);
        return -1;
    }
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
    return 0;
}

typedef struct ScaleRef {
    int present;
    int active;
    long long active_ms;
    int prev;
    int next;
    int in_list;
} ScaleRef;

typedef struct ScaleHeld {
    int key;
    McpAuthResult auth;
} ScaleHeld;

static ScaleRef g_ref[65536];
static ScaleHeld g_held[160];
/* 16 bytes so -Wformat-truncation accepts %u. Stored names stay k and five digits. */
static char g_names[65536][16];
static int g_names_ready = 0;
static int g_head = -1;
static int g_tail = -1;
static int g_used = 0;
static int g_active_sum = 0;
static int g_held_n = 0;
static int scale_op = 0;
static unsigned long long g_lru = 0;
static unsigned long long g_idle = 0;
static long long g_last_sweep = 0;
static const int g_cap = 32768;

static void build_names(void) {
    unsigned i;
    if (g_names_ready) {
        return;
    }
    for (i = 0u; i < 65536u; i++) {
        snprintf(g_names[i], sizeof(g_names[i]), "k%05u", i);
    }
    g_names_ready = 1;
}

static void ref_unlink(int key) {
    ScaleRef *entry = &g_ref[key];
    if (!entry->in_list) {
        return;
    }
    if (entry->prev >= 0) {
        g_ref[entry->prev].next = entry->next;
    } else {
        g_head = entry->next;
    }
    if (entry->next >= 0) {
        g_ref[entry->next].prev = entry->prev;
    } else {
        g_tail = entry->prev;
    }
    entry->prev = -1;
    entry->next = -1;
    entry->in_list = 0;
}

static void ref_touch(int key) {
    ScaleRef *entry = &g_ref[key];
    if (scale_now >= entry->active_ms) {
        entry->active_ms = scale_now;
    }
    if (g_head == key) {
        return;
    }
    ref_unlink(key);
    entry->prev = -1;
    entry->next = g_head;
    if (g_head >= 0) {
        g_ref[g_head].prev = key;
    } else {
        g_tail = key;
    }
    g_head = key;
    entry->in_list = 1;
}

static int ref_expired(int key) {
    ScaleRef *entry = &g_ref[key];
    if (entry->active != 0 || scale_now <= entry->active_ms) {
        return 0;
    }
    return (scale_now - entry->active_ms) >= 600000LL;
}

static void ref_remove(int key) {
    ref_unlink(key);
    g_active_sum -= g_ref[key].active;
    g_ref[key].present = 0;
    g_ref[key].active = 0;
    g_used--;
}

static void ref_sweep(void) {
    int key = g_tail;
    int guard = 0;
    while (key >= 0 && guard < g_cap) {
        int prev = g_ref[key].prev;
        long long active = g_ref[key].active_ms;
        guard++;
        if (scale_now <= active || (scale_now - active) < 600000LL) {
            break;
        }
        if (g_ref[key].active > 0) {
            key = prev;
            continue;
        }
        ref_remove(key);
        g_idle++;
        key = prev;
    }
}

static void ref_maybe_sweep(void) {
    if (scale_now < g_last_sweep) {
        g_last_sweep = scale_now;
        return;
    }
    if ((scale_now - g_last_sweep) >= 60000LL) {
        ref_sweep();
        g_last_sweep = scale_now;
    }
}

static int ref_victim(void) {
    int key = g_tail;
    int guard = 0;
    while (key >= 0 && guard < g_cap) {
        if (g_ref[key].present && g_ref[key].active == 0) {
            return key;
        }
        key = g_ref[key].prev;
        guard++;
    }
    return -1;
}

static int model_reserve(int key, McpAuthResult *auth) {
    McpLimitEntry entry;
    int victim = -1;
    int skipped = 0;
    int accept = 0;
    int retry = 0;
    const char *reason = NULL;
    int cok;
    int found;

    ref_maybe_sweep();
    if (g_ref[key].present) {
        if (ref_expired(key)) {
            g_idle++;
        }
    } else {
        /* Same rule as mcp_limit_reserve: sweep only when the table is full.
         * The inner check is after the sweep, which may have freed a slot. */
        if (g_used >= g_cap) {
            ref_sweep();
            if (g_used >= g_cap) {
                victim = ref_victim();
                if (victim < 0) {
                    skipped = 1;
                } else {
                    ref_remove(victim);
                    g_lru++;
                }
            }
        }
        if (!skipped) {
            ScaleRef *slot = &g_ref[key];
            slot->present = 1;
            slot->active = 0;
            slot->active_ms = 0;
            slot->prev = -1;
            slot->next = -1;
            slot->in_list = 0;
            g_used++;
        }
    }
    if (!skipped) {
        ref_touch(key);
        if (g_ref[key].active >= 2) {
            accept = 0;
        } else {
            g_ref[key].active++;
            g_active_sum++;
            accept = 1;
        }
    }
    memset(auth, 0, sizeof(*auth));
    auth->user_id = key + 1;
    auth->is_pat = true;
    auth->client_id = g_names[key];
    cok = mcp_limit_reserve(&g_cfg, auth, &retry, &reason) ? 1 : 0;
    if (cok != accept) {
        snprintf(scale_err, sizeof(scale_err), "op %d key %d model %d c %d",
                 scale_op, key, accept, cok);
        return -1;
    }
    if (victim >= 0 &&
        mcp_limit_inspect(victim + 1, "pat", g_names[victim], &entry)) {
        snprintf(scale_err, sizeof(scale_err), "op %d victim %d remains", scale_op, victim);
        return -1;
    }
    found = mcp_limit_inspect(key + 1, "pat", g_names[key], &entry) ? 1 : 0;
    if (found != (g_ref[key].present ? 1 : 0) ||
        (found && entry.active_requests != g_ref[key].active)) {
        snprintf(scale_err, sizeof(scale_err), "op %d key %d found %d active %d",
                 scale_op, key, found, found ? entry.active_requests : -1);
        return -1;
    }
    return accept;
}

static void model_release(int key, McpAuthResult *auth) {
    if (auth->limit_held && g_ref[key].active > 0) {
        g_ref[key].active--;
        g_active_sum--;
        ref_touch(key);
    }
    mcp_limit_release(auth);
}

static int hold_key(int key) {
    int accept;
    if (g_held_n >= 160) {
        snprintf(scale_err, sizeof(scale_err), "op %d held overflow", scale_op);
        return -1;
    }
    accept = model_reserve(key, &g_held[g_held_n].auth);
    if (accept < 0) {
        return -1;
    }
    if (accept) {
        g_held[g_held_n].key = key;
        g_held_n++;
    }
    return 0;
}

static int release_oldest(int second) {
    int key;
    int i;
    if (g_held_n <= 0) {
        return 0;
    }
    key = g_held[0].key;
    model_release(key, &g_held[0].auth);
    if (second) {
        mcp_limit_release(&g_held[0].auth);
    }
    for (i = 1; i < g_held_n; i++) {
        g_held[i - 1] = g_held[i];
    }
    g_held_n--;
    return 0;
}

static int check_held(void) {
    int i;
    for (i = 0; i < g_held_n; i++) {
        McpLimitEntry entry;
        if (!mcp_limit_inspect(g_held[i].key + 1, "pat", g_names[g_held[i].key], &entry)) {
            snprintf(scale_err, sizeof(scale_err), "op %d held %d missing", scale_op, g_held[i].key);
            return -1;
        }
    }
    return 0;
}

static int check_snap(void) {
    McpLimitSnapshot snap;
    mcp_limit_snapshot(&snap);
    if (!mcp_limit_validate() || snap.used != g_used ||
        snap.lru_evictions != g_lru || snap.idle_evictions != g_idle ||
        snap.active_requests != g_active_sum) {
        snprintf(scale_err, sizeof(scale_err),
                 "op %d used %d/%d lru %llu/%llu idle %llu/%llu active %d/%d",
                 scale_op, snap.used, g_used, snap.lru_evictions, g_lru,
                 snap.idle_evictions, g_idle, snap.active_requests, g_active_sum);
        return -1;
    }
    return 0;
}

static int mcp_limits_scale_stress(void) {
    uint32_t rnd = 0x12345678u;
    int release_events = 0;
    int op;
    int rep;

    build_names();
    memset(g_ref, 0, sizeof(g_ref));
    g_head = -1;
    g_tail = -1;
    g_used = 0;
    g_active_sum = 0;
    g_held_n = 0;
    g_lru = 0;
    g_idle = 0;
    if (begin_table(32768, 2, 0, 0) != 0) {
        scale_fail(scale_err);
        return -1;
    }
    g_last_sweep = scale_now;
    for (op = 0; op < 1000000; op++) {
        scale_op = op;
        /* 240000 ms, rather than the plan's 120000. With this op mix the table
         * LRU-evicts about 7500 callers per 20000 ops. At a 120000 ms step their
         * lifetime stays near 524000 ms, short of the 600000 ms idle window, so
         * the idle sweep never runs. 240000 ms lets untouched callers cross that
         * window while younger callers are still removed by LRU. */
        if (op > 0 && (op % 20000) == 0) {
            scale_now += 240000;
        }
        if (op < 32768) {
            McpAuthResult auth;
            int accept = model_reserve(op, &auth);
            if (accept < 0) {
                scale_fail(scale_err);
                return -1;
            }
            if (accept) {
                model_release(op, &auth);
            }
        } else {
            uint32_t roll;
            rnd ^= rnd << 13;
            rnd ^= rnd >> 17;
            rnd ^= rnd << 5;
            roll = rnd % 100u;
            if (roll < 60u) {
                McpAuthResult auth;
                int key;
                int accept;
                rnd ^= rnd << 13;
                rnd ^= rnd >> 17;
                rnd ^= rnd << 5;
                key = (int)(rnd % 65536u);
                accept = model_reserve(key, &auth);
                if (accept < 0) {
                    scale_fail(scale_err);
                    return -1;
                }
                if (accept) {
                    model_release(key, &auth);
                }
            } else if (roll < 75u) {
                int key;
                rnd ^= rnd << 13;
                rnd ^= rnd >> 17;
                rnd ^= rnd << 5;
                key = (int)(rnd % 65536u);
                if (g_held_n >= 64 && release_oldest(0) != 0) {
                    scale_fail(scale_err);
                    return -1;
                }
                if (hold_key(key) != 0) {
                    scale_fail(scale_err);
                    return -1;
                }
            } else if (roll < 90u) {
                int second = 0;
                if (g_held_n > 0) {
                    release_events++;
                    second = (release_events % 10) == 0;
                }
                if (release_oldest(second) != 0) {
                    scale_fail(scale_err);
                    return -1;
                }
            } else if (roll < 99u) {
                McpLimitEntry entry;
                int key;
                int head = g_head;
                int tail = g_tail;
                int used = g_used;
                int found;
                rnd ^= rnd << 13;
                rnd ^= rnd >> 17;
                rnd ^= rnd << 5;
                key = (int)(rnd % 65536u);
                found = mcp_limit_inspect(key + 1, "pat", g_names[key], &entry) ? 1 : 0;
                if (found != (g_ref[key].present ? 1 : 0) || g_head != head ||
                    g_tail != tail || g_used != used) {
                    snprintf(scale_err, sizeof(scale_err), "op %d inspect changed", op);
                    scale_fail(scale_err);
                    return -1;
                }
            } else if (g_held_n > 0) {
                int pick;
                rnd ^= rnd << 13;
                rnd ^= rnd >> 17;
                rnd ^= rnd << 5;
                pick = (int)(rnd % (uint32_t)g_held_n);
                if (hold_key(g_held[pick].key) != 0) {
                    scale_fail(scale_err);
                    return -1;
                }
            }
        }
        /* Held callers are checked with the validator. Checking them on every
         * operation is dozens of lookups per op and runs past Test 10's 30s
         * timeout when that suite runs tests in parallel. */
        if (((op + 1) % 5000) == 0 && (check_held() != 0 || check_snap() != 0)) {
            scale_fail(scale_err);
            return -1;
        }
    }
    if (g_lru == 0u || g_idle == 0u) {
        snprintf(scale_err, sizeof(scale_err), "stress lru %llu idle %llu", g_lru, g_idle);
        scale_fail(scale_err);
        return -1;
    }
    while (g_held_n > 0) {
        if (release_oldest(0) != 0) {
            scale_fail(scale_err);
            return -1;
        }
    }
    mcp_limit_reset();
    for (rep = 0; rep < 10; rep++) {
        int i;
        McpLimitSnapshot snap;
        if (begin_table(32768, 2, 0, 0) != 0) {
            scale_fail(scale_err);
            return -1;
        }
        for (i = 0; i < 1000; i++) {
            if (touch_id(i + 1, g_names[i]) != 0) {
                scale_fail(scale_err);
                return -1;
            }
        }
        mcp_limit_snapshot(&snap);
        if (snap.used != 1000 || !mcp_limit_validate()) {
            snprintf(scale_err, sizeof(scale_err), "repopulate %d used %d", rep, snap.used);
            scale_fail(scale_err);
            return -1;
        }
        mcp_limit_reset();
    }
    mcp_limit_set_clock(NULL);
    return 0;
}

#ifndef MCP_LIMITS_SCALE_EMBEDDED
static void sort7(double *values) {
    for (int i = 1; i < 7; i++) {
        double pick = values[i];
        int j = i;
        while (j > 0 && values[j - 1] > pick) {
            values[j] = values[j - 1];
            j--;
        }
        values[j] = pick;
    }
}
#endif

static int bench_case(int slots, int kind, double *ns_out, double *probe_out) {
    static char client[] = "bench";
#ifdef MCP_LIMITS_SCALE_EMBEDDED
    /* One pass over the key set makes the probe average exact. The timed
     * 200000-op sample stays on the standalone bench. */
    const int ops = (kind == 1) ? (65536 - slots) : slots;
#else
    const int ops = 200000;
#endif
    int *existing;
    int *absent;
    int i;
    unsigned long long lookups = 0;
    unsigned long long probes = 0;
    const char *name = kind == 0 ? "hit" : (kind == 1 ? "miss" : "reserve");

    existing = malloc(sizeof(int) * (size_t)ops);
    absent = malloc(sizeof(int) * (size_t)ops);
    scale_block = existing;
    scale_block2 = absent;
    if (!existing || !absent) {
        snprintf(scale_err, sizeof(scale_err), "bench alloc");
        return -1;
    }
    for (i = 0; i < ops; i++) {
        existing[i] = (i % slots) + 1;
        absent[i] = slots + (i % (65536 - slots)) + 1;
    }
    if (begin_table(slots, 2, 0, 0) != 0) {
        return -1;
    }
    for (i = 1; i <= slots; i++) {
        if (touch_id(i, client) != 0) {
            return -1;
        }
    }
#ifndef MCP_LIMITS_SCALE_EMBEDDED
    {
        double samples[7];
        int rep;
        for (rep = 0; rep < 8; rep++) {
            struct timespec start_ts;
            struct timespec end_ts;
            long long elapsed;
            clock_gettime(CLOCK_MONOTONIC, &start_ts);
            for (i = 0; i < ops; i++) {
                int user = kind == 1 ? absent[i] : existing[i];
                if (kind == 2) {
                    McpAuthResult auth;
                    int retry = 0;
                    const char *reason = NULL;
                    memset(&auth, 0, sizeof(auth));
                    auth.user_id = user;
                    auth.is_pat = true;
                    auth.client_id = client;
                    if (!mcp_limit_reserve(&g_cfg, &auth, &retry, &reason)) {
                        snprintf(scale_err, sizeof(scale_err), "bench reserve %d", user);
                        return -1;
                    }
                    mcp_limit_release(&auth);
                    scale_checksum++;
                } else {
                    McpLimitEntry entry;
                    int found = mcp_limit_inspect(user, "pat", client, &entry) ? 1 : 0;
                    if (found != (kind == 0 ? 1 : 0)) {
                        snprintf(scale_err, sizeof(scale_err), "bench %s user %d", name, user);
                        return -1;
                    }
                    scale_checksum += (unsigned long long)found + 1u;
                }
            }
            clock_gettime(CLOCK_MONOTONIC, &end_ts);
            elapsed = ((long long)end_ts.tv_sec - (long long)start_ts.tv_sec) * 1000000000LL;
            elapsed += (long long)end_ts.tv_nsec - (long long)start_ts.tv_nsec;
            if (rep > 0) {
                samples[rep - 1] = (double)elapsed / (double)ops;
            }
        }
        sort7(samples);
        *ns_out = samples[3];
    }
#else
    *ns_out = 0.0;
#endif
    mcp_limit_probe_stats(NULL, NULL, true);
    for (i = 0; i < ops; i++) {
        int user = kind == 1 ? absent[i] : existing[i];
        if (kind == 2) {
            McpAuthResult auth;
            int retry = 0;
            const char *reason = NULL;
            memset(&auth, 0, sizeof(auth));
            auth.user_id = user;
            auth.is_pat = true;
            auth.client_id = client;
            if (!mcp_limit_reserve(&g_cfg, &auth, &retry, &reason)) {
                snprintf(scale_err, sizeof(scale_err), "probe reserve %d", user);
                return -1;
            }
            mcp_limit_release(&auth);
            scale_checksum++;
        } else {
            McpLimitEntry entry;
            int found = mcp_limit_inspect(user, "pat", client, &entry) ? 1 : 0;
            if (found != (kind == 0 ? 1 : 0)) {
                snprintf(scale_err, sizeof(scale_err), "probe %s user %d", name, user);
                return -1;
            }
            scale_checksum += (unsigned long long)found + 1u;
        }
    }
    mcp_limit_probe_stats(&lookups, &probes, false);
    {
        unsigned long long expect = (unsigned long long)ops;

        if (kind == 2) {
            expect *= 2ull;
        }
        if (lookups != expect) {
            snprintf(scale_err, sizeof(scale_err), "lookups %llu case %s", lookups, name);
            return -1;
        }
    }
    *probe_out = (double)probes / (double)lookups;
    if ((kind == 1 && *probe_out > 5.0) || (kind != 1 && *probe_out > 3.0)) {
        snprintf(scale_err, sizeof(scale_err), "probes %.3f case %s slots %d", *probe_out, name, slots);
        return -1;
    }
    if (kind != 2) {
        McpLimitEntry entry;
        if (touch_id(slots + 1, client) != 0 ||
            mcp_limit_inspect(1, "pat", client, &entry)) {
            snprintf(scale_err, sizeof(scale_err), "lru check slots %d case %s", slots, name);
            return -1;
        }
    }
#ifndef MCP_LIMITS_SCALE_EMBEDDED
    printf("MCP limiter bench: slots=%d case=%s ns_per_op=%.2f probes_per_lookup=%.2f\n",
           slots, name, *ns_out, *probe_out);
#endif
    free(existing);
    free(absent);
    scale_block = NULL;
    scale_block2 = NULL;
    return 0;
}

static int mcp_limits_scale_bench(void) {
    const int slots_list[4] = {128, 1024, 4096, 32768};
    double ns[4][3];
    double probes[4][3];
    int s;
    int kind;

    for (s = 0; s < 4; s++) {
        for (kind = 0; kind < 3; kind++) {
            if (bench_case(slots_list[s], kind, &ns[s][kind], &probes[s][kind]) != 0) {
                scale_fail(scale_err);
                return -1;
            }
        }
    }
    for (kind = 0; kind < 3; kind++) {
        if (probes[3][kind] > probes[0][kind] + 2.0) {
            snprintf(scale_err, sizeof(scale_err), "probe growth case %d %.3f vs %.3f",
                     kind, probes[3][kind], probes[0][kind]);
            scale_fail(scale_err);
            return -1;
        }
#if !defined(MCP_LIMITS_SCALE_EMBEDDED) && defined(__OPTIMIZE__) && !defined(__SANITIZE_ADDRESS__)
        if (ns[3][kind] > (6.0 * ns[0][kind]) + 100.0) {
            snprintf(scale_err, sizeof(scale_err), "time growth case %d %.2f vs %.2f",
                     kind, ns[3][kind], ns[0][kind]);
            scale_fail(scale_err);
            return -1;
        }
#endif
    }
    if (scale_checksum == 0u) {
        snprintf(scale_err, sizeof(scale_err), "checksum dropped");
        scale_fail(scale_err);
        return -1;
    }
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
    return 0;
}

#ifndef MCP_LIMITS_SCALE_EMBEDDED
int main(int argc, char **argv) {
    int skip = 0;
    int rc = 0;

    if (argc > 1 && strcmp(argv[1], "--skip-benchmark") == 0) {
        skip = 1;
    }
    if (mcp_limits_scale_collision() != 0) {
        rc = 1;
    }
    if (rc == 0 && mcp_limits_scale_eviction() != 0) {
        rc = 1;
    }
    if (rc == 0 && mcp_limits_scale_stress() != 0) {
        rc = 1;
    }
    if (rc == 0 && !skip && mcp_limits_scale_bench() != 0) {
        rc = 1;
    }
    mcp_limit_reset();
    mcp_limit_set_clock(NULL);
    return rc;
}
#endif
