<!-- markdownlint-disable MD024 -->

# Hydrogen MHD Connection Hardening (MCP limits and epoll)

**Date:** 2026-12-31 (PCT)
**Author:** Garnet (for Andrew)
**Status:** Complete 2026-12-31 (PCT). Test 47 version 1.7.0, run `test_47_20261231_013150_973679731_2040756`, is 23 pass and 0 fail in 21.692 s. See Closeout.
**Target:** Hydrogen MCP server and WebServer (libmicrohttpd).
**Related:** [`mcp.md`](/docs/H/core/subsystems/mcp/mcp.md), [`configuration.md`](/docs/H/core/configuration.md), [`mcp_endpoints.md`](/docs/H/api/mcp/mcp_endpoints.md)

## Summary

1. **Do first:** add per-pod MCP connection limits and an idle timeout, defaulting to 1000 connections, 1000 per IP and 300 seconds.
2. **Do later, or in the same change:** switch both MCP and WebServer from `select()` to `epoll` when available.

This is an implementation plan only. Line numbers refer to the working tree on 2026-12-31 (base `d287ac16f`). Source paths below are relative to `elements/001-hydrogen/hydrogen/src/`; `tests/` is relative to `elements/001-hydrogen/hydrogen/`; `docs/` is relative to the Philement root.

## Why

MCP starts its own MHD daemon without `MHD_OPTION_CONNECTION_LIMIT`, `MHD_OPTION_PER_IP_CONNECTION_LIMIT` or `MHD_OPTION_CONNECTION_TIMEOUT`. It therefore uses MHD's defaults: no idle timeout, no per-IP limit, and an overall limit just under `FD_SETSIZE` (about 1020 connections). MCP serves on every Amanapada pod, currently 5–6. Each pod has four MHD event-loop threads (`MCP.ThreadPoolSize` 4). An idle connection does not occupy one of those threads by itself, but it holds a socket and memory indefinitely, and enough of them prevent new clients from connecting. This applies before authentication, because MHD accepts the connection before Hydrogen checks the request.

Tonight's load tests (2026-12-30 evening PCT):

- In-cluster k6, returning visitors: 1000 VUs at 14,165 visits/min, p95 342 ms. p95 went over 3 s at 1300 VUs.
- Public path through Loader.io: about 1,900 req/s with 0 errors at 1,500 clients. At 10,000 clients, 3.9% of requests failed, while each Hydrogen pod used at most 0.12 core.

The MCP change is for stability. The epoll change is cheap hardening: Traefik reuses connections to Hydrogen and Hydrogen was nearly idle in these tests, so do not expect a measurable speedup. Epoll does remove the `select()` limit, under which MHD cannot watch file descriptors numbered 1024 or higher. Amanapada's live WebServer allows 2000 connections while still using `select()`.

## What

### Change 1: MCP connection limits (priority)

| JSON key under `MCP` | Default | Valid range | MHD option |
| --- | --- | --- | --- |
| `MaxConnections` | `1000` | 1–10000 | `MHD_OPTION_CONNECTION_LIMIT` |
| `MaxConnectionsPerIP` | `1000` | 1–10000 | `MHD_OPTION_PER_IP_CONNECTION_LIMIT` |
| `ConnectionTimeout` | `300` | 0–3600 seconds; `0` = no timeout | `MHD_OPTION_CONNECTION_TIMEOUT` |

All three are per pod and apply when the daemon starts, so changing them requires a restart. They are separate from the existing application-level `ConnectionMaxInFlight` and `ConnectionRatePerMinute`, which stay as they are. MHD immediately closes connections over either limit; the client sees a closed or reset connection, not an HTTP 429.

`MaxConnectionsPerIP` counts the direct TCP peer. MHD does not read `X-Forwarded-For`, so all public users arriving through the same Traefik pod count as one IP.

### Change 2: epoll (lower priority)

Use epoll when `MHD_is_feature_supported(MHD_FEATURE_EPOLL)` returns `MHD_YES`; otherwise keep `select()`. Log the chosen mode once per server at startup. No new config key is needed.

