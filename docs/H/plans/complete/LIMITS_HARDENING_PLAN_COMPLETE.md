# Hydrogen Limits Hardening (MCP limiter, query timeout warnings, blob leases)

**Date:** 2026-12-31 (PCT)
**Status:** Complete 2026-12-31. Suite `20261231_175116` (Build 2834) is 8,819 pass and 0 fail. Coverage counts match the table: Unity 70,127/90,772 (77.256%), Blackbox 50,802/90,772 (55.967%), Combined 77,327/90,772 (85.188%).
**Target:** Hydrogen MCP, database query cache, Blobs, and their documentation.
**Related:** [MHD Connection Hardening](/docs/H/plans/complete/MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md)

## Resume

The plan is complete and archived. Phases 1 through 4 are done. Leave the work uncommitted unless Andrew asks for a commit. Do not re-open it.

Paths below without a prefix are relative to elements/001-hydrogen/hydrogen/src/. tests/ is relative to elements/001-hydrogen/hydrogen/, and docs/ is relative to the Philement root. Line numbers refer to the working tree at d287ac16f.

## Why

1. `mcp/mcp_limits.c` (line 14) has a fixed table of 128 caller entries per pod and never removes an entry. When it is full, `mcp_limit_slot()` returns -1 and `mcp_limit_reserve()` refuses every new caller with reason concurrency. Every amanapada pod now serves every MCP caller, so this effectively limits the service to about 128 distinct callers until the pods restart. The current lookup and reset also scan the whole array under one global mutex (`mcp/mcp_limits.c` lines 57–110), so a larger table requires an indexed lookup.
2. `database/database_bootstrap.c` reads queries.query_timeout as milliseconds. Values written as if they were seconds (15, 30) therefore give a 1-second engine budget and currently load silently.
3. `blob/blob_quota.c` hard-codes a 30-second cell lease and a 2-second wait.
4. The per-IP connection limits count the direct TCP peer. Behind Traefik or another reverse proxy, every visitor using that proxy counts as one address.

## Rules for every phase

- Hydrogen must not break other deployments. Existing configuration files must load unchanged.
- Every change is generic. Do not name amanapada, trees, Traefik, or any database engine in C logic. The database lease continues to pass the existing QueryRef parameters.
- Keep C changes generic and minimal. No Lua or application behavior moves into C, and this plan needs no Lua change.
- Follow [INSTRUCTIONS.md](/docs/H/INSTRUCTIONS.md): no goto, no static functions in src/, every helper declared in a header, `log_this` for logs. If the static-function gate asks for a new file-scope state variable, add that one name by hand to tests/.static-baseline.txt.
- Do not use Python. Do not add a database migration or a QueryRef.

## Phase index

| Phase | Priority | Scope | Status |
| --- | --- | --- | --- |
| 1 | Top | Configurable MCP limiter table with idle and LRU eviction; docs | Complete |
| 2 | Small | Warning for queries with a timeout under 1000 ms; docs | Complete |
| 3 | Low | Configurable blob cell lease and wait; docs | Complete |
| 4 | Documentation | Proxy connection-limit documentation and consistency with the MHD plan | Complete |

## Configuration

| JSON key | Type | Default | Minimum | Maximum | Meaning |
| --- | --- | ---: | ---: | ---: | --- |
| `MCP.LimiterSlots` | integer | 32768 | 128 | 65536 | Entries in the per-process MCP caller table |
| `Blobs.CellLockLeaseSeconds` | integer | 30 | 5 | 3600 | Seconds before a newly acquired blob cell lease expires |
| `Blobs.CellLockWaitMs` | integer | 2000 | 0 | 60000 | Milliseconds a writer retries a busy blob cell lease; 0 tries once |

All three are optional and restart-only. Range checks are inclusive. An omitted key uses its default. A present key must be a JSON integer within range: reject null, strings (including numeric strings), booleans, floating-point numbers such as 32768.0, and out-of-range integers. Do not clamp, except for the temporary linear-scan fallback in 1.7a. Validate even when the subsystem is disabled, as the surrounding loaders do. Only these new keys get this strict check.

The blob section is named **Blobs** (plural), and Hydrogen calls the protected scope a **cell**. A deployment may bind a cell to a tree through the database setting BlobCell. The lease is keyed by database and cell, and `blob_cell_lock_take()` does not receive a store, so the two lease settings belong directly under Blobs, not under each `Blobs.Stores`[] entry. Do not add aliases under a `Blob` section or under names beginning with `TreeLock`.

### Shared strict loader

Declare in `config/config_utils.h`. The body is `config/config_bounded.c` because `config_utils.c` was already at the 1000-line cap:

```c
bool config_process_bounded_int(json_t *root, const char *section, const char *key,
                                int min, int max, int *out);
```

1. If root is NULL, or root[section] is absent or not an object, skip to step 3 with the existing value. The caller already validates the section.
2. If the key is present, check `json_is_integer()` and compare the `json_int_t` value with min and max **before** casting to int. On failure, log one error and return false without changing *out.
3. Call `process_config_value()` with CONFIG_TYPE_INT and the path section.key, so the existing debug log at load time still runs, and return its result. Build the path in a local char[96]; all paths passed here are fixed and shorter than that.

Error, SR_CONFIG, LOG_LEVEL_ERROR:

```text
%s must be an integer from %d to %d
```

Arguments: the full path, minimum, maximum. Example: `MCP.LimiterSlots` must be an integer from 128 to 65536.

PROCESS_INT alone is not sufficient because it silently keeps the default for a non-integer and casts large integers to int (`config/config_utils.c`, CONFIG_TYPE_INT).

### JSON schema

Update tests/artifacts/hydrogen_config_schema.json, which Test 93 uses. That schema currently has no top-level MCP or Blobs section. Add the following under properties. Use additionalProperties: true and no required list so existing configurations and other keys remain valid. If either section exists when this is implemented, merge these entries into it without closing the section to other keys.

```json
{
  "MCP": {
    "type": "object",
    "additionalProperties": true,
    "properties": {
      "LimiterSlots": {
        "type": "integer",
        "default": 32768,
        "minimum": 128,
        "maximum": 65536,
        "description": "Per-process MCP caller limiter entries, indexed by a hash table. About 80 fixed bytes per entry plus the client string; default 32768 uses about 3.7 MiB when full with 36-character client ids. Restart required."
      }
    }
  },
  "Blobs": {
    "type": "object",
    "additionalProperties": true,
    "properties": {
      "CellLockLeaseSeconds": {
        "type": "integer",
        "default": 30,
        "minimum": 5,
        "maximum": 3600,
        "description": "Seconds before a newly acquired blob cell write lease expires. Use the same value on every replica. Restart required."
      },
      "CellLockWaitMs": {
        "type": "integer",
        "default": 2000,
        "minimum": 0,
        "maximum": 60000,
        "description": "Milliseconds to retry a busy blob cell write lease. 0 tries once. Restart required."
      }
    }
  }
}
```

### Example configuration

```json
{
  "MCP": {
    "LimiterSlots": 32768
  },
  "Blobs": {
    "CellLockLeaseSeconds": 30,
    "CellLockWaitMs": 2000
  }
}
```

## Phase 1: MCP limiter table

### Goal

Each MCP process tracks 32768 callers by default, removes idle callers, and admits a new caller by evicting the least recently used caller that has no request in flight.

### Entry gate

None. Approved.

### Current behavior

- `mcp/mcp_limits.c`: McpLimitSlot, `mcp_limit_slots`[128], `mcp_limit_lock`.
- The key is (`user_id`, kind, client): auth user, `mcp_limit_kind`(auth), and auth client id. With `MCP.ConnectionLimitScope` = "account", the client part is empty.
- `mcp_limit_applies()` leaves limiting off when both ConnectionMaxInFlight and ConnectionRatePerMinute are 0, or when the user id is not positive.
- The token bucket refills at ConnectionRatePerMinute tokens per 60000 ms. Burst defaults to the per-minute rate.
- `mcp_limit_release()` finds the entry again by key and decrements `in_flight`. `mcp_auth_result_cleanup()` in `mcp/mcp_auth.c` calls it.
- `mcp/mcp_http.c` (around line 765) turns a refused reservation into HTTP 429 through `mcp_limit_rate_body()` and `mcp_queue_auth_json()`.
- `mcp/mcp.c`: `mcp_init_state()` and `mcp_shutdown()` call `mcp_limit_reset()`.

### Work items

#### 1.1 Configuration fields and loading

- [x] In `config/config_mcp.h`, add after int ConnectionRateBurst:

```c
int LimiterSlots;
```

Add these constants above the struct in the same header:

```c
#define MCP_LIMITER_SLOTS_DEFAULT 32768
#define MCP_LIMITER_SLOTS_MIN 128
#define MCP_LIMITER_SLOTS_MAX 65536
```

- [x] In `config/config_mcp.c`, `mcp_config_apply_defaults()` sets config->LimiterSlots = MCP_LIMITER_SLOTS_DEFAULT. `config/config_defaults.c` already calls this function.
- [x] In `load_mcp_config()`, after reading OverloadStatus and before line 301, add:

```c
success = success && config_process_bounded_int(root, "MCP", "LimiterSlots",
              MCP_LIMITER_SLOTS_MIN, MCP_LIMITER_SLOTS_MAX, &mcp->LimiterSlots);
```

- [x] In `dump_mcp_config()`, after the ConnectionRateBurst line (line 465), add an SR_CONFIG_CURRENT, LOG_LEVEL_DEBUG line: "  LimiterSlots: %d".
- [x] No cleanup is needed for an integer.

#### 1.2 Data structures

Replace MCP_LIMIT_SLOTS and the static array in mcp/mcp_limits.c. Keep the struct private to that file.

```c
#define MCP_LIMIT_RATE_WINDOW_MS 60000LL
#define MCP_LIMIT_IDLE_MS 600000LL
#define MCP_LIMIT_SWEEP_MS 60000LL
#define MCP_LIMIT_WARN_MS 60000LL

typedef struct McpLimitSlot {
    char *client;              /* owned copy; NULL means the slot is free */
    double tokens;
    long long last_ms;         /* existing token refill clock */
    long long active_ms;       /* last activity, for idle eviction */
    int user_id;
    unsigned int hash;         /* folded 32-bit key hash */
    int in_flight;             /* existing concurrency count */
    int active_requests;       /* every accepted request not yet released */
    int prev;                  /* LRU: toward most recent, -1 = none */
    int next;                  /* LRU: toward least recent; also free-list link */
    char kind[16];
} McpLimitSlot;

static McpLimitSlot *mcp_limit_slots = NULL;
static int *mcp_limit_index = NULL;  /* hash cell -> stable slot index, -1 = empty */
static unsigned int mcp_limit_mask = 0;
static int mcp_limit_capacity = 0;
static int mcp_limit_used = 0;
static int mcp_limit_head = -1;      /* most recently used */
static int mcp_limit_tail = -1;      /* least recently used */
static int mcp_limit_free = -1;
static long long mcp_limit_idle_ms = MCP_LIMIT_IDLE_MS;
static long long mcp_limit_last_sweep_ms = 0;
static bool mcp_limit_warned = false;
static long long mcp_limit_last_warn_ms = 0;
static unsigned long long mcp_limit_lru_evictions = 0;
static unsigned long long mcp_limit_idle_evictions = 0;
static unsigned long long mcp_limit_warnings_suppressed = 0;
static unsigned long long mcp_limit_lookup_calls = 0;   /* test instrumentation */
static unsigned long long mcp_limit_lookup_probes = 0;  /* test instrumentation */
/* existing: static pthread_mutex_t mcp_limit_lock = PTHREAD_MUTEX_INITIALIZER; */
```

Replace every read or write of the former used field with a check or change of client. strdup("") returns an allocated empty string, so an empty client still marks a used slot. A removed slot sets client to NULL.

##### Hash function and size

- Hash key: (user_id, kind, client), preserving the current key and the account and account_client scopes.
- Use 64-bit FNV-1a: offset 14695981039346656037ULL, prime 1099511628211ULL. For each byte, compute hash = (hash ^ byte) * prime in unsigned 64-bit arithmetic.
- Feed user_id as four bytes, least significant byte first, converted through unsigned int. Then feed the first bytes of kind, up to 15 bytes or NUL, followed by one 0 separator byte. Then feed every client byte. Store kind with the same 15-byte snprintf truncation as today. NULL kind and NULL client are equivalent to "". All kinds produced by mcp_limit_kind() are at most 12 bytes.
- Fold to 32 bits: h = (unsigned int)(hash ^ (hash >> 32)).
- **Open addressing with linear probing.** Allocate H hash cells, where H is the smallest power of two greater than or equal to 2 * MCP.LimiterSlots effective capacity. Each cell is a 4-byte int holding a slot index, or -1 when empty.
- **Load factor:** used / H is never greater than **0.5**, because there are at most capacity stored slots and no tombstones. At the default, capacity is 32768 and H is 65536. There is always at least one empty cell, so every unsuccessful lookup terminates.
- Declare unsigned int mcp_limit_hash(int user_id, const char *kind, const char*client) in mcp/mcp_limits.h for collision tests.

##### Lookup, insertion, and deletion

```text
lookup(key):
    h = hash(key)
    pos = h & mask
    loop at most H times:
        s = index[pos]
        if s == -1: return -1
        if slots[s].hash == h
           and slots[s].user_id == user_id
           and strcmp(slots[s].kind, kind) == 0
           and strcmp(slots[s].client, client) == 0:
            return s
        pos = (pos + 1) & mask
    return -1

insert(s):
    pos = slots[s].hash & mask
    while index[pos] != -1:
        pos = (pos + 1) & mask
    index[pos] = s

delete(s):                      # backward-shift deletion; no tombstones
    find hole by probing from slots[s].hash & mask until index[hole] == s
    loop:
        index[hole] = -1
        j = hole
        loop:
            j = (j + 1) & mask
            if index[j] == -1: return
            home = slots[index[j]].hash & mask
            # home lies cyclically in (hole, j]:
            if hole <= j:
                between = hole < home and home <= j
            else:
                between = hole < home or home <= j
            if not between:
                index[hole] = index[j]
                hole = j
                break
```

All probe increments wrap with the mask. Backward shifting changes only hash-index cells; it never moves an McpLimitSlot, so LRU and free-list links remain valid. Duplicate keys are excluded because reservation looks up the key before inserting, under the same lock. Compute the hash once per public operation and reuse it.

##### Cooperation with the LRU list

- Each allocated slot has intrusive prev and next indexes. head is most recent; tail is least recent.
- Free slots use their next field as a separate free list. A slot is never in both lists.
- **Create:** copy the client string, choose and remove a victim if necessary, pop the free list, initialize the slot, insert its index into the hash table, and push it onto the LRU head.
- **Touch:** on every reserve or release for an existing caller, unlink the slot from the LRU list and push it onto the head. If it is already the head, do nothing. Do not change the hash table.
- **Remove:** delete the slot from the hash table with backward shifting, unlink it from the LRU list in O(1), free its client string, zero the slot, push it onto the free list, and decrement used. Idle expiration and LRU eviction use this same remove helper.
- **Release:** look up the key in the hash table. An active entry cannot be evicted, and backward shifting does not move slots, so the release always reaches the original entry.
- **Idle sweep:** walk backward from tail. Remove an entry if it is idle-expired and has no active requests. Skip an expired entry that still has active requests. Stop at the first entry whose age is less than mcp_limit_idle_ms: all entries closer to the head are at least as recent. Save prev before removing an entry.
- **LRU victim:** walk backward from tail and choose the first entry with no active requests. Store the link before removal.

Normal hit, insertion, touch, and release are expected O(1), including lock time. In the worst case, a victim or idle search walks past many active entries; with 32768 slots this is bounded by the table size. Do not scan the full table on every request.

##### Locking

Use the existing single mcp_limit_lock for the hash table, LRU list, free list, counters, and lifecycle. Do not add lock striping or a reader-writer lock: one mutex keeps lookup, eviction, token consumption, and counter updates atomic, and the critical section is short. Hashing the input may happen before taking the lock, but every access to shared table state occurs while holding it. Never allocate the table arrays or resize them during normal requests.

##### Memory

The compact layout above is 72 bytes per slot on 64-bit Linux. The hash index adds 8 bytes per slot when capacity is a power of two, for **80 fixed bytes per slot**, plus the client string. Add a 64-bit compile-time check: _Static_assert(sizeof(McpLimitSlot) == 72, "update MCP limiter memory documentation"). This is somewhat above the rough 60-byte estimate because the slot also tracks eviction and recency.

| Capacity | Hash cells | Fixed memory at 80 bytes/slot | With 36-character client strings (37 bytes including NUL) |
| ---: | ---: | ---: | ---: |
| 128 | 256 | 10,240 bytes (10 KiB) | 14,976 bytes (about 14.6 KiB) |
| 4096 | 8192 | 327,680 bytes (320 KiB) | 479,232 bytes (468 KiB) |
| **32768 (default)** | **65536** | **2,621,440 bytes (2.5 MiB)** | **3,833,856 bytes (about 3.66 MiB) per pod** |
| 65536 (maximum) | 131072 | 5,242,880 bytes (5 MiB) | 7,667,712 bytes (about 7.31 MiB) per pod |

Fixed memory is allocated at MCP startup. Client strings are allocated only for stored callers; longer client ids and allocator overhead increase usage. At the default, five or six fully populated pods use about 18.3–21.9 MiB in total by the estimate above. For a non-power-of-two capacity, hash cells round up to the next power of two, so index memory is less than 16 bytes per slot. Both arrays are allocated together at startup and never grow while serving.

#### 1.3 Lifecycle

Declare these in `mcp/mcp_limits.h`:

```c
/* Replace the table while no request is running. 0 selects the default. */
bool mcp_limit_init(int slots);
/* Allocate before listening if the table does not exist. */
bool mcp_limit_ensure(const MCPConfig *cfg);
void mcp_limit_set_clock(long long (*clock_fn)(void));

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

void mcp_limit_snapshot(McpLimitSnapshot *out);
/* Test instrumentation. validate() checks all hash, LRU, and free-list invariants. */
bool mcp_limit_validate(void);
void mcp_limit_probe_stats(unsigned long long *lookups, unsigned long long *probes,
                           bool reset);
bool mcp_limit_inspect(int user_id, const char *kind, const char *client,
                       McpLimitEntry *out);
```

- [x] `mcp_limit_init`(slots): under the lock, free any existing table and all client strings, reset all state listed above, and allocate. 0 means 32768, which covers zero-initialized configs in tests. Any other value outside 128–65536 returns false without allocating a larger or smaller table, after leaving the table unallocated. Compute H as specified in 1.2 and allocate the slot array and H hash cells with calloc. If either fails, free the other, leave both NULL, and reset capacity and mask to 0. Set every hash cell to -1 and set mcp_limit_mask to H - 1. Initialize free list so index 0 is taken first (next of i is i + 1, last is -1). Set `mcp_limit_last_sweep_ms` to the current time.
- [x] `mcp_limit_ensure`(cfg): under the lock, return true if already allocated. Otherwise allocate with cfg->LimiterSlots, or 32768 if cfg is NULL. Use the same internal allocation helper as `mcp_limit_init()`, which also takes no nested lock.
- [x] `mcp_limit_reset()`: free every client string and both arrays, and reset all table, counter, and warning state. Preserve the test clock hook. Repeated reset is safe.
- [x] `mcp/mcp_http.c`, `mcp_start_listen()`: after the existing `mcp_fill_bind_addr()` check and before setting `mcp_http_cfg` and calling MHD_start_daemon(), call `mcp_limit_ensure`(cfg). If it fails, log the startup error below and return false. This covers both normal launch and direct starts. If this call created the table and a later step of `mcp_start_listen()` fails, call `mcp_limit_reset()` before returning. `launch/launch_mcp.c` already calls `mcp_shutdown()` when listening fails.
- [x] When `MCP.Enabled` is false, `launch/launch_mcp.c` skips MCP startup; allocate nothing.
- [x] Allocate at startup even if connection limits are currently off. Capacity is fixed until restart.
- [x] Fallback for direct callers and existing unit tests: if `mcp_limit_reserve()` finds no table, allocate it under the lock from the cfg passed in that call. Production startup always allocates first. An already allocated table is never resized by a later cfg.
- [x] Shutdown order stays as in `mcp/mcp.c`: stop listening, clear dispatch hooks, shut down sessions, then `mcp_limit_reset()`. Do not free the table in `mcp_stop_listen()`, because outstanding requests may still release their limits.

Startup log, SR_MCP, LOG_LEVEL_STATE, once per successful allocation:

```text
MCP limiter initialized: slots=%d
```

Startup error, SR_MCP, LOG_LEVEL_ERROR:

```text
Cannot listen: MCP limiter allocation failed for %d slots
```

The error's slot count is the requested capacity, or 32768 when the cfg value is 0.

#### 1.4 Idle expiration

The token bucket refills over **60 seconds**, so literal twice-the-window would be 120 seconds. The requested approximate duration is 10 minutes. Use **10 minutes**, the longer and safer of the two readings.