angrin has libmicrohttpd 1.0.11, the Hydrogen CMake build recorded 1.0.11 (`elements/001-hydrogen/hydrogen/build/CMakeCache.txt:770`), and the live Amanapada container (`festival-base:v3.1.6`) has libmicrohttpd-1.0.11. `MHD_USE_AUTO_INTERNAL_THREAD` also exists in this version and would choose epoll, then poll, then select. Prefer the explicit feature check below, because it makes the startup log exact.

Use the current flag name `MHD_USE_EPOLL_INTERNAL_THREAD`. The older `MHD_USE_EPOLL_INTERNALLY` has the same value but is marked deprecated in `/usr/include/microhttpd.h`, as is `MHD_USE_SELECT_INTERNALLY`.

## Where

### Change 1 locations

| File:line | Current role and required change |
| --- | --- |
| `config/config_mcp.h:32-89` | `MCPConfig` struct. Add the three fields after `ThreadPoolSize` (line 49). |
| `config/config_mcp.c:10-56` | `mcp_config_apply_defaults()`. Add defaults after line 30. Initial defaults come through `config/config_defaults.c:663-667`, which calls this function. |
| `config/config_mcp.c:221-410` | JSON loader `load_mcp_config()`. Read the keys after line 254; validate after line 400. |
| `config/config_mcp.c:412-482` | `dump_mcp_config()`. Add the three values after line 439. |
| `config/config.c:388`, `config/config.c:508` | Register the MCP loader and dump. No change needed. |
| `config/config_utils.c:499-508` | `PROCESS_INT` handling. Logs each value at debug level when the config loads at startup. |
| `mcp/mcp_http.c:544-581` | `mcp_start_listen()`. The daemon call (lines 553-561) currently passes no connection limits or timeout. Add the options before `MHD_OPTION_END`. |
| `globals.h:265-270` | Existing validation limits. Reuse them. |
| `mcp/mcp_dispatch.c:378-383` | Suspends the connection while an RPC runs. No change; see below. |
| `docs/H/core/subsystems/mcp/mcp.md:154-175` | Main MCP configuration table. Add rows after line 171 (`ThreadPoolSize`). |
| `docs/H/core/configuration.md:95-119` | MCP key validation table. Add rows after line 119. |
| `docs/H/api/mcp/mcp_endpoints.md` | MCP endpoint behaviour. Optionally note connection refusal and idle closure. |
| `docs/H/DEPLOYMENT.md:106-114` | Example MCP config. Adding the keys is optional because they have defaults. |
| `tests/unity/src/config/config_mcp_test_load_mcp_config.c:59`, `:122`, `:136` | Unity defaults and override tests. |
| `tests/unity/src/mcp/mcp_http_test_start_listen.c:20-25` | Startup test; initializes the config through `mcp_config_apply_defaults()`. |
| `tests/test_47_mcp.sh`, `docs/H/tests/test_47_mcp.md` | MCP integration test. Add the socket tests here. |

`PROCESS_INT` provides the load-time log, and `dump_mcp_config()` is the config dump (used by `dumpAppConfig()` at `api/system/appconfig/appconfig.c:33` and `handlers/handlers.c:276`). The integer fields need no cleanup. Test configs such as `tests/configs/hydrogen_test_47_mcp_sqlite.json` (`MCP` at line 79) can omit the new keys to keep testing the defaults.

### Existing WebServer pattern to copy

| File:line | What it does |
| --- | --- |
| `config/config_webserver.h:31-35` | Struct fields `max_connections`, `max_connections_per_ip`, `connection_timeout`. |
| `config/config_webserver.c:94-96` | Defaults: 200, 100 and 60 seconds. |
| `config/config_webserver.c:125-129` | Reads `WebServer.MaxConnections`, `WebServer.MaxConnectionsPerIP`, `WebServer.ConnectionTimeout`. |
| `config/config_webserver.c:140-155` | Validates against `globals.h`. WebServer requires a timeout of at least 1 second; MCP must differ here to allow 0. |
| `config/config_webserver.c:182-187` | Dumps the values. |
| `webserver/web_server_core.c:478-490` | Logs the values and passes the three MHD options. |