```text
idle_ms = 600000
if rate > 0:
    burst = ConnectionRateBurst > 0 ? ConnectionRateBurst : ConnectionRatePerMinute
    refill_ms = ceil(burst * 60000 / rate)
    idle_ms = max(600000, refill_ms)
```

The extension matters only when the burst is much larger than the per-minute rate (allowed values go up to burst 10000 and rate 1). It ensures idle eviction never removes a bucket that has not fully refilled. Compute it with 64-bit integers:

```c
((long long)burst * 60000LL + (long long)rate - 1LL) / (long long)rate
```

An entry is idle-expired when `active_requests` == 0 and now - `active_ms` >= `idle_ms`. At 599,999 ms it stays; at 600,000 ms it expires. If now <= `active_ms`, it is not expired.

Removal timing:

1. At the start of each applicable mcp_limit_reserve(), update mcp_limit_idle_ms from the current cfg using the formula above (mcp_limit_init() initializes it to 600000). If now - mcp_limit_last_sweep_ms >= 60000, sweep backward from the LRU tail as specified in 1.2. Remove idle-expired entries and set the last sweep time to now. If the clock moved backward, only reset the last sweep time.
2. If a lookup finds an existing entry that is already idle-expired, treat it as a new entry: clear its tokens and `last_ms` in place, keeping its client string. It is not an LRU eviction.
3. When a new caller needs a slot and no free slot remains, scan immediately and remove all idle-expired entries before choosing an LRU victim.
4. No background thread.

#### 1.5 Reservation, LRU, and release

Existing public functions keep their signatures. `mcp_limit_reserve()` holds `mcp_limit_lock` for the whole operation, from lookup through consuming a token and incrementing counters.

For an applicable request, under the lock:

1. Read now = `mcp_limit_now_ms()`. Ensure the table exists. Run the periodic sweep if due.
2. Look up the key in the hash index.
3. If absent, copy the client string with strdup() first. If that fails, return the failure described below and leave every existing entry unchanged.
4. If the free list is empty, sweep idle-expired entries.
5. If it is still empty, walk from `mcp_limit_tail` through prev and choose the first entry with **`active_requests` == 0**. Remove that entry from the hash and LRU lists, free its client string, return its index to the free list, and increment `mcp_limit_lru_evictions`.
6. If every entry has active requests, free the new client string and return the existing concurrency refusal. This is the only capacity case that can refuse a new caller, because an in-flight entry must never be evicted. Do not allocate extra slots beyond the configured cap.
7. Take a free index and initialize the new entry: used = true, key fields, copied client, all counters and token fields 0.
8. For both existing and new entries, set `active_ms` to now (unless the clock moved backward, in which case keep the previous value), and move the entry to the LRU head. Do this for refused attempts too, so a caller that keeps sending requests cannot let its depleted bucket expire through idle eviction. Refused attempts do not increment counters.
9. Apply the unchanged concurrency and rate checks.
10. On acceptance, increment `active_requests` always, increment `in_flight` only when `max_in_flight` > 0, and set auth->`limit_held` = true, as today.
11. Unlock, then emit any pending warning and return.

`mcp_limit_release()`:

- Keep the existing early return and the existing method of deriving the key from `app_config` and auth.
- Under the lock, find the entry. If it exists and `active_requests` > 0, decrement `active_requests`. If `in_flight` > 0, decrement `in_flight`.
- If an active request was released, update `active_ms` and move the entry to the LRU head, so idle time starts when the request finishes.
- Unlock and set auth->`limit_held` = false. A second release of the same auth result remains a no-op.
- `active_requests` is separate because today's rate-only mode (ConnectionMaxInFlight == 0) still sets `limit_held` but does not increment `in_flight`. Those requests are also protected from eviction. Do not use `active_requests` to enforce the concurrency limit.

`mcp_limit_slot()` remains declared for existing linkage. Keep its signature and its rule that the caller holds `mcp_limit_lock`. Make it perform lookup only when create is false; when create is true, have it implement the insertion steps. If its signature is awkward for passing warning data, introduce a new declared helper `mcp_limit_slot_locked()` with the extra parameters and make `mcp_limit_slot()` call that helper. A create=false lookup on an unallocated table returns -1.

LRU tradeoff to document: evicting a non-expired caller because the table is full discards that caller's token bucket. If that caller returns, it starts with a full bucket. Idle eviction does not have this effect because of the refill rule above. Do not fail open when memory allocation fails.

Suggested internal helpers, each non-static and declared in `mcp/mcp_limits.h`: `mcp_limit_clear_locked`, `mcp_limit_allocate_locked`, `mcp_limit_hash`, `mcp_limit_find_locked`, `mcp_limit_unlink_locked`, `mcp_limit_touch_locked`, `mcp_limit_remove_locked`, `mcp_limit_sweep_locked`, `mcp_limit_note_warning_locked`. Use one consistent naming scheme; the testable public contract is the declarations in 1.3.

#### 1.6 Warnings and thread safety

Use one warning for all pressure conditions, at most once per 60 seconds per process. The operation that fills the table emits at most one warning line; continued pressure within the next 60 seconds emits none. Normal idle eviction does not log.

| reason | Trigger |
| --- | --- |
| high | Inserting a new caller raises usage to at least 90% of capacity: used *10 >= capacity* 9 |
| full | Inserting a new caller makes used == capacity without an LRU eviction |
| lru | A new caller evicted a non-expired LRU entry |
| exhausted | A new caller found every entry with active requests |
| memory | strdup() failed, or the lazy runtime allocation failed |

If several apply to one operation, choose in this order: memory, exhausted, lru, full, high. Evaluate only when inserting or failing to insert a new caller; requests from existing callers do not trigger pressure warnings.

SR_MCP, LOG_LEVEL_ALERT (Hydrogen has no separate warning level):

```text
MCP limiter pressure: reason=%s used=%d capacity=%d lru_evictions=%llu suppressed=%llu; consider raising MCP.LimiterSlots
```

`lru_evictions` is cumulative since initialization. suppressed is the number of pressure events not logged since the previous warning; reset it after emitting. The first event always logs. After that, log when now - `mcp_limit_last_warn_ms` >= 60000. No timer emits a trailing warning. Do not log user ids, client ids, or tokens.

Thread safety requirements:

- All reads and writes of table state, including the clock hook, snapshots, initialization, sweeps, and warnings state, occur under `mcp_limit_lock`. The mutex is not recursive.
- Public functions lock once. Helpers ending in _locked require the caller to hold the lock and never lock or unlock it.
- No pointer or index into the table escapes to a request. Release continues to look up by key; because active entries cannot be evicted, that key still identifies the same entry.
- Copy any warning into a local struct while holding the lock, and call `log_this()` for request-path warnings **after** unlocking, on every return path. A single cleanup is not required; use a local exit flag or emit at each existing return. Do not use goto.
- Startup, initialization, and shutdown must occur while no request can use the table. Starting the daemon after allocation establishes this at startup.
- Keep free-list, hash-table, and LRU invariants: every used slot appears exactly once in the hash table and in the LRU list, and is reachable by probing from its home cell; every unused slot is in the free list; used equals the number of occupied hash cells and the LRU list length; there are no tombstones.

Metrics: add no exported HTTP or MCP status metrics. `mcp_limit_snapshot()` and `mcp_limit_inspect()` are for tests. Existing `mcp_stats_inc_auth_rejected`(MCP_AUTH_REJECT_RATE) behavior stays unchanged.

#### 1.7 Clock seam

Change `mcp_limit_now_ms()` so that, when a test clock is installed, it returns that clock. Otherwise it keeps CLOCK_MONOTONIC and returns 0 on failure. `mcp_limit_set_clock`(NULL) restores the real clock. Set the hook only while no other thread is using the limiter. The function may be called both inside and outside the lock, so read the hook directly rather than taking the mutex again.

#### 1.7a Fallback if the hash table ships later

Ship the hash table and the 32768 default together by preference. If a build that adds configurable MCP.LimiterSlots is released before the hash table, that intermediate build must enforce the following while mcp_limit_slot() still uses a linear scan:

- Default MCP.LimiterSlots is **4096**.
- The effective capacity is capped at **4096**. The JSON loader continues to accept 128–65536, so a configuration prepared for the final version still loads. If the requested value is above 4096, allocate 4096 and log one warning at startup.
- Apply the cap in the single allocation path, covering listener startup, direct initialization, and lazy allocation. Also keep the config default at 4096 in that intermediate build.
- Startup warning, SR_MCP, LOG_LEVEL_ALERT:

```text
MCP limiter slots capped at 4096 while linear lookup is in use (requested %d)
```

- The intermediate schema, config dump, and documentation must show default 4096 and state the temporary effective maximum of 4096. The config dump shows the effective capacity.
- Keep idle eviction, LRU eviction, in-flight protection, and the pressure warning in the intermediate build.
- Add an intermediate Unity test: omitted configuration allocates 4096; requested 128 allocates 128; requested 32768 and 65536 allocate 4096 and log exactly one cap warning.
- When the hash table ships, remove the cap and its warning, restore default 32768, and run all Phase 1 tests. The linear implementation must never run with more than 4096 slots.

### Unit tests

Create tests/unity/src/mcp/mcp_limits_test_eviction.c (check that the name is unique). Follow tests/unity/src/mcp/mcp_auth_test_validate_bearer.c: include <src/hydrogen.h>, <unity.h>, config and limiter headers, and <unity/mocks/mock_logging.h>; define setUp(), tearDown(), forward declarations, and RUN_TEST calls in main().

Fixture:

- static McpLimitSlot is private, so inspect state only through `mcp_limit_snapshot()` and `mcp_limit_inspect()`.
- setUp(): reset the limiter, set a fake clock to 1000000, zero and initialize an MCPConfig with `mcp_config_apply_defaults()`, set ConnectionMaxInFlight = 2, ConnectionRatePerMinute = 0, and call `mcp_limit_init`(128). Reset mock logging.
- tearDown(): `mcp_limit_reset()`, restore the real clock, `cleanup_mcp_config()`.
- Helper `make_auth`(i): zero an McpAuthResult, set `user_id` = i and `is_pat` = true, and set `client_id` to a test-owned string. Use separate auth results for simultaneously held requests.
- In several tests, use rate-only mode (ConnectionMaxInFlight = 0, ConnectionRatePerMinute = 10000) to create entries, releasing each one immediately, so entries are not left active.
- Helper touch(i) reserves and immediately releases caller i.

| Test | Steps and assertions |
| --- | --- |
| `test_limiter_lifecycle` | Reset. Check snapshot capacity 0. `mcp_limit_ensure`(NULL) gives 32768. A second ensure with a different cfg keeps 32768 and existing entries. Init with 128 and 65536 succeeds. Init with 127 and 65537 returns false. Two resets are safe. Reset, then a direct reserve uses cfg.LimiterSlots. |
| `test_limiter_default_exceeds_old_limit` | Init 0. In rate-only mode, touch 32768 distinct callers and assert every one succeeds. Snapshot: capacity 32768, used 32768, `lru_evictions` 0. Caller 1 is still present. Touch caller 32769: success, used 32768, `lru_evictions` 1, caller 1 absent. |
| `test_limiter_fill_and_idle_evict` | Touch callers 1–128. Advance 599999 ms. Inspect all: still 128. Touch caller 129: it succeeds and evicts caller 1 by LRU. Reset and reinit 128. Touch 1–3. Advance 600000 ms. Touch caller 200. Snapshot shows only caller 200 and `idle_evictions` 3, `lru_evictions` 0. |
| `test_limiter_expired_same_caller_refreshes` | Init at time 1000000 and touch caller 1. Set time to 1599999 and touch caller 2; this runs the periodic sweep and keeps caller 1. Set time to 1600000: caller 1 has expired but no periodic sweep is due. Touch caller 1. Caller 1 exists, used is 2, `idle_evictions` is 1, and `lru_evictions` is 0. An in-place refresh of an expired caller counts as one idle eviction. |
| `test_limiter_lru_order` | Touch callers 1–128 in order, then touch caller 1 again. Touch caller 129: caller 2 is gone; callers 1 and 3 remain. Touch caller 130: caller 3 is gone. |
| `test_limiter_refused_attempt_updates_lru` | Rate 1, burst 1. Touch callers 1–128. Caller 1's next reserve is refused with rate. Touch caller 129. Caller 2 is evicted, caller 1 remains, and caller 1 is still refused for rate. |
| `test_limiter_extended_refill` | Rate 1, burst 20, so a full refill takes 1200000 ms. Touch caller 1. Advance 1199999 ms and touch caller 2: caller 1 remains. Advance 1 ms and fill callers 3–128: caller 1 remains, because a new caller sweeps only when the free list is empty. Touch caller 129: caller 1 is gone and `idle_evictions` is 1. |
| `test_limiter_inflight_protected` | With ConnectionMaxInFlight 2, hold two requests for caller 1 and one for caller 2. Touch callers 3–128 and release each. Touch caller 129: caller 3 is evicted; callers 1 and 2 remain. Reset and reinit 128. Hold caller 1, then hold caller 2. Advance 600000 ms and touch caller 3: callers 1 and 2 remain. Release one request of caller 1: `in_flight` and `active_requests` are 1. Release the other: both are 0. Release it again: nothing changes. |
| `test_limiter_rate_only_active_protected` | Rate 10000, ConnectionMaxInFlight 0. Reserve caller 1 and do not release it. Its `in_flight` is 0 and `active_requests` is 1. Touch and release callers 2–128. Touch caller 129. Caller 1 remains and caller 2 is evicted. Release caller 1; `active_requests` becomes 0. |
| `test_limiter_release_restarts_idle_time` | Hold caller 1. Advance 700000 ms and release caller 1. Advance 599999 ms and touch caller 2: caller 1 remains. Advance 60000 ms and touch caller 3: caller 1 is gone. |
| `test_limiter_all_active` | Hold one request each for callers 1–128. Caller 129 is refused: reason concurrency, `retry_after` 1, `limit_held` false. Used remains 128 and all 128 entries remain. Release caller 64. Caller 129 now succeeds and caller 64 is evicted. |
| `test_limiter_key_identity` | Same user with two client ids creates two entries. Same user and client with different auth kinds creates separate entries. With ConnectionLimitScope account, two client ids for one user share one entry. Null client and empty client share one entry. |
| `test_limiter_429_unchanged` | With ConnectionMaxInFlight 1, hold caller 1. A second request for caller 1 returns false, reason concurrency, `retry_after` 1. `mcp_limit_rate_body()` returns exactly {"error":"rate_limited","reason":"concurrency","`retry_after`":1}. Release caller 1. Switch to rate 1, burst 1. Touch caller 2. Caller 2's next request returns reason rate, `retry_after` 60, and body {"error":"rate_limited","reason":"rate","retry_after":60}. Advance 60000 ms: caller 2 succeeds. With both limits 0, reserve succeeds and creates no entry. |
| `test_limiter_warning_rate_limited` | Touch callers 1–115: no pressure warning (115/128 is under 90%). Touch caller 116: one warning with reason=high used=116 capacity=128. Reset mock logging. Touch callers 117–128 and then 129: no further pressure warning, and `warnings_suppressed` is 13. Advance 59999 ms and touch caller 130: still no warning. Advance 1 ms and touch caller 131: one warning with reason=lru and suppressed=14, at LOG_LEVEL_ALERT. The warning contains no client string. |
| `test_limiter_allocation_failure` | Use the fault hook below. Fail calloc for the first array, then the second: `mcp_limit_init`(128) returns false and capacity is 0. Reinit normally and fill 128 callers. Fail the next strdup and reserve a new caller: refused with reason concurrency, `retry_after` 1, and every existing caller remains. |
| `test_limiter_concurrent` | Hold caller 10000 throughout. Start 8 threads with `pthread_create`. Each thread performs 2000 iterations: reserve and release callers chosen from 1–300, and contend on shared caller 20000. Use a mutex to record that shared caller 20000 never has more than ConnectionMaxInFlight (2) accepted requests at once. Refusals are allowed for the shared caller. Join all threads. Caller 10000 is still held with `in_flight` 1. Release it. Snapshot used <= 128 and `active_requests` == 0. Worker threads must not call Unity assertions; store failures in per-thread fields and assert after joining. |

Add one small fault hook for the allocation test, because the global mock allocator is enabled only for selected test builds:

```c
/* 0 = none, 1 = fail the slot array, 2 = fail the hash index array,
 * 3 = fail the next client string copy. One-shot; resets itself to 0. */
void mcp_limit_set_alloc_failure(int failure);
```

`mcp_limit_reset()` clears this hook. The test sets the hook after reset or initialization, as needed.

#### 1.8 Existing tests to extend

- [x] tests/unity/src/config/config_mcp_test_load_mcp_config.c: assert the default 32768 in `test_load_mcp_config_null_root()`. Add `test_load_mcp_config_limiter_slots()`: load 128, 1024, and 65536 successfully; reject -1, 0, 127, 65537, 4294967296, "32768", 32768.5, true, and null, checking `mock_logging_message_contains("MCP.LimiterSlots must be an integer from 128 to 65536")`. Reload with {} after a custom value and assert 32768. Call `dump_mcp_config()` and assert the dump contains LimiterSlots: 32768.
- [x] tests/unity/src/mcp/mcp_http_test_start_listen.c: in `test_mcp_start_listen_success_pool()`, set cfg.LimiterSlots = 256 and assert the limiter snapshot capacity is 256 before any request. Add a test that the fault hook makes `mcp_start_listen()` return false and leaves no daemon. Add a test that a bind failure after limiter allocation leaves capacity 0. Call `mcp_limit_reset()` in that file's tearDown().
- [x] Keep tests/unity/src/mcp/mcp_auth_test_validate_bearer.c (`test_limits_inert_concurrency_and_rate`), tests/unity/src/mcp/mcp_dispatch_test_submit_protocol.c (`test_mcp_dispatch_overload_429_releases_limit`), and tests/unity/src/mcp/mcp_auth_test_validate_bearer_pat.c passing unchanged.

#### 1.8a Collision, stress, and microbenchmark tests

- [x] Create tests/unity/standalone/mcp_limits_scale.c, a standalone C test program for the real src/mcp/mcp_limits.c. Put its test cases behind functions and include that file from a new Unity test, tests/unity/src/mcp/mcp_limits_test_scale.c, with MCP_LIMITS_SCALE_EMBEDDED defined to exclude the standalone main() and stubs. The Unity file registers one RUN_TEST for each case. The standalone program defines AppConfig *app_config = NULL and a no-op log_this() matching src/logging/logging.h. Both builds use the same cases. Initialize MCPConfig directly to zero values and set the limiter fields, so neither build needs extra config setup in the standalone program.
- [x] Implement mcp_limit_validate() and mcp_limit_probe_stats() under mcp_limit_lock. Count one probe for each hash cell examined by a lookup. These counters are internal and are not exported metrics.

**Collision and deletion test.** Init 128 slots (256 hash cells). Using mcp_limit_hash(), find four distinct users A, B, C, and D whose homes are cell 255, so their probes wrap to cells 0, 1, and 2. Insert A, B, C, and D, then fill the remaining 124 slots with other callers. Hold requests for every caller except B and insert a new caller: B is evicted, and A, C, and D are still found. Release all held requests. Repeat by evicting A, the start of the wrapped cluster, then C. After each step call mcp_limit_validate(). Finally advance 600000 ms, insert a fresh caller to trigger a sweep, and assert that only the fresh caller remains and the hash table is empty except for that caller. Repeat the collision test with capacity 300, which is not a power of two.

**Eviction correctness at 32768.** Init 32768 and fill it with ConnectionMaxInFlight = 2 and rate limiting disabled, releasing each request. Hold caller 1 and caller 2. Touch caller 3. Insert callers 32769 through 32868, one at a time, releasing each. Assert that callers 4 through 103 were evicted in that exact order, callers 1, 2, and 3 remain, and lru_evictions is 100. Release callers 1 and 2. Advance 599999 ms; no idle eviction occurs. Advance 1 ms and insert another caller; assert all previously stored callers expire and idle_evictions increases by 32768. Assert mcp_limit_validate(). The smaller tests above continue to cover the case where every entry is in flight.

**One million mixed operations.** Init 32768 with ConnectionMaxInFlight = 2 and rate disabled. Use a deterministic xorshift32 generator seeded with 0x12345678. Prebuild client strings for keys 0–65535. Run exactly **1,000,000 operations**:

1. The first 32768 operations touch keys 0–32767 and release them, filling the table.
2. Each remaining operation draws r = random % 100:
   - 0–59: reserve and immediately release a random key from 0–65535;
   - 60–74: reserve a random key and keep it held, up to 64 held requests; if 64 are held, release the oldest first;
   - 75–89: release a held request if any, including a second release of the same auth result every tenth time;
   - 90–98: perform a read-only lookup;
   - 99: reserve a held key again, if any, to exercise concurrency refusals.
3. Every 20000 operations, advance the fake clock by 120000 ms, producing both idle sweeps and LRU evictions over the run.