### Change 2 locations

| File:line | What it does |
| --- | --- |
| `webserver/web_server_core.c:463-477` | WebServer flags and the existing debug line "Using internal polling thread with select" (line 477). |
| `webserver/web_server_core.c:527` | WebServer started successfully. Add the visible polling log here. |
| `mcp/mcp_http.c:545-550` | MCP flags. |
| `mcp/mcp_http.c:580-581` | MCP listening log. Add the polling log after it. |
| `tests/unity/mocks/mock_libmicrohttpd.c:240-277`, `tests/unity/mocks/mock_libmicrohttpd.h:44-49` | Mock MHD. It does not currently define `MHD_is_feature_supported()`; add it. |

## How

### 1. Struct and defaults

`config/config_mcp.h`, after line 49:

```c
    int MaxConnections;
    int MaxConnectionsPerIP;
    int ConnectionTimeout; /* seconds of inactivity; 0 disables */
```

`config/config_mcp.c`, after line 30:

```c
    config->MaxConnections = 1000;
    config->MaxConnectionsPerIP = 1000;
    config->ConnectionTimeout = 300;
```

### 2. Load and validate

After line 254 in `config/config_mcp.c`:

```c
    {
        const char *keys[] = { "MaxConnections", "MaxConnectionsPerIP", "ConnectionTimeout" };
        json_t *mcp_section = json_is_object(root) ? json_object_get(root, "MCP") : NULL;
        size_t i;

        for (i = 0; success && json_is_object(mcp_section) && i < sizeof(keys) / sizeof(keys[0]); i++) {
            json_t *value = json_object_get(mcp_section, keys[i]);
            if (value && (!json_is_integer(value) ||
                          json_integer_value(value) < 0 ||
                          json_integer_value(value) > MAX_CONNECTIONS)) {
                log_this(SR_CONFIG, "MCP.%s must be a non-negative integer in range", LOG_LEVEL_ERROR, 1, keys[i]);
                success = false;
            }
        }
    }
    success = success && PROCESS_INT(root, mcp, MaxConnections, "MCP.MaxConnections", "MCP");
    success = success && PROCESS_INT(root, mcp, MaxConnectionsPerIP, "MCP.MaxConnectionsPerIP", "MCP");
    success = success && PROCESS_INT(root, mcp, ConnectionTimeout, "MCP.ConnectionTimeout", "MCP");
```

The pre-check is recommended because `PROCESS_INT` silently keeps the default for a non-integer value and casts large JSON integers to `int` (`config/config_utils.c:499-508`). Copying only the three `PROCESS_INT` lines also works and matches WebServer exactly.

After line 400, before `mcp_config_uploads_load()`:

```c
    if (success && (mcp->MaxConnections < MIN_CONNECTIONS || mcp->MaxConnections > MAX_CONNECTIONS)) {
        log_this(SR_CONFIG, "MCP.MaxConnections must be between %d and %d (got %d)", LOG_LEVEL_ERROR, 3,
                 MIN_CONNECTIONS, MAX_CONNECTIONS, mcp->MaxConnections);
        success = false;
    }
    if (success && (mcp->MaxConnectionsPerIP < MIN_CONNECTIONS_PER_IP ||
                    mcp->MaxConnectionsPerIP > MAX_CONNECTIONS_PER_IP)) {
        log_this(SR_CONFIG, "MCP.MaxConnectionsPerIP must be between %d and %d (got %d)", LOG_LEVEL_ERROR, 3,
                 MIN_CONNECTIONS_PER_IP, MAX_CONNECTIONS_PER_IP, mcp->MaxConnectionsPerIP);
        success = false;
    }
    if (success && (mcp->ConnectionTimeout < 0 || mcp->ConnectionTimeout > MAX_CONNECTION_TIMEOUT)) {
        log_this(SR_CONFIG, "MCP.ConnectionTimeout must be between 0 and %d seconds (got %d)", LOG_LEVEL_ERROR, 2,
                 MAX_CONNECTION_TIMEOUT, mcp->ConnectionTimeout);
        success = false;
    }
```