Maintain an independent reference model for the 65536 keys: presence, active count, last activity, and a separate intrusive LRU list. For each operation, apply the same specified rules to the model and assert that acceptance, refusal reason, current usage, and the identity of any evicted caller match. On a new-caller insertion into a full table, the model determines the expected victim; verify that victim is absent afterward. Assert that every held caller remains present at each validation point. Call mcp_limit_validate() every 5000 operations. Checking held callers on every operation does not fit Test 10's 30 second limit when the suite runs tests in parallel. At the end, assert that both idle and LRU eviction counts are greater than zero. Release all held requests, reset the limiter, and repeat initialization and reset 10 times with populated tables.

Run this test in the normal Unity suite and under the sanitized standalone build below. Use ASan with leak detection as the required memory gate, matching Test 11 (tests/test_11_leaks_like_a_sieve.sh). Valgrind is an acceptable alternative if ASan is unavailable; run one of the two. The project's separate Unity ASan build remains optional.

**Microbenchmark.** In the same standalone program, for capacity 128, 1024, 4096, and 32768:

- Initialize the table and fill it completely. Freeze the fake clock so neither idle sweeps nor rate refills affect the measurement.
- Prepare a deterministic sequence of 200000 existing keys and 200000 absent keys before starting the timer.
- Measure three cases separately: read-only hits through mcp_limit_inspect(); read-only misses through mcp_limit_inspect(); and successful mcp_limit_reserve() followed by mcp_limit_release() for existing keys.
- Warm up once, then run 7 repetitions and record the median nanoseconds per operation using CLOCK_MONOTONIC. Keep a checksum of results so the compiler cannot remove the work. Exclude setup and output from timing.
- Print one line per capacity and case:

```text
MCP limiter bench: slots=%d case=%s ns_per_op=%.2f probes_per_lookup=%.2f
```

Acceptance criteria:

- Average lookup probes are at most **3.0** for hits and at most **5.0** for misses at every size. Average probes at 32768 are no more than **2.0 probes** above the corresponding average at 128.
- In the optimized standalone build, median time at 32768 is at most **6 × the median time at 128 + 100 ns**, for each case. This allows for the larger table exceeding CPU cache, while rejecting the roughly 256-fold growth of a linear scan.
- Each benchmark insertion, hit, and miss returns the expected result. Read-only lookups do not change LRU order.
- Apply timing assertions only to the optimized -O2 standalone build. The Unity and sanitizer builds still check probe counts, correctness, and memory. The Unity embed measures probes over one full pass of each key set (every occupied key for hits and reserves, every absent key in the 65536-wide miss pattern). The 200000-op timed sample stays on the standalone program.
- Record the benchmark output in the Working Log.

Run from the Hydrogen root:

```bash
mkdir -p build/mcp-limits-scale
cc -std=c17 -D_GNU_SOURCE -O2 -g -Wall -Wextra -Werror -I. -Isrc \
  src/mcp/mcp_limits.c tests/unity/standalone/mcp_limits_scale.c \
  -o build/mcp-limits-scale/bench -ljansson -pthread
build/mcp-limits-scale/bench

cc -std=c17 -D_GNU_SOURCE -O1 -g -Wall -Wextra -Werror -I. -Isrc \
  -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie \
  src/mcp/mcp_limits.c tests/unity/standalone/mcp_limits_scale.c \
  -o build/mcp-limits-scale/asan -ljansson -pthread
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1 build/mcp-limits-scale/asan --skip-benchmark

# Alternative to ASan:
cc -std=c17 -D_GNU_SOURCE -O0 -g -I. -Isrc \
  src/mcp/mcp_limits.c tests/unity/standalone/mcp_limits_scale.c \
  -o build/mcp-limits-scale/valgrind -ljansson -pthread
valgrind --leak-check=full --show-leak-kinds=definite,indirect \
  --errors-for-leak-kinds=definite,indirect --error-exitcode=99 \
  build/mcp-limits-scale/valgrind --skip-benchmark
```

If an existing linker or compiler setup requires more flags, obtain them from build/compile_commands.json for src/mcp/mcp_limits.c.

#### 1.9 Documentation

- [x] docs/H/core/configuration.md: add a LimiterSlots row to the MCP table after ConnectionRateBurst: int, 32768, 128..65536; inert when both connection limits are 0 (the table is still allocated, but unused).
- [x] docs/H/core/subsystems/mcp/mcp.md: add the same key to the Configuration Reference table, with the memory table from 1.2 and a short description of the hash lookup and single mutex.
- [x] docs/H/api/mcp/mcp_endpoints.md: in "Binding, first use, and limits", document the per-process table, default and bounds, idle expiration, LRU eviction, protection of in-flight requests, the LRU rate-bucket tradeoff, the warning, and that defaults differ from the previous fixed 128. State that HTTP 429 status, Retry-After, and body are unchanged. Include the per-slot and per-pod memory figures from 1.2.
- [x] Add the MCP schema entry.
- [x] docs/H/tests/test_47_mcp.md: name the new Unity test as coverage for limiter eviction.

### Done means

A new MCP caller is admitted whenever fewer entries exist than the configured capacity or at least one entry has no active request, lookups through the default 32768-entry hash table have the bounded cost specified in 1.8a, one million mixed operations pass without memory errors or leaks, and existing concurrency and rate refusals return the same responses.

### Exit gate

```bash
zsh -ic 'mkt'
zsh -ic 'mku mcp_limits_test_eviction'
zsh -ic 'mku mcp_limits_test_scale'
build/mcp-limits-scale/bench
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=1 build/mcp-limits-scale/asan --skip-benchmark
zsh -ic 'mku config_mcp_test_load_mcp_config'
zsh -ic 'mku mcp_http_test_start_listen'
zsh -ic 'mku mcp_auth_test_validate_bearer'
zsh -ic 'mku mcp_auth_test_validate_bearer_pat'
zsh -ic 'mku mcp_dispatch_test_submit_protocol'
zsh -ic 'mkp'
zsh -ic 'mkl'
```

### Status

Complete on 2026-12-31. Suite `20261231_130526` (Build 2828) ran the Unity battery, compilation, and cppcheck. The standalone bench and ASan commands stay the private runs already in the Working Log. They were not repeated in that suite.

Variance: the suite exited non-zero. Test 04 fails on one relative link in `docs/H/plans/AGENT_REGISTRATION_PLAN.md`. Test 89 fails its Unity count check because Phase 2 tests were added after Test 10 had recorded its binaries. Test 90 fails on `docs/H/plans/DB_RECONNECT_PLAN.md`. None of those three is a limiter failure. Unity is 1,457/1,457, including `mcp_limits_test_scale` (4 tests, 0 failures) and `mcp_limits_test_eviction`.

### Accomplished

The MCP caller table is a configurable open-addressing hash with idle and LRU eviction. `MCP.LimiterSlots` defaults to 32768 and accepts 128–65536. Existing configuration files load unchanged. The schema, configuration page, MCP subsystem page, endpoint page, and Test 47 page name the new key.

Suite `20261231_130526`, generated 2026-12-31 13:05:26 MST, elapsed 00:20:23.551. Test 01 is 18/18. Test 10 is 1,457/1,457 (13,742 unit tests). Test 91 reports no issues in 2,426 files. Test 99 passes. The title coverage is Unity 77.232%, Blackbox 56.022%, combined 85.180%.

### Lessons learned

`config_process_bounded_int` lives in `src/config/config_bounded.c`. `config_utils.c` was already over the 1000-line cap, and a new `src/` file needs `mkt`.

Test 10's 30 second limit killed `mcp_limits_test_scale` until held-caller checks moved to the 5000-op cadence. The scale name table is 16 bytes so `-Wformat-truncation` accepts the `k%05u` write.

### Handoff

Phase 2 closed in this same sitting. Phase 3 starts from Phase 2's Handoff. Do not edit `AGENT_REGISTRATION_PLAN.md` or `DB_RECONNECT_PLAN.md` as part of this plan.

## Phase 2: Query timeout warning

### Goal

Warn once per loaded query when its stored timeout is between 1 and 999 milliseconds, without changing any timeout.

### Entry gate

Phase 1 exit gate passed.

### Work items

- [x] Add to `database/database_bootstrap.c` and declare in `database/database_bootstrap.h`:

```c
void database_bootstrap_warn_short_timeout(const char *dqm_label, int query_ref,
                                           long long timeout_ms, int effective_seconds);
```

The helper logs only when `timeout_ms` >= 1 && `timeout_ms` <= 999.

- [x] In `database/database_bootstrap.c`, inside the successful branch of `query_cache_add_entry()` (line 346), call:

```c
database_bootstrap_warn_short_timeout(dqm_label, query_ref,
    (long long)json_integer_value(timeout_seconds_obj), timeout_seconds);
```

Use the original JSON value. The cache stores only converted seconds, which cannot distinguish 1 ms from 1000 ms.

Message, using `dqm_label` (identifies the database queue), LOG_LEVEL_ALERT:

```text
Query %d has query_timeout %lld ms, under 1000 ms; effective timeout is %d s. query_timeout is stored in milliseconds
```

- [x] Values 0 and negative keep the existing meaning: the worker uses its 30-second default. Do not warn for them.
- [x] Values 1000 and above do not warn.
- [x] Rows skipped today (missing fields, uncached types such as 1002) and rows that fail to enter the cache do not produce this warning.
- [x] One warning per affected query per bootstrap load. A later successful bootstrap or reload warns again if the stored value is still short. No warning at query execution time.
- [x] Do not log SQL text or query parameters.
- [x] Do not change `query_timeout_ms_to_seconds()`, cached values, database rows, or SQL. Add no configuration key.

Both timeout and TIMEOUT fields already feed `timeout_seconds_obj`, so the warning works for every database engine.

### Unit tests

- [x] Extend tests/unity/src/database/database_bootstrap_test_query_timeout_ms_to_seconds.c with `test_query_timeout_warning_boundaries()`. Reset mock logging before each call. For -1, 0, 1000, 1001, and 30000, assert `mock_logging_get_call_count()` == 0. For 1, 15, 30, and 999, assert exactly one call, LOG_LEVEL_ALERT, and the exact message with effective timeout 1. Keep all existing conversion tests.
- [x] Extend tests/unity/src/database/database_bootstrap_test_execute_bootstrap_query_full.c with `test_qtc_short_timeout_warning()`, modeled on `test_successful_execution_with_qtc()`. Extract the setup and cleanup into test-local helpers if that avoids duplicating the fixture.
  - Load rows: ref 101 timeout 15; ref 102 uppercase TIMEOUT 999; ref 103 timeout 0; ref 104 timeout 1000; ref 105 timeout -5; ref 106 timeout 30 type 1002. Use type 0 unless stated.
  - Assert cached effective seconds: 101 → 1, 102 → 1, 103 → 0, 104 → 1, 105 → 0. Ref 106 is absent.
  - Assert the log history contains the warning for 101 and 102 and none for 103–106.
  - Add a count helper to tests/unity/mocks/mock_logging.c and `mock_logging.h`, protected by `mock_log_mutex`:

```c
int mock_logging_count_messages(const char *substring);
```

- Assert `mock_logging_count_messages`("under 1000 ms") == 2. Execute the same bootstrap again on that queue and assert the count is 4.

### Documentation

- [x] docs/H/core/subsystems/database/database.md: next to the paragraph stating that queries.query_timeout is milliseconds (near the end of the database subsystem discussion), document the warning, the 1–999 ms range, the unchanged conversion (positive values round up to whole seconds), and that 0 or negative uses 30 seconds.
- [x] docs/H/core/configuration.md: add a short subsection Query timeouts under Databases.Connections, stating the same units and linking to the database subsystem page.

### Done means

Loading a query with a timeout of 1–999 ms logs one warning for that query, and every query keeps exactly the timeout it had before.

### Exit gate

```bash
zsh -ic 'mkq'
zsh -ic 'mku database_bootstrap_test_query_timeout_ms_to_seconds'
zsh -ic 'mku database_bootstrap_test_execute_bootstrap_query_full'
zsh -ic 'mku database_bootstrap_test_execute_bootstrap_query'
zsh -ic 'mku database_bootstrap_test_error_paths'
zsh -ic 'mkp'
zsh -ic 'mkl'
```

### Status

Complete on 2026-12-31. The exit gate passed. The tree is uncommitted.

### Accomplished

`database_bootstrap_warn_short_timeout` logs one `LOG_LEVEL_ALERT` when a query enters the cache with a stored timeout of 1–999 ms. The message names the queue and the query ref, states the stored milliseconds and the effective seconds, and says that `query_timeout` is stored in milliseconds. It does not include SQL or parameters. `query_timeout_ms_to_seconds()` is unchanged, so 1–999 ms still becomes 1 second, 1000 ms stays 1 second, and 0 or negative stays 0 for the worker's 30 second default. Rows that are skipped or fail to enter the cache do not warn. A later successful bootstrap warns again.

The database subsystem page and `docs/H/core/configuration.md` (`### Query timeouts`, under `## Databases.Connections`) describe the units and the warning.

Exit gate, 2026-12-31:

- `zsh -ic 'mkq'` completed in 3m 29s, exit 0.
- `mku database_bootstrap_test_query_timeout_ms_to_seconds`: 5 tests, 0 failures.
- `mku database_bootstrap_test_execute_bootstrap_query_full`: 16 tests, 0 failures.
- `mku database_bootstrap_test_execute_bootstrap_query`: 3 tests, 0 failures.
- `mku database_bootstrap_test_error_paths`: 9 tests, 0 failures.
- `zsh -ic 'mkp'`: no issues in 2,426 files.
- `zsh -ic 'mkl'`: 3,343 of 3,343 links across 380 files, 0 missing.

### Lessons learned

Warn from the original JSON integer after `query_cache_add_entry` returns true. The cache stores only whole seconds, so 15 ms and 1000 ms both look like 1 second there.

The full bootstrap test counts the substring `under 1000 ms`. Bootstrap logs other lines, so a raw call count is the wrong assertion. A second execute clears the cache and warns again, so the count goes from 2 to 4.

The full bootstrap test was already near the 1000-line cap. Shared setup helpers kept the file at 967 lines.

Editing Unity sources while `test_00_all.sh` is running makes Test 89 compare the new `RUN_TEST` counts with diagnostics from binaries built earlier. That suite's Test 10 log has 4 cases in the timeout test and does not include `test_qtc_short_timeout_warning`. The later `mku` runs cover those cases.

### Handoff

Phase 3 may add `Blobs.CellLockLeaseSeconds` and `Blobs.CellLockWaitMs`. Leave `query_timeout` conversion, the warning text, and the cached seconds alone. `src/database/database_bootstrap.c` is 495 lines. `tests/unity/src/database/database_bootstrap_test_execute_bootstrap_query_full.c` is 967 lines. The history counter is `mock_logging_count_messages` in `tests/unity/mocks/mock_logging.c`. No migration, no Lua, and no new configuration key for query timeouts. The work is uncommitted.

Next session: read Phase 3's Goal, Work items, Done means, and Exit gate, then ask qualifying questions before editing source.

## Phase 3: Configurable blob cell lease

### Goal

Operators can configure the blob cell write lease and the time a writer waits for a busy lease. Defaults preserve 30 seconds and 2 seconds.

### Entry gate

Phase 2 exit gate passed.

### Current behavior

- `blob/blob.h`: BLOB_CELL_LEASE_SEC 30 (line 152), BLOB_CELL_LOCK_WAIT_SEC 2 (line 153), and the test global `blob_cell_lock_wait_sec` (line 168).
- `blob/blob_quota.c`: `blob_cell_lock_once()` writes EXPIRES_UNIX = now + lease through QueryRef 189. `blob_cell_lock_acquire()` retries every 50 ms using whole-second wall-clock time. `blob_cell_lock_take()` computes the deadline.
- `blob_cell_guard()` and `blob_cell_register_writer()` both call `blob_cell_lock_take()`. Cell 0 takes no lease through `blob_cell_register_writer()`.

### Work items

- [x] In `config/config_blobs.h`, add to BlobsConfig:

```c
int CellLockLeaseSeconds;
int CellLockWaitMs;
bool CellLockTimingsSet;   /* internal; false only for a zero-initialized test config */
```

Add constants BLOB_CONFIG_CELL_LEASE_DEFAULT 30, BLOB_CONFIG_CELL_LEASE_MIN 5, BLOB_CONFIG_CELL_LEASE_MAX 3600, BLOB_CONFIG_CELL_WAIT_DEFAULT_MS 2000, and BLOB_CONFIG_CELL_WAIT_MAX_MS 60000. Keep BLOB_CELL_LEASE_SEC and BLOB_CELL_LOCK_WAIT_SEC as the runtime defaults; `blob/blob.h` already includes `config/config_blobs.h`.

- [x] `config/config_blobs.c`:
  - `blobs_config_apply_defaults()`: set 30, 2000, and true.
  - `load_blobs_config()`: immediately after reading `Blobs.Enabled` (line 321), call `config_process_bounded_int()` for CellLockLeaseSeconds and CellLockWaitMs under Blobs. On failure, call `cleanup_blobs_config`(blobs) and return false.
  - `dump_blobs_config()`: after StoreCount, dump SR_CONFIG_CURRENT, LOG_LEVEL_DEBUG: "  CellLockLeaseSeconds: %d" and "  CellLockWaitMs: %d".
  - `cleanup_blobs_config()` already zeroes the structure.
- [x] There is no cross-field restriction between the two values. A waiter may wait longer than a lease. Document that every replica sharing a database should use the same lease value.

- [x] Add these runtime readers to `blob/blob_quota.c` and declare them in `blob/blob.h`:

```c
int blob_cell_lock_lease_seconds(void);
int blob_cell_lock_wait_ms(void);
```

- If `app_config` is NULL or !`app_config`->blobs.CellLockTimingsSet, return the defaults. This preserves existing tests that zero AppConfig.
- Otherwise return the configured values.
- If `blob_cell_lock_wait_sec` >= 0, `blob_cell_lock_wait_ms()` returns `blob_cell_lock_wait_sec` * 1000 instead. Change the initializer of `blob_cell_lock_wait_sec` from 2 to **-1**, meaning no override, and update its comment in `blob/blob.h`. Negative values other than -1 are treated as no override. Existing tests that save this global, set it to 0, and restore it continue to work.

- [x] In `blob_cell_lock_once()`, read int lease = `blob_cell_lock_lease_seconds()` and use it in both the overflow check and expires = `now_unix` + lease. Leave the database parameters unchanged.

- [x] Change the production wait to a monotonic millisecond clock:
  - Add a declared internal function to `blob/blob.h`:

```c
BlobStatus blob_cell_lock_run(const char *database, int32_t cell,
                              char *owner, size_t owner_len,
                              bool monotonic, time_t deadline, int wait_ms);
```

- Move the current body of `blob_cell_lock_acquire()` into `blob_cell_lock_run()`. Keep `blob_cell_lock_acquire()` as a wrapper calling it with monotonic = false; its existing wall-clock deadline contract stays unchanged for direct callers.
- `blob_cell_lock_take()` keeps its initial negative wall-clock check, reads `blob_cell_lock_wait_ms()`, and calls `blob_cell_lock_run`(..., true, 0, `wait_ms`).
- In monotonic mode, record start = monotonic now before the first attempt. Always attempt at least once. If the attempt is BUSY and elapsed >= `wait_ms`, return BLOB_STATUS_BUSY. Otherwise sleep for the smaller of 50 ms and the remaining milliseconds, then attempt again. Thus a wait of 0 makes exactly one attempt.
- Use `blob_cell_lock_now_ms()` and `blob_cell_lock_sleep_ms()`, defined next.

- [x] Add clock functions to `blob/blob_quota.c`, declared in `blob/blob.h`:

```c
long long blob_cell_lock_now_ms(void);
void blob_cell_lock_sleep_ms(int ms);
```

- Production: CLOCK_MONOTONIC; if it fails, use time(NULL) * 1000. Sleep with nanosleep(); an interrupted sleep simply returns to the loop.
- Test seam: add two exported function-pointer globals, both NULL in production:

```c
extern long long (*blob_cell_lock_test_now_ms)(void);
extern void (*blob_cell_lock_test_sleep_ms)(int ms);
```

- When non-NULL, the corresponding function calls the pointer. Tests set and clear both while no blob writer is running.

The default wait previously ended at a whole-second boundary, so the actual default wait could be slightly shorter than 2 seconds. The new default is a full 2000 ms between the start and the last retry decision. Database calls themselves are not interrupted by this wait, as today.

Thread safety: configuration is loaded before workers start and is immutable afterward. Workers only read it. No new mutex is needed. The test override globals are changed only by single-threaded test setup. Do not hold any blob mutex while waiting.

### Logs

Add one SR_BLOB, LOG_LEVEL_DEBUG line at the end of a successful `load_blobs_config()`, whether or not Blobs is enabled:

```text
Blobs cell lock: lease %d s, wait %d ms
```

Invalid configuration uses the shared SR_CONFIG error from the Configuration section. A busy lease still returns BLOB_STATUS_BUSY, and HTTP still returns 503 {"error":"busy"}. Add no per-request log.

Metrics: none.

### Unit tests