Do not reuse `MIN_CONNECTION_TIMEOUT`: it is 1 and would reject the MCP value 0. Leave `globals.h` and WebServer validation unchanged. There is no need to require `MaxConnectionsPerIP <= MaxConnections`; WebServer does not, and the smaller limit takes effect first. Zero is not accepted for either connection limit.

### 3. Dump and startup log

After `config/config_mcp.c:439`:

```c
    log_this(SR_CONFIG_CURRENT, "  MaxConnections: %d", LOG_LEVEL_DEBUG, 1, config->MaxConnections);
    log_this(SR_CONFIG_CURRENT, "  MaxConnectionsPerIP: %d", LOG_LEVEL_DEBUG, 1, config->MaxConnectionsPerIP);
    log_this(SR_CONFIG_CURRENT, "  ConnectionTimeout: %d", LOG_LEVEL_DEBUG, 1, config->ConnectionTimeout);
```

The loader already logs each key through `PROCESS_INT`. Add one visible line after the MCP listening log at `mcp/mcp_http.c:580-581`:

```c
    log_this(SR_MCP, "MCP connection limits: max %d, per IP %d, idle timeout %d s", LOG_LEVEL_STATE, 3,
             cfg->MaxConnections, cfg->MaxConnectionsPerIP, cfg->ConnectionTimeout);
```

### 4. Start the MCP daemon with the limits

Add these three options to `MHD_start_daemon()` between `mcp/mcp_http.c:560` and `:561`:

```c
                                  MHD_OPTION_CONNECTION_LIMIT, (unsigned int)cfg->MaxConnections,
                                  MHD_OPTION_PER_IP_CONNECTION_LIMIT, (unsigned int)cfg->MaxConnectionsPerIP,
                                  MHD_OPTION_CONNECTION_TIMEOUT, (unsigned int)cfg->ConnectionTimeout,
```

The existing Unity mock of `MHD_start_daemon()` ignores its variadic arguments, so these extra options do not break it.

### Streams and the timeout

MCP does not keep long-lived streams open:

- MCP server responses are complete in-memory responses (`MHD_create_response_from_buffer()`), normally JSON.
- An authenticated `GET` on the MCP path returns 405 (`mcp/mcp_http.c:751-755`). Other GETs are short health and metadata responses.
- The only suspend/resume use in `mcp/` is `mcp/mcp_dispatch.c:378-383`, which suspends the connection while an RPC runs, up to `MCP.RequestTimeoutSeconds` (default 30; 60 on Amanapada).
- MCP sessions are logical records, not open sockets. Closing an idle connection does not delete a session; sessions have their own `SessionIdleTimeoutSeconds` (default 900). Amanapada uses stateless sessions.

`MHD_OPTION_CONNECTION_TIMEOUT` is documented as seconds of **inactivity**, with zero meaning no timeout (`/usr/include/microhttpd.h:1693-1701`). Reading and writing data resets the timer. It is not a maximum request duration. Suspended connections do not time out, still count toward both connection limits, and get a fresh timer when resumed.

Use the proposed default of **300 seconds**. It matches Traefik's public entrypoint idle timeout (300 s) and is well above Amanapada's 60-second RPC timeout. If SSE or another persistent stream is added later, either send data or heartbeats more often than this timeout, or set a per-connection timeout with `MHD_set_connection_option()` and `MHD_CONNECTION_OPTION_TIMEOUT`. Because any activity resets the timer, a client that sends a byte occasionally can still hold a connection; the two connection limits bound how many such connections can exist.

### 5. Switch to epoll