- [x] Extend tests/unity/src/config/config_blobs_test_load_blobs_config.c with `test_load_blobs_config_cell_lock()`:
  - NULL root, {}, and {"Blobs":{}} give 30 and 2000 and CellLockTimingsSet true.
  - {"Blobs":{"Enabled":false,"CellLockLeaseSeconds":60,"CellLockWaitMs":250}} loads those values.
  - Accept boundary pairs: lease 5 and 3600; wait 0 and 60000.
  - Reject lease 4, 3601, -1, "30", 30.5, false, null; reject wait -1, 60001, 4294967296, "2000", 1.5, true, null.
  - Assert the errors `Blobs.CellLockLeaseSeconds` must be an integer from 5 to 3600 and `Blobs.CellLockWaitMs` must be an integer from 0 to 60000.
  - Dump and assert both field names appear.
  - Reload with {} and assert defaults return.
- [x] Extend tests/unity/src/blob/blob_quota_test_enforce.c:
  - In `seam_execute()`, before its acquire handling, when `query_ref` == BLOB_QREF_CELL_LOCK_ACQUIRE, increment `g_acquire_calls` and record INTEGER.NOW_UNIX and INTEGER.EXPIRES_UNIX. Reset these in setUp().
  - Add a fake clock and sleep function that advances the fake clock by the requested milliseconds and counts sleeps. Install them in each new test and clear both in tearDown().
  - Preserve the existing setUp(), which sets `blob_cell_lock_wait_sec` = 0. New configuration tests set it to -1.
  - `test_cell_lock_lease_configured()`: call `blob_cell_lock_take()`. With zeroed `g_config`, expiry minus now is 30. Apply `blobs_config_apply_defaults()` and set lease to 5, 30, 60, and 3600 in turn, releasing between acquisitions; assert each recorded difference.
  - `test_cell_lock_wait_configured()`: set `g_acquire_rows` = 0 and `g_steal` = 1. With wait 0, assert BUSY, one acquire call, zero sleeps. With wait 120, assert BUSY, elapsed fake time 120, and sleep requests 50, 50, 20. With wait 2000, assert elapsed 2000. With wait 60000, assert elapsed 60000.
  - `test_cell_lock_wait_then_success()`: use the fake sleep to set `g_acquire_rows` = 1 on its first call. Assert the next attempt returns BLOB_STATUS_OK after one sleep.
  - `test_cell_lock_test_override()`: configure wait 60000, set `blob_cell_lock_wait_sec` = 0, make the lease busy, and assert one attempt and no sleep.
  - `test_cell_lock_zero_cell()`: calling `blob_cell_register_writer()` for cell 0 still makes no lease acquisition, regardless of configured values.

### Documentation

- [x] docs/H/api/blob/blob_operator.md: add both keys to the Section example and table, marking them as section-level fields beside Enabled. In the lease paragraph, replace the fixed 30 seconds with `Blobs.CellLockLeaseSeconds` (default 30), mention `Blobs.CellLockWaitMs` (default 2000), and say to use the same values on every replica and restart after changing them. Replace "The lease lasts 30 seconds and the holder may extend it." with a sentence giving the initial lease duration; `blob_cell_lock_confirm()` checks ownership and does not renew the lease.
- [x] docs/H/api/blob/blob_endpoints.md: change "A cell lease that is still busy after 2 seconds is 503" to refer to `Blobs.CellLockWaitMs`, default 2000 ms.
- [x] docs/H/core/configuration.md: in the paragraph describing BlobCell, add one sentence naming both keys and linking to `blob_operator`.md.
- [x] Add the Blobs schema entries.
- [x] docs/H/tests/test_74_blob.md: add a short note that the Unity tests cover configured lease timings.

### Done means

Blob cell leases and busy-lease waits use the two configured Blobs values, and an omitted configuration still uses a 30-second lease and a 2000 ms wait.

### Exit gate

```bash
zsh -ic 'mkq'
zsh -ic 'mku config_blobs_test_load_blobs_config'
zsh -ic 'mku blob_quota_test_enforce'
zsh -ic 'mku blob_core_test_cell'
zsh -ic 'mku blob_core_test_put'
zsh -ic 'mkp'
zsh -ic 'mks'
zsh -ic 'mkl'
tests/test_93_jsonlint.sh
```

Run the last command from the Hydrogen root if jsonschema-cli is installed; otherwise validate the schema file with jq empty.

### Status

Complete on 2026-12-31. The exit gate passed. The tree is uncommitted.

### Accomplished

Blob cell leases and busy-lease waits read `Blobs.CellLockLeaseSeconds` and `Blobs.CellLockWaitMs`. An omitted section, an empty `Blobs` object, and a null root still use a 30-second lease and a 2000 ms wait. The loader accepts lease 5 through 3600 and wait 0 through 60000, and rejects a non-integer or an out-of-range value with the shared `SR_CONFIG` error. There is no cross-field restriction. A successful load logs `Blobs cell lock: lease %d s, wait %d ms` whether or not Blobs is enabled.

`blob_cell_lock_take()` waits on a monotonic millisecond clock. It always tries once. A wait of 0 does not sleep. A busy lease then sleeps the smaller of 50 ms and the time remaining, and the last decision sees the full wait. `blob_cell_lock_acquire()` remains the wall-clock wrapper. Cell 0 still registers without a lease. HTTP still returns 503 `{"error":"busy"}`. QueryRefs 188 through 191 are unchanged. `query_timeout` conversion, the short-timeout warning, and the cached seconds are unchanged.

The operator page, the endpoint page, `configuration.md`, Test 74's page, and `hydrogen_config_schema.json` name both keys. Replicas that share a database should use the same lease, and a change takes effect after a restart.

Exit gate, 2026-12-31:

- `zsh -ic 'mkq'` completed in 4m 1s, exit 0. The dead-code report lists 360 functions, including `blob_cell_lock_acquire`. The trial still completed.
- `mku config_blobs_test_load_blobs_config`: 25 tests, 0 failures.
- `mku blob_quota_test_enforce`: 14 tests, 0 failures.
- `mku blob_core_test_cell`: 3 tests, 0 failures.
- `mku blob_core_test_put`: 28 tests, 0 failures.
- `zsh -ic 'mkp'`: no issues in 2,426 files.
- `zsh -ic 'mks'`: 3 of 3, no issues in 225 shell files.
- `zsh -ic 'mkl'`: 3,343 of 3,343 links across 380 files, 0 missing.
- `tests/test_93_jsonlint.sh`: 158 of 158. JSON lint covered 192 files. Schema validation covered 156 files.

### Lessons learned

Unity object rules depend on the `.c` file alone. Growing `BlobsConfig` ahead of `Stores` left `build/unity/src/blob/blob_store.o` on the old layout, and the first `blob_quota_test_enforce` run failed in `setUp` because the store open read the store at the old offset. Deleting the 1,949 Unity objects older than the header and rebuilding made the four tests pass. The trial build's normal objects already followed the header.

`blob_cell_lock_take()` calls `blob_cell_lock_run()` directly, so `blob_cell_lock_acquire()` has no production caller. The plan keeps that wrapper for the wall-clock deadline. It is on the dead-code list. Do not add it to a baseline.

A lease below 0 returns an error before `INT64_MAX - lease`, so that subtraction cannot overflow. The configuration minimum remains 5. `blobs_config_apply_defaults()` allocates the URL-import and replay strings. The lease test calls `cleanup_blobs_config()` only after that function has cleared the static name pointers.

`src/config/config_blobs.c` is 441 lines. `src/blob/blob_quota.c` is 755 lines. `config_blobs_test_load_blobs_config.c` is 641 lines. `blob_quota_test_enforce.c` is 885 lines.

### Handoff

Phase 4 is documentation. It says that WebServer and MCP per-IP connection limits count the direct peer, and it aligns that text with [MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md). `MCP.MaxConnectionsPerIP` already defaults to 1000. Leave the WebServer defaults at 200 total and 100 per IP. Do not change the blob lease, the query-timeout warning, or the limiter table. No migration and no Lua. The work is uncommitted.

Next session: read Phase 4, then ask qualifying questions before editing.

## Phase 4: Connection limits behind a reverse proxy

### Goal

Document consistently that both WebServer and MCP per-IP connection limits count the direct peer, and align this documentation with [MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md).

### Entry gate

Independent of Phases 1–3; normally do it last. This phase does not require the MHD plan to be implemented.

### Existing conflict

[MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md) adds `MCP.MaxConnections`, `MCP.MaxConnectionsPerIP`, and `MCP.ConnectionTimeout`, mapping to the same MHD options as WebServer. On 2026-12-31 that plan was implemented with `MCP.MaxConnectionsPerIP` default **1000**, matching `MCP.MaxConnections`. The valid range remains 1–10000. The C loader does not reject a smaller explicit value.

### Work items

- [x] Add the following text, under the heading **Connection limits behind a reverse proxy**, to docs/H/core/reference/service.md after its WebServer settings table:

  > `WebServer.MaxConnectionsPerIP` and `MCP.MaxConnectionsPerIP` count the direct TCP peer. libmicrohttpd does not use X-Forwarded-For or another forwarded header for this limit. Behind a reverse proxy such as Traefik, all clients coming through the same proxy address share one allowance. When either listener is behind a reverse proxy, set that listener's MaxConnectionsPerIP to **1000 or more**. Also set its MaxConnections high enough for the expected total, because the lower of the two limits is reached first. Enforce limits for individual clients at the proxy. `MCP.LimiterSlots`, `MCP.ConnectionRatePerMinute`, and `MCP.ConnectionMaxInFlight` are separate application limits keyed by authenticated caller.

- [x] In that same paragraph, link to the MHD plan while `MCP.MaxConnectionsPerIP` is unimplemented, and state that the MCP key requires the MHD connection changes. If those changes have landed, remove that sentence.
- [x] Add a one-sentence note and link to that section in docs/H/core/reference/performance.md and docs/H/core/reference/thread_monitoring.md, below each table that lists MaxConnectionsPerIP.
- [x] Add the note to docs/H/core/subsystems/mcp/mcp.md after the Configuration Reference table, and to docs/H/api/mcp/mcp_endpoints.md at the end of "Binding, first use, and limits".
- [x] Add a short **Reverse proxies** subsection, or extend an existing proxy subsection, in docs/H/core/configuration.md with a link to the same section.
- [x] Add `MCP.MaxConnectionsPerIP`, `MCP.MaxConnections`, and `MCP.ConnectionTimeout` descriptions to the schema only when the MHD plan is implemented. Leave every MCP key optional.

#### Align the companion MHD plan

- [x] MHD_CONNECTION_HARDENING_PLAN.md was still unimplemented, so that plan and the code now use:
  - The default for `MCP.MaxConnectionsPerIP` is **1000**, matching `MCP.MaxConnections` default 1000. Current MCP has no per-IP connection limit, so 1000 is the safer new default for proxied and unproxied deployments alike.
  - Its amanapada example sets MaxConnections to at least 1000 and MaxConnectionsPerIP to **1000**. Replace the sentence saying 50 is acceptable behind Traefik.
  - Its Unity and integration expectations, struct defaults, and rollback text use 1000.
  - Its documentation section says to keep the proxy warning added here.
  - Keep its valid range 1–10000. Do not reject values below 1000 in C, because direct deployments can legitimately use smaller limits.
- [x] If the MHD plan is already implemented with a default of 100, change the default in `config/config_mcp.c`, its tests, and its docs to 1000, with the same documentation text. Do not change an operator's explicit value.
- [x] Leave WebServer generic defaults unchanged (200 total, 100 per IP) so other deployments keep their current behavior.
- [x] The two plans add different fields to MCPConfig. Whichever is implemented later keeps both sets of fields, loaders, dumps, tests, and doc rows.

### Tests and acceptance

- [x] Search current documentation, excluding docs/H/plans/complete/, for MaxConnectionsPerIP. Every current reference page that lists the key either contains the proxy note or links to the section that does.
- [x] Confirm the MHD plan and the docs agree on name, default 1000, and range 1–10000 for `MCP.MaxConnectionsPerIP`.
- [x] Build-level check: run zsh -ic 'mkl'. If Phase 4 changes C because the MHD changes already landed, also run mkt, mku `config_mcp_test_load_mcp_config`, and mkp.

### Done means

Every current Hydrogen reference for MaxConnectionsPerIP points operators behind a proxy to a value of at least 1000, and the MCP key is consistent with the MHD plan.

### Exit gate

zsh -ic 'mkl' passes, plus the C checks above if C changed.

### Status

Complete on 2026-12-31. The exit gate passed. No C file changed. The tree is uncommitted.

### Accomplished

`WebServer.MaxConnectionsPerIP` and `MCP.MaxConnectionsPerIP` are documented as direct-TCP-peer limits. The shared text is [Connection limits behind a reverse proxy](/docs/H/core/reference/service.md#connection-limits-behind-a-reverse-proxy) in `docs/H/core/reference/service.md`. It tells an operator behind a reverse proxy to set that listener's per-IP limit to 1000 or more, and to raise the total limit for the expected load. The MHD key was already implemented, so the paragraph does not say the MCP key is waiting on that plan.

`docs/H/core/reference/performance.md` and `docs/H/core/reference/thread_monitoring.md` each add one sentence under the table that lists the WebServer key, linking to that section. `docs/H/core/subsystems/mcp/mcp.md` adds the note after the Configuration Reference table. `docs/H/api/mcp/mcp_endpoints.md` adds it at the end of "Binding, first use, and limits". `docs/H/core/configuration.md` adds a Reverse proxies subsection. `docs/H/DEPLOYMENT.md` already said to leave the per-IP cap at 1000 or higher and not to use `X-Forwarded-For`.

The schema already described `MCP.MaxConnections`, `MCP.MaxConnectionsPerIP`, and `MCP.ConnectionTimeout`. Defaults are 1000, 1000, and 300. The per-IP range is 1–10000. Every MCP key stays optional. `config_mcp.c` already defaulted `MaxConnectionsPerIP` to 1000, so the conditional edit from 100 did not run. WebServer defaults stayed 200 total and 100 per IP. `MCPConfig` already keeps both the limiter fields and the three connection fields.

Exit gate, 2026-12-31:

- `zsh -ic 'mkl'`: 3,349 of 3,349 links across 380 files, 0 missing.
- Markdownlint on the six edited pages reported no issues.
- No `mkt`, `mku`, or `mkp`, because no C file changed.

### Lessons learned

The MHD plan had already landed the default of 1000, the schema descriptions, and the MCP table rows. Phase 4's remaining gap was the WebServer pages, which still showed the generic default of 100 with no proxy note, and the lack of one section the other pages could link to.

`docs/H/DEPLOYMENT.md` already contained the proxy warning. It did not need a second copy.

### Handoff

The plan is archived at this path. The work is uncommitted. Do not change the blob lease, the query-timeout warning, or the limiter table. Deployment and rollback below still apply.

## Deployment and rollback

1. Deploy the new Hydrogen binary first. Existing configurations need no edits.
2. Then, optionally, merge the new keys into the existing configuration, for example amanapada's /fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json, and roll the pods. Keep blob lease values identical across replicas.
3. Check each pod with MCP enabled for MCP limiter initialized: slots=32768, or the configured value.
4. If query timeout warnings appear, correct those queries in the application's database through its normal migration process. Multiply a value that was intended as seconds by 1000. Hydrogen does not migrate them.
5. To roll back the binary, first remove the three new keys from configuration. No database rollback is needed for Hydrogen itself.

Close each phase as described in [PLANNING.md](/docs/PLANNING.md): record Status, Accomplished, Lessons learned, and Handoff, and append the Working Log.

## Working Log

- 2026-12-31: Plan written. No implementation started.
- 2026-12-31: MHD connection hardening landed in the same day with `MCP.MaxConnectionsPerIP` default 1000. Phase 4's other documentation is still open. Phase 1 has not started.
- 2026-12-31: Revised Phase 1 to a 32768-entry open-addressing hash table with an intrusive LRU list, documented memory, added the 4096-slot fallback for a linear-scan release, and added collision, stress, and benchmark tests.
- 2026-12-31: Phase 1 source started. The owner still runs the exit gate. The stress test advances the fake clock 240000 ms every 20000 ops so both idle and LRU eviction run; a 120000 ms step LRU-evicts callers before the 600000 ms idle window. Private -O2 bench, not the exit gate:

```text
MCP limiter bench: slots=128 case=hit ns_per_op=89.20 probes_per_lookup=1.69
MCP limiter bench: slots=128 case=miss ns_per_op=95.87 probes_per_lookup=2.83
MCP limiter bench: slots=128 case=reserve ns_per_op=241.19 probes_per_lookup=1.69
MCP limiter bench: slots=1024 case=hit ns_per_op=79.83 probes_per_lookup=1.45
MCP limiter bench: slots=1024 case=miss ns_per_op=76.15 probes_per_lookup=2.34
MCP limiter bench: slots=1024 case=reserve ns_per_op=257.25 probes_per_lookup=1.45
MCP limiter bench: slots=4096 case=hit ns_per_op=84.02 probes_per_lookup=1.49
MCP limiter bench: slots=4096 case=miss ns_per_op=70.91 probes_per_lookup=2.44
MCP limiter bench: slots=4096 case=reserve ns_per_op=240.92 probes_per_lookup=1.49
MCP limiter bench: slots=32768 case=hit ns_per_op=99.11 probes_per_lookup=1.50
MCP limiter bench: slots=32768 case=miss ns_per_op=82.79 probes_per_lookup=2.53
MCP limiter bench: slots=32768 case=reserve ns_per_op=261.47 probes_per_lookup=1.50
```

- 2026-12-31: The scale name table is 16 bytes per key so `-Wformat-truncation` accepts the `k%05u` write. Private `-O1` ASan/UBSan `build/mcp-limits-scale/asan --skip-benchmark` exited 0. Private `mkl` reported 3340 of 3340 links. Neither is the exit gate.
- 2026-12-31: cppcheck style findings in the limiter, the eviction test, and the scale file were fixed in place. The owner still runs `mkp`.
- 2026-12-31: `config_process_bounded_int` moved to `src/config/config_bounded.c`. `config_utils.c` was 1030 lines and Test 99 stops at 1000. A new `src/` file needs `mkt`, not `mkq`.
- 2026-12-31: Test 10 recorded `mcp/mcp_limits_test_scale` as a cached failure. The binary passes alone (4 tests, 0 failures, 24.2s) and the suite log stops during the benchmark with no Unity summary, which is Test 10's 30s `timeout`. Held-caller checks now run on the 5000-op cadence, and the embedded probe pass walks each key once.
- 2026-12-31: Phase 1 closed on suite `20261231_130526`, Build 2828, generated 13:05:26 MST. 71 tests, 8,819 subtests, 8,816 pass, 3 fail. Unity 1,457/1,457. Test 91 and Test 99 pass. Combined title coverage is 85.180%. The three fails are outside the limiter: Test 04 relative link at `docs/H/plans/AGENT_REGISTRATION_PLAN.md` line 7 to `complete/OAUTH_21_PLAN_COMPLETE.md`; Test 89 Unity `RUN_TEST` counts against binaries recorded before the Phase 2 tests existed; Test 90 markdownlint on `docs/H/plans/DB_RECONNECT_PLAN.md`. The bench and ASan results above stay private runs.
- 2026-12-31: Phase 2 closed. `mkq` exit 0 (3m 29s). Unity: timeout boundaries 5/5, full bootstrap 16/16, execute bootstrap 3/3, error paths 9/9. `mkp` clean on 2,426 files. `mkl` 3,343/3,343 links, 0 missing. A stored timeout of 1–999 ms logs one alert and keeps the same converted seconds. Uncommitted. Phase 3 has not started.
- 2026-12-31: Phase 3 closed. `mkq` exit 0 (4m 1s). Unity: config blobs 25/25, quota enforce 14/14, blob cell 3/3, blob put 28/28. `mkp` clean on 2,426 files. `mks` 3/3 on 225 files. `mkl` 3,343/3,343 links, 0 missing. Test 93 158/158 (192 JSON files, 156 schemas). An omitted Blobs section keeps a 30-second lease and a 2000 ms wait. Uncommitted. Phase 4 has not started.
- 2026-12-31: Phase 4 closed. Documentation only. `mkl` 3,349/3,349 links, 0 missing. `MCP.MaxConnectionsPerIP` was already default 1000, range 1–10000, so no C change. WebServer defaults stayed 200 and 100. Uncommitted. The plan is complete and not archived.
- 2026-12-31: A new caller swept idle entries even when a free slot remained. The immediate sweep now runs only when the free list is empty. `mcp_limit_slot` with create links the new slot into the LRU list. The extended-refill test fills the table before expecting that removal.
- 2026-12-31: Suite `20261231_175116`, Build 2834, generated 17:51:16 MST. 71 tests, 8,819 pass, 0 fail. Elapsed 00:21:45.366. Unity 70,127/90,772, Blackbox 50,802/90,772, Combined 77,327/90,772. The product gcov scan drops `mcp_limits_scale.c`. `DISCREPANCY_UNITY` stays 561 and `DISCREPANCY_COVERAGE` stays 150. Andrew asked to archive the plan.