Both servers currently pass `MHD_USE_INTERNAL_POLLING_THREAD`, `MHD_USE_SELECT_INTERNALLY`, `MHD_ALLOW_SUSPEND_RESUME`, optionally `MHD_USE_DUAL_STACK`, plus `MHD_USE_DEBUG | MHD_USE_ERROR_LOG`, and both pass `MHD_OPTION_THREAD_POOL_SIZE`. `MHD_USE_SELECT_INTERNALLY` has the same value as `MHD_USE_INTERNAL_POLLING_THREAD`.

Epoll works with all of these flags. It conflicts with `MHD_USE_THREAD_PER_CONNECTION` and with the other polling choices `MHD_USE_POLL` and `MHD_USE_AUTO`. Neither server uses those. Keep the remaining flags unchanged and do not add `MHD_USE_AUTO` on top of the explicit check.

Replace both `mcp/mcp_http.c:546` and `webserver/web_server_core.c:466` with:

```c
    if (MHD_is_feature_supported(MHD_FEATURE_EPOLL) == MHD_YES) {
        flags |= MHD_USE_EPOLL_INTERNAL_THREAD;
    } else {
        flags |= MHD_USE_INTERNAL_POLLING_THREAD; /* select() fallback */
    }
```

Add the MCP log after the listening log at lines 580-581:

```c
    log_this(SR_MCP, "MCP polling mode: %s", LOG_LEVEL_STATE, 1,
             (flags & MHD_USE_EPOLL) ? "epoll" : "select");
```

For WebServer, remove the old debug line at `webserver/web_server_core.c:477` and add this after line 527, so the message appears only after a successful start:

```c
    log_this(SR_WEBSERVER, "Web server polling mode: %s", LOG_LEVEL_STATE, 1,
             (flags & MHD_USE_EPOLL) ? "epoll" : "select");
```

`LOG_LEVEL_STATE` makes the choice visible without debug logging. These are the only two MHD daemons in Hydrogen.

Add a weak mock to `tests/unity/mocks/mock_libmicrohttpd.c`, after line 277:

```c
__attribute__((weak))
enum MHD_Result MHD_is_feature_supported(enum MHD_FEATURE feature) {
    return feature == MHD_FEATURE_EPOLL ? MHD_YES : MHD_NO;
}
```

This follows the existing weak mocks. Add a controllable return value to test the fallback branch in Unity.

### 6. Docs

Add the three keys to the two documentation tables listed under Where. Other example configs can stay unchanged, since omitting the keys selects the defaults.

## Config

Deploy the new Hydrogen binary **before** adding these keys; the old binary does not enforce them. Merge into the existing `MCP` object of Amanapada's config, `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json` (`/tnt/hydrogen/hydrogen-amanapada.json` inside the pod; `MCP` starts at line 97). Back up the file first and roll the pods afterwards.

```json
{
  "MCP": {
    "MaxConnections": 1000,
    "MaxConnectionsPerIP": 1000,
    "ConnectionTimeout": 300
  }
}
```

Watch for closed connections after the roll. `MaxConnectionsPerIP` counts the direct TCP peer. With Traefik in front, 1000 is the shared allowance for each Traefik pod connecting to each Hydrogen pod. If legitimate MCP traffic reaches that, raise it. Do not use 50 or 100 behind a proxy: every visitor through that proxy would share the cap. Use the existing MCP rate and in-flight limits to restrict individual users. The C loader still accepts 1–10000 so a direct deployment can set a smaller limit on purpose.

No config is needed for epoll.

## Testing

1. **Unity config:** in `config_mcp_test_load_mcp_config.c`, assert defaults 1000/1000/300. Load custom values and assert them. Accept the boundaries (1 and 10000 for both limits, 0 and 3600 for the timeout). Reject negative values, 0 for either connection limit, 10001, and timeout 3601. If the strict pre-check is added, also reject strings, fractional numbers and integers larger than an `int`. Run the dump smoke test.
2. **Per-IP limit:** on a local Hydrogen, set `MCP.Interface` to `0.0.0.0`, `MaxConnections` 10, `MaxConnectionsPerIP` 3 and `ConnectionTimeout` 30.

   ```bash
   PORT=3100
   trap '' PIPE
   for fd in 3 4 5 6; do
     eval "exec $fd<>/dev/tcp/127.0.0.1/$PORT"
     sleep 0.2
   done
   for fd in 6 3 4 5; do
     printf 'GET /mcp/healthz HTTP/1.1\r\nHost: localhost\r\n\r\n' >&"$fd" 2>/dev/null
     if IFS= read -r -t 2 line <&"$fd"; then
       echo "fd $fd: $line"
     else
       echo "fd $fd: closed"
     fi
   done
   ```

   The first three connections must return HTTP 200; the fourth must be closed. Run `exec 3>&-` and confirm a new connection from `127.0.0.1` works. To check independence between addresses, keep three connections open from `127.0.0.1` and confirm that a request through `socat - TCP:127.0.0.1:3100,bind=127.0.0.2` still succeeds.
3. **Total limit:** set `MaxConnections` 3 and `MaxConnectionsPerIP` 10. Open three connections split between `127.0.0.1` and `127.0.0.2`. The fourth, from either address, must be closed. Close one and confirm a new connection works.
4. **Idle timeout:** with `ConnectionTimeout` 3, open a socket and send nothing. MHD should close it after about 3 seconds (allow a few seconds of margin). Repeat with a partial request: send `GET /mcp/healthz HTTP/1.1` followed by CRLF, without the blank line. Then send a keep-alive health request every 1–2 seconds for 8 seconds on one socket; it must stay open and answer each time.
5. **Disabled timeout:** with `ConnectionTimeout` 0, an idle socket must remain open for 10 seconds.
6. **Normal MCP:** run Test 47. Use `Mcp.Sleep` for 4 seconds with `RequestTimeoutSeconds` 10 and `ConnectionTimeout` 2, and confirm the suspended RPC still returns its response. Confirm an authenticated GET still returns 405 and that a session remains usable after its connection was idle-closed.
7. **epoll:** on Linux, both servers log `polling mode: epoll`, and `ls -l /proc/<pid>/fd` for Hydrogen shows `anon_inode:[eventpoll]`. Start MCP on an IPv6 `::` interface to check dual-stack. Run a normal WebServer request and an MCP RPC, then shut down cleanly. In Unity, make the mock return `MHD_NO` and check that both servers log `select`.
8. Build Hydrogen normally and run cppcheck. After deploying, check the startup logs on every pod.

## Rollback

- **Disable the MCP timeout:** set `"ConnectionTimeout": 0` under `MCP` and roll the pods. This restores the previous behaviour for timeouts only.
- **Restore the new defaults:** remove all three keys and roll. The result is 1000 connections, 1000 per IP and 300 seconds, **not** the old unrestricted behaviour.
- **Relax the connection limits:** raise `MaxConnectionsPerIP` and/or `MaxConnections` up to 10000 and roll.
- **Restore the old MCP behaviour exactly, or roll back epoll:** redeploy the previous Hydrogen binary and roll. Epoll has no config switch; alternatively restore `flags |= MHD_USE_SELECT_INTERNALLY;` and the original logs in the two files, then rebuild.

Remove the three new keys when rolling back the binary, so the config does not contain settings the old binary ignores. No database or data migration is involved.

## Implementation record (2026-12-31)

Source for changes 1 and 2 is in the tree. The per-IP default is **1000**, not the 100 this plan first wrote. [LIMITS_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/LIMITS_HARDENING_PLAN_COMPLETE.md) Phase 4 requires that default because the cap counts the proxy address. The loader still accepts 1–10000.

Landed:

- `MCP.MaxConnections`, `MCP.MaxConnectionsPerIP`, and `MCP.ConnectionTimeout` in `config_mcp.h` / `config_mcp.c`, with the strict integer pre-check and a timeout of 0 allowed.
- Both daemons select `MHD_USE_EPOLL_INTERNAL_THREAD` when `MHD_is_feature_supported(MHD_FEATURE_EPOLL)` is `MHD_YES`, and log the mode at `LOG_LEVEL_STATE` after a successful start.
- Unity coverage in `config_mcp_test_load_mcp_config.c`, `mcp_http_test_start_listen.c`, and `web_server_core_test_run_web_server.c`. The MHD mock records the daemon flags and the three limit options, and can force the select fallback.
- Test 47 records `mhd_limits`, `mhd_poll`, and `web_poll` from the startup log. Checked-in configs omit the keys and therefore expect 1000/1000/300 and epoll.
- Docs: `mcp.md`, `configuration.md`, `mcp_endpoints.md`, `DEPLOYMENT.md`, `test_47_mcp.md`, and the config schema.

Not in this change:

- The socket refusal, idle-timeout, and suspended-RPC procedures in Testing items 2–6. Test 47 does not open raw sockets or set `ConnectionTimeout` below `RequestTimeoutSeconds`.
- The limiter table below. That work belongs to [LIMITS_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/LIMITS_HARDENING_PLAN_COMPLETE.md) Phase 1. The approved table is a hash of 32768 slots. The 4096 figure in that plan is only the temporary linear-scan cap in section 1.7a. Do not implement the sketch in this file.

`MCPConfig` grew inside `AppConfig`, and `hydrogen.h` includes that header. The trial ninja rules depend on each `.c` file, not on headers, so `mkq` would keep objects that were compiled against the old layout. The owner runs `zsh -ic 'mkt'`, then `zsh -ic 'mku config_mcp_test_load_mcp_config'`, `zsh -ic 'mku mcp_http_test_start_listen'`, `zsh -ic 'mku web_server_core_test_run_web_server'`, and `zsh -ic 'mkp'`. Test 47 is the blackbox check. `zsh -ic 'mks'` covers the Test 47 script.

<!-- 2026-12-31 PCT Garnet: added limiter table section -->
## MCP limiter table (`src/mcp/mcp_limits.c`)

**Not part of the connection-limit change.** LIMITS_HARDENING Phase 1 is the approved design. The notes below are the earlier sketch.

**What we need:** the per-pod limiter must track every active caller, not 128. Default **32768** slots, configurable.

**Where it is today:**

- `#define MCP_LIMIT_SLOTS 128` (line 14) is a fixed static array of `McpLimitSlot` (used, user_id, kind[16], client*, in_flight, tokens, last_ms). Each slot is about 60 bytes plus the client string.
- Lookup (lines 61-85) is a linear scan with `strcmp` under one global `mcp_limit_lock`, on every MCP request.
- There is no eviction. Once 128 distinct (user, kind, client) keys are seen, new callers have no slot.

**How to change it:**

1. Add config `MCP.LimiterSlots` (default 32768, min 128) in the MCP config section. Allocate the table at startup instead of using the static array.
2. Replace the linear scan with a hash on (user_id, kind, client), using open addressing or buckets, so lookup is O(1). Memory at 32768 is about 3-4 MB per pod.
3. Evict a slot when `in_flight == 0` and `now - last_ms` is more than 10 min (`MCP.LimiterIdleMs`, default 600000). If the table is full, evict the oldest idle slot. If none is idle, reject the call with 503 and log a warning once per minute.
4. Free `client` when a slot is evicted. Keep the global lock, since the critical section becomes tiny; striping it is optional.
5. Expose slots used and slots evicted on `/metrics` or the status endpoint, so CCC can watch them.
6. Tests: fill past capacity, check that idle eviction frees slots, and check that in-flight slots are never evicted.

**Interim:** if the hash change slips, raising `MCP_LIMIT_SLOTS` to 4096 alone is safe. Past that, the linear scan under the lock starts to cost real latency.

## Closeout

**Status:** Complete 2026-12-31 (PCT). Test 47 version 1.7.0, run `test_47_20261231_013150_973679731_2040756`, recorded 23 pass and 0 fail in 21.692 s. Each of the eight enabled engines logged `MCP connection limits: max 1000, per IP 1000, idle timeout 300 s`, `MCP polling mode: epoll`, and `Web server polling mode: epoll`. The disabled-MCP run logged the WebServer epoll line only.

Variances:

- Testing items 2–6 stay manual. Test 47 checks the three startup log lines and does not open raw sockets or set `ConnectionTimeout` below `RequestTimeoutSeconds`.
- `MCP.MaxConnectionsPerIP` default is 1000. The first draft of this plan used 100. The loader still accepts 1–10000.
- The limiter-table appendix was not implemented.
- The live Amanapada JSON was not edited. Deploy the binary before adding the three keys.
- Test 91 failed once on `variableScope` for `opt` in `tests/unity/mocks/mock_libmicrohttpd.c`. The declaration was moved into the loop (file time 01:14 PCT) before this Test 47 run (01:31 PCT). A later `mkp` transcript was not saved.
- Nothing was committed.

**Accomplished:**

- `MCP.MaxConnections`, `MCP.MaxConnectionsPerIP`, and `MCP.ConnectionTimeout` in `src/config/config_mcp.h` and `src/config/config_mcp.c`, with a strict integer pre-check. Timeout 0 is allowed. Defaults are 1000, 1000, and 300.
- `src/mcp/mcp_http.c` and `src/webserver/web_server_core.c` use `MHD_USE_EPOLL_INTERNAL_THREAD` when `MHD_is_feature_supported(MHD_FEATURE_EPOLL)` is `MHD_YES`, and log the mode at `LOG_LEVEL_STATE` after a successful start.
- Unity: `config_mcp_test_load_mcp_config.c`, `mcp_http_test_start_listen.c`, `web_server_core_test_run_web_server.c`. The MHD mock records daemon flags and the three limit options and can force the select fallback. The implementation sitting ran those three binaries at 15/15, 10/10, and 9/9 before the owner rebuilt.
- Test 47 records `mhd_limits`, `mhd_poll`, and `web_poll`. Checked-in configs omit the keys.
- Docs: `mcp.md`, `configuration.md`, `mcp_endpoints.md`, `DEPLOYMENT.md`, `test_47_mcp.md`. Schema `tests/artifacts/hydrogen_config_schema.json` has an MCP object with `additionalProperties` true and the three keys.

**Lessons learned:**

- `PROCESS_INT` keeps the previous value for a non-integer and casts a large JSON integer to `int`. The pre-check has to reject those before `PROCESS_INT` stores them.
- Inserting fields into `MCPConfig` shifts `AppConfig`, because `hydrogen.h` includes that header. Trial ninja rules depend on the `.c` file, so `mkq` keeps objects compiled against the old layout. The owner runs `mkt` after this kind of change.
- `.lintignore-c` mentions `variableScope` in a comment and does not suppress it. Declare the variable in the tightest scope.
- `MaxConnectionsPerIP` counts the direct TCP peer. A default of 100 shares one allowance across every client of one proxy address.

**Handoff:**

- Next plan: [LIMITS_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/LIMITS_HARDENING_PLAN_COMPLETE.md) Phase 1. It was approved and not started when this plan closed. It closed later the same day. Ship the hash table with default 32768. Do not implement the sketch above, and do not ship the 4096 linear-scan cap unless the hash table slips.
- The schema already has an MCP object. Merge `LimiterSlots` into it. Do not set `additionalProperties` to false, and do not add the Blobs keys until Phase 3.
- Another field in `MCPConfig` shifts `AppConfig` again. The owner runs `mkt`, not `mkq`.
- Phase 4 documentation is still open. WebServer defaults stay 200 / 100 / 60.
- Leave the live Amanapada JSON alone until the binary that understands the keys is deployed.

**Working Log:**

- 2026-12-31: Connection limits and epoll landed. Per-IP default set to 1000. Limiter appendix left for Limits Hardening Phase 1.
- 2026-12-31: Test 91 reported `variableScope` on `mock_libmicrohttpd.c`. The `opt` declaration moved into the loop.
- 2026-12-31: Owner reported Test 47 passed. Run `test_47_20261231_013150_973679731_2040756` is 23/23 on version 1.7.0. Plan archived.
