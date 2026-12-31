# Hydrogen database reconnect, readiness and live query cache refresh plan

Status: proposed, not implemented. Written 2026 Dec 31 for Dev. Decisions recorded 2026 Dec 31 (section 12).
Scope: Hydrogen database queues, readiness, and the API/Conduit/MCP paths that use them, plus one amanapada Lua change. Section 10 adds live refresh of the query table cache (QTC) over NATS. Section 11 is a separate later phase: a local JWT and session validity cache.
Rule: new behavior is project- and database-agnostic and controlled by config. Database reconnect is **on by default from the first release** (Andrew, 2026 Dec 31: "Let's turn it on everywhere, no reason to wait 7d."). Readiness drain stays **off by default** and is turned on for amanapada. Live QTC refresh and the JWT cache are **inert unless configured**.

## 1. Background: the 2026 Dec 31 incident

- Since 2026 Dec 30 23:41 PCT, all pods of `deploy/amanapada-hydrogen-web` (namespace `t-amanapada`) serve web on port 7000 and MCP on port 7002.
- At **05:02:56 PCT**, pod `amanapada-hydrogen-web-7667c7c85c-wkn9l` lost its slow-queue connection. VictoriaLogs, subsystem `DQM-AMANAPADA-04-S`:
  - `database_engine_execute: query_id=conduit_979_1798718562 failed after 1 attempt(s) (other): FATAL: terminating connection due to administrator command ERROR: odyssey: ... remote server read/write error ... Connection reset by peer`
  - `PostgreSQL health check: connection status is not OK: 1`
  - `Database connection lost - will retry`
  - From 05:02:57 onward, every few seconds: `PostgreSQL execute_query: Failed to set statement timeout`, `PostgreSQL execute_query: PQexec returned NULL`, `database_engine_execute: ... failed after 1 attempt(s) (transport): no connection to the server`.
- It never reconnected. The other four pods kept working; their slow queue still reached the database.
- MCP tool calls run Lua, and Lua queries go to the slow queue (`queue_type_hint = 0`, `DB_QUEUE_SLOW`). From about 09:16 PCT, MCP calls failed some of the time with `auth lookup failed: no connection to the server`. By about 11:17 PCT every public call failed.
- A direct `tools/call Amanapada.get_tree_usage` to each pod IP on port 7002 at 11:29 PCT: `wkn9l` failed; `82cwr`, `9zvg5`, `h49md` and `hb97r` succeeded.
- A rolling restart ran from 11:29:37 to 11:29:59 PCT. After it, 10 of 10 public MCP calls succeeded.
- The Traefik IngressRoute `t-amanapada/amanapada` sends `/amanapada/mcp` to service `amanapada-hydrogen-mcp` port 7002 with `strategy: leasttime`. A pod that fails immediately answers faster than a healthy pod, so `leasttime` probably kept sending MCP traffic to `wkn9l`. This is likely, not proven: there are no per-pod Traefik logs.
- Readiness never failed, because `/api/system/readiness` only reports startup completion (see section 3.4). Kubernetes and Traefik kept `wkn9l` in rotation for more than 6 hours.

## 2. What Andrew asked for

> "In general a database connection needs to be retried and if ultimately unsuccessful it should stop accepting connections I'd imagine?"

Two parts:

1. **Retry.** A lost connection is reconnected with jittered exponential backoff, on every queue and every engine.
2. **Stop accepting.** If a required database stays down past a threshold, the pod reports not-ready, so Kubernetes and Traefik stop sending it traffic. Requests that still arrive get a fast 503 with `Retry-After`. Liveness stays OK. The pod becomes ready again by itself once it reconnects.

## 3. Current code (read 2026 Dec 31, commit 5c2afb062)

Paths are relative to `elements/001-hydrogen/hydrogen/`.

### 3.1 Heartbeat does not reconnect a dead connection

`src/database/dbqueue/heartbeat.c`, `database_queue_perform_heartbeat` (line 367):

- If `persistent_connection` exists, it calls `database_engine_health_check`. On failure it sets `is_connected = false`. It does **not** set `need_reconnect`, and it does not close or clear the dead handle.
- `need_reconnect = true` only when `persistent_connection` is NULL, or when its mutex looks corrupted.
- Only then does it call `database_queue_check_connection`.
- On a change from connected to disconnected it logs `Database connection lost - will retry` (ALERT), but nothing retries.

This is the bug behind the incident.

### 3.2 The worker loop

`src/database/dbqueue/process.c`, `database_queue_worker_thread`:

- Each queue (Lead, slow, medium, fast, cache) has one worker thread. The loop calls `database_queue_perform_heartbeat` when `heartbeat_interval_seconds` has passed. That interval is hard-coded to 30 in `create_lead_api.c` line 60 and `create_worker.c` line 75.
- The same thread runs `database_queue_process_single_query`.

`database_queue_process_single_query`:

- If `persistent_connection` exists, it executes the query even when the connection is dead. The dead handle stays non-NULL, so every query fails with a transport error.
- If there is no handle, it retries `database_queue_check_connection` only for `mysql://` connection strings. Otherwise it falls into the "simulate processing time" branch, and the waiter gets no result until its timeout.
- Failures are returned as they are. There is no reconnect and no retry.

### 3.3 Engine retry does not reconnect

`src/database/database_engine.c`, `database_engine_execute`:

- Retries only when `request->max_retries > 0`. The default is 0, and the incident logs show `failed after 1 attempt(s)`.
- A retry calls the engine again on the **same** handle. It never reconnects, so retrying a dead connection cannot succeed.
- It retries `DB_ERR_TRANSPORT` and `DB_ERR_TIMEOUT`, and sleeps 1, 2, 4, ... seconds (capped at 30) between attempts.

Error classification (`DatabaseErrorClass` in `src/database/database.h`):

- PostgreSQL `src/database/postgresql/query.c`: `PQexec` returning NULL gives `DB_ERR_TRANSPORT`. By SQLSTATE: `08` gives TRANSPORT; `40` and `53` give TRANSPORT; `57` gives TIMEOUT.
- The incident's `FATAL: terminating connection due to administrator command` came back as a result with SQLSTATE class 57, and was logged as `(other)`. So it was not classed as a connection loss.
- PostgreSQL runs `SET statement_timeout` before each query. On a dead connection that fails first (`Failed to set statement timeout`), and the failure is ignored.
- MySQL and MariaDB match message text ("server has gone away", "Lost connection", ...). They also set `MYSQL_OPT_RECONNECT`, so the client library may reconnect silently. Server-side prepared statements are lost in that case.
- SQLite maps BUSY and LOCKED to TRANSPORT. SQLite is a local file, so "reconnect" means reopening the file.
- DB2 maps `08` to TRANSPORT and `57` to TIMEOUT.
- MSSQL and Firebird have their own classification (`mssql/query.c`, `firebird/query.c`).
- Transaction blocks (`src/database/dbqueue/transaction_query.c`) set `DB_ERR_OTHER` on failure, so a connection loss inside a transaction block is not marked as transport.

Health checks: every engine has one (`postgresql_health_check`, `mysql_health_check`, `mariadb_health_check`, `sqlite_health_check`, `db2_health_check`, `mssql_health_check`, `firebird_health_check`), reached through `database_engine_health_check`.

Prepared statements: `database_engine_cleanup_connection` (`database_engine.c` line 471) unprepares and frees the handle's prepared statement cache before disconnecting. A new handle starts with an empty cache, so statements are prepared again on first use. Reconnect must always go through this cleanup, and must never reuse a handle that a client library reconnected by itself without clearing its cache.

### 3.4 Readiness only reflects startup

`src/api/system/readiness/readiness.c`, `handle_system_readiness_request`:

- `ready = (server_ready != 0) || (db_ready && readiness.expected > 0)`.
- `server_ready` is set once, when all Lead queues finish startup, and is never cleared afterwards.
- So after startup, readiness stays 200 even if every database connection is dead.

`src/api/system/health/health.c` always returns 200. That is correct for liveness.

`src/api/api_service.c` around line 685 has a readiness gate: while `server_ready == 0`, paths starting with `conduit/` get 503 "Server is starting".

### 3.5 MCP

- `src/mcp/mcp_http.c`: when bearer validation fails with `MCP_AUTH_REJECT_UNAVAILABLE`, MCP already returns HTTP 503 `{"error":"Authentication service unavailable"}`. `mcp_queue_auth_json` adds `Retry-After` when its `retry_after` argument is above 0.
- The incident error came later, inside the Lua tool. `amanapada/mcp/lua/Gate.lua`, `G.authenticate` line 284: `if rerr then return nil, "auth lookup failed: " .. rerr end`. Line 447 does the same for the verification query. Tools return `G.err(aerr)`, which is a tool result with `isError: true` and HTTP 200.

### 3.6 Kubernetes probes (cluster, `deploy/amanapada-hydrogen-web`)

- liveness: `/api/system/health` port 7000, initialDelay 10, period 30, timeout 1, failureThreshold 3.
- readiness: `/api/system/readiness` port 7000, initialDelay 5, period 10, timeout 1, failureThreshold 3, successThreshold 1.
- startup: `/api/system/readiness` port 7000, period 5, failureThreshold 420.
- preStop: `sleep 5`. Strategy: RollingUpdate, maxSurge 100%, maxUnavailable 0.
- Services `amanapada-hydrogen-web` (7000) and `amanapada-hydrogen-mcp` (7002) select the same pods, so readiness drains both.
- The deployment manifest is not in the amanapada repo. `amanapada/k8s/` only has `amanapada-signin-probe.yaml`.

## 4. Design

### 4.1 Config

New optional object `Databases.Reconnect`, plus optional per-connection keys. All keys are optional. With the defaults below, reconnect is on. A deployment that wants today's behavior sets `Databases.Reconnect.Enabled: false`.

| Key | Type | Default | Validation |
| --- | --- | --- | --- |
| `Databases.Reconnect.Enabled` | bool | `true` from the first release | Turns on reconnect, query retry-once, and connection-state tracking. Set `false` to keep the old behavior. |
| `Databases.Reconnect.InitialDelayMs` | int | `250` | 50–10000 |
| `Databases.Reconnect.MaxDelayMs` | int | `5000` | ≥ InitialDelayMs, ≤ 300000 |
| `Databases.Reconnect.Multiplier` | number | `2.0` | 1.0–4.0 |
| `Databases.Reconnect.JitterPercent` | int | `20` | 0–50. Delay is multiplied by a random factor in [1 − j/100, 1 + j/100]. |
| `Databases.Reconnect.HeartbeatSeconds` | int | `2` | 1–60. Heartbeat interval for queues of databases using reconnect. Replaces the hard-coded 30 only when `Enabled` is true. |
| `Databases.Reconnect.QueryRetryOnce` | bool | `true` | Allows one reconnect-and-retry inside the query path, only when safe (4.4). |
| `Databases.Reconnect.QueryRetryBudgetMs` | int | `1000` | 0–10000. Longest time the query path spends on its one reconnect attempt. |
| `Databases.Reconnect.ReadinessDrain` | bool | `false` | When true, readiness reports 503 while a required database is unavailable. |
| `Databases.Reconnect.UnavailableAfterSeconds` | int | `10` | 5–3600. Configurable. Time from detecting that any queue of a required database is disconnected until that database is marked unavailable and, with drain on, the pod reports not-ready. |
| `Databases.Reconnect.RetryAfterSeconds` | int | `5` | 1–300. Value of the `Retry-After` header on 503 responses. |
| `Databases.Connections[].Required` | bool | `true` | Only used when `ReadinessDrain` is true. A database with `Required: false` never makes the pod not-ready. |
| `Databases.Connections[].Reconnect` | bool | value of `Enabled` | Per-database override. |

Validation rules, in `src/config/config_databases.c`, next to the existing `PROCESS_INT`/`PROCESS_BOOL` reads:

- Wrong type or out of range: log ERROR `Config: Databases.Reconnect.<Key>=<value> is invalid (<reason>); using default <default>` and use the default. Do not refuse to start, so a typo cannot take a deployment down.
- `ReadinessDrain: true` with `Enabled: false`: log ALERT `Config: Databases.Reconnect.ReadinessDrain needs Databases.Reconnect.Enabled; drain disabled` and treat drain as false.
- If the effective `HeartbeatSeconds` is greater than `UnavailableAfterSeconds` / 2, log ALERT `Config: Databases.Reconnect.HeartbeatSeconds=<h> delays detection beyond half of UnavailableAfterSeconds=<u>`. Keep the configured values, since both are still valid on their own.
- After applying any overrides, if `InitialDelayMs` > `MaxDelayMs`, log ALERT and reset both to their defaults.
- Unknown keys inside `Databases.Reconnect`: log ALERT `Config: unknown key Databases.Reconnect.<Key> ignored`.
- Config is read at startup only (Hydrogen reloads config on restart), so changes need a rollout.

Recommended amanapada settings, once the feature is tested: `ReadinessDrain: true`, defaults otherwise (`Enabled` is already `true`).

Behavior change with the default on: every deployment gets a 2 s heartbeat on each queue (skipped when that connection ran a successful query within the last 2 s), reconnect attempts after a loss, and the safe retry-once in the query path. Readiness and the 503 gates do not change unless `ReadinessDrain` is also true.

### 4.2 Connection state machine (per queue)

Each `DatabaseQueue` gets these fields, used only when reconnect is enabled for its database:
`conn_state`, `reconnect_attempts`, `next_reconnect_at_ms`, `disconnected_since` (0 when connected), `last_error` (short text).

States:

- **CONNECTED**: handle exists and last health check or query succeeded.
- **LOST**: the handle exists but is dead, or a query failed with a connection-class error. Entered from the heartbeat or the query path.
- **BACKOFF**: the dead handle has been cleaned up, and the next attempt is scheduled at `next_reconnect_at_ms`.
- **CONNECTING**: a reconnect attempt is running on the worker thread.
- Back to **CONNECTED** on success. Back to **BACKOFF** with the next delay on failure.

Transitions:

1. CONNECTED → LOST: health check fails on an existing handle, or a query returns a connection-class error (4.3). Set `disconnected_since = now` (monotonic clock) if it is 0. Log ALERT `<label>: Database connection lost (<reason>); reconnect scheduled in <ms> ms`.
2. LOST → BACKOFF: under `connection_lock`, call `database_engine_cleanup_connection(persistent_connection)` (this also clears the prepared statement cache), set `persistent_connection = NULL`, `is_connected = false`. Compute the first delay.
3. BACKOFF → CONNECTING: when `now >= next_reconnect_at_ms`, on the worker thread. Log STATE `<label>: Reconnect attempt <n>`.
4. CONNECTING → CONNECTED: `database_queue_check_connection` succeeds. Reset attempts and `disconnected_since`. Log STATE `<label>: Database reconnected after <n> attempt(s), <seconds> s disconnected`. For a Lead queue with `bootstrap_completed`, the existing bootstrap reload in `database_queue_handle_connection_success` still runs.
5. CONNECTING → BACKOFF: failure. `reconnect_attempts++`. Delay = min(MaxDelayMs, round(min(MaxDelayMs, InitialDelayMs × Multiplier^(attempts−1)) × jitter)). The ceiling applies after jitter, so with defaults no wait exceeds 5000 ms. Log ALERT `<label>: Reconnect attempt <n> failed; next attempt in <ms> ms` on attempts 1, 2, 3, then every 10th attempt, to avoid log floods.

Backoff never sleeps on the worker thread. When reconnect is enabled, `database_queue_worker_thread` sets its `sem_timedwait` timeout to the earliest of: 1 s, the time until `next_reconnect_at_ms`, and the time until the next heartbeat (minimum 50 ms). This keeps the initial 250 ms delay from being rounded up to a full second. When reconnect is disabled, keep the existing 1 s wait. Queries that arrive while a queue is disconnected either make the one allowed attempt (4.4) or fail fast (4.5).

Timing limits for reconnect-enabled queues:

- Each background reconnect attempt and each health check must finish within 2 s, using the engine's connection and statement timeouts. The readiness endpoint does not depend on these calls finishing, because it computes elapsed time from atomic fields (4.6).
- Publish `disconnected_since` as an atomic value as soon as the failure is detected, **before** cleaning up the handle or attempting to reconnect. Repeated failures and reconnect attempts never reset it. Only a successful reconnect clears it.
- With default settings, an idle dead connection is detected within about 2–3 s (2 s heartbeat plus scheduling). A query on a dead connection detects it immediately.
- `UnavailableAfterSeconds` counts from detection. Hydrogen cannot know the exact moment an idle connection was terminated on the server.

Locking: the worker thread owns its connection. `connection_lock` is still taken when replacing or clearing the handle, as `database_queue_handle_connection_success` does today. Readiness reads only atomic state fields.

Every queue type uses the same code, because Lead, slow, medium, fast and cache queues all run `database_queue_worker_thread` and `database_queue_perform_heartbeat`. No per-type branches.

### 4.3 What counts as a connection-class error

Add one generic classifier, `database_error_is_connection_loss(DatabaseEngine engine, const QueryResult *result, bool handle_dead)`, in a new file `src/database/database_reconnect.c`. It returns true when:

- `handle_dead` is true: the engine health check fails, or for PostgreSQL `PQstatus` is not `CONNECTION_OK`.
- `result->error_class == DB_ERR_TRANSPORT`.
- PostgreSQL or DB2 SQLSTATE class `08`, or `57P01`, `57P02`, `57P03`. `57014` (query canceled) is **not** a connection loss.
- The message contains `no connection to the server`, `server closed the connection unexpectedly`, `connection reset`, `terminating connection due to administrator command`, `Connection refused`, `could not receive data from server`, `could not send data to server`, `SSL connection has been closed unexpectedly`.
- MySQL/MariaDB: client errors 2002, 2003, 2006, 2013, 2055, or the existing message matches.
- MSSQL/Firebird: their existing transport classification, plus a failed health check.
- SQLite: the database file was closed or cannot be opened (`SQLITE_IOERR`, `SQLITE_CANTOPEN`, `SQLITE_NOTADB`). BUSY and LOCKED are not connection loss.

To make SQLSTATE available, add an optional `char sqlstate[6]` to `QueryResult`, filled by the PostgreSQL and DB2 engines. Engines that do not have SQLSTATE leave it empty.

Also fix the PostgreSQL path so that a failed `SET statement_timeout` on a dead connection marks the result as transport, instead of continuing to the real query.

Transaction blocks: in `transaction_query.c`, keep the engine's error class and SQLSTATE instead of always setting `DB_ERR_OTHER`, so a lost connection inside a block is detected. A transaction block is **never** retried automatically (4.4).

### 4.4 Query path: reconnect and retry once, only when safe

In `database_queue_process_single_query`:

1. Before executing, if the state is not CONNECTED and reconnect is enabled: try one reconnect if `next_reconnect_at_ms` has passed and within `QueryRetryBudgetMs`. If still not connected, fail fast (4.5).
2. Execute as today.
3. If the result is a connection-class error: move the queue to LOST, clean up, and try one reconnect within `QueryRetryBudgetMs`.
4. Retry the statement once only if **all** of these hold:
   - `QueryRetryOnce` is true.
   - The reconnect succeeded.
   - The statement is safe: it is a read, or the failure happened before the statement was sent.
   - The statement is not a transaction block (`sql_has_transaction_markers` is false).
5. Otherwise return the failure, marked as in 4.5. Never silently retry a write whose outcome is unknown.

Deciding "read" and "before send":

- **Read**: the first keyword, after whitespace, comments and an optional `WITH ...` prefix, is `SELECT`, `SHOW`, `EXPLAIN`, `VALUES` or `TABLE`, and the statement has no `INSERT`, `UPDATE`, `DELETE` or `MERGE` anywhere (data-modifying CTEs), and no `FOR UPDATE`/`FOR SHARE`. Anything else counts as a write.
- **Before send**: the failure came from the pre-query `SET statement_timeout`, from `PQstatus != CONNECTION_OK` before sending, or from a health check before execution. Add a `bool failed_before_send` flag to `QueryResult`, set by the engine in those cases.
- A write that fails mid-statement or after sending is returned with `"outcome_unknown": true` in its error result, and is not retried (confirmed by Andrew, section 12). Pass `outcome_unknown` through to the API/Conduit error body and to MCP tool error results, together with the original error message. The caller must check whether the write took effect before sending it again.

Prepared statements: after any reconnect the new handle has an empty cache, so statements are prepared on first use. If MySQL or MariaDB reconnects by itself through `MYSQL_OPT_RECONNECT`, clear that handle's prepared statement cache (`database_engine_clear_prepared_statements`) before the next query, or turn the option off when reconnect is enabled and always reconnect through Hydrogen. Prefer the second: it keeps one reconnect path.

### 4.5 Fast failure while disconnected

When a queue cannot run a query because it is disconnected:

- Build a `QueryResult` with `success = false`, `error_class = DB_ERR_TRANSPORT`, `error_message = "database unavailable: connection lost"`, and signal the waiter. This replaces the "simulate processing time" branch for non-MySQL engines, which today leaves the waiter to time out.
- Apply this only when reconnect is enabled for that database.

### 4.6 Database state and readiness

Per database (the Lead queue), compute from the Lead and all its children whenever readiness or a request gate is evaluated. Do not wait for the next heartbeat or for a blocking reconnect attempt:

- **AVAILABLE**: every queue is CONNECTED.
- **DEGRADED**: at least one queue is not CONNECTED, but no single queue has been disconnected for `UnavailableAfterSeconds`. Requests to a disconnected queue fail fast; the pod stays ready.
- **UNAVAILABLE**: at least one queue has been disconnected for at least `UnavailableAfterSeconds` (default 10 s).

Today's incident was one dead slow queue while the other queues on the same pod were healthy. Andrew confirmed that **any one** dead queue (Lead, slow, medium, fast, cache, or any other) of a required database makes that database unavailable and the pod not-ready, once that queue passes the threshold. The database returns to AVAILABLE only when every queue is connected.

Readiness (`handle_system_readiness_request`):

- Keep the current startup logic.
- When `ReadinessDrain` is true and startup is complete: if any enabled database with `Required: true` is UNAVAILABLE, return HTTP 503 with `"ready": false`, `"status": "database unavailable"`, and `"unavailable": ["<db>", ...]`. Otherwise return 200 as today.
- When the database reconnects, the next probe returns 200 and the pod rejoins. No restart is needed.

Liveness (`/api/system/health`) is unchanged and always returns 200, so a database outage across the cluster does not restart pods.

### 4.7 Fast 503 for requests that need an unavailable database

When `ReadinessDrain` is true and the target database is UNAVAILABLE:

- **Conduit** (`src/api/api_service.c`, beside the existing startup readiness gate around line 685): return HTTP 503, header `Retry-After: <RetryAfterSeconds>`, body `{"success":false,"error":"Service Unavailable","message":"Database unavailable; retry later","retry_after":<n>}`.
- **MCP** (`src/mcp/mcp_http.c`, before `mcp_validate_bearer`, because bearer validation can itself query the database): return HTTP 503 through `mcp_queue_auth_json(connection, MHD_HTTP_SERVICE_UNAVAILABLE, body, RetryAfterSeconds)`, body `{"error":"database_unavailable","retry_after":<n>}`.
- **Other API endpoints that query a database** (auth, OIDC, blobs metadata): same 503 and `Retry-After`. Static files are still served.
- Log DEBUG `<surface>: rejecting request with 503 (database <name> unavailable)`, rate-limited to once per 10 s per database.

During DEGRADED, requests still run and fail fast per 4.5. Lua then maps the error (section 6).

### 4.8 Probe settings for t-amanapada

Keep liveness and startup as they are. Change readiness only. Andrew approved applying this readiness change in t-amanapada **in the same change** as setting `Databases.Reconnect.ReadinessDrain: true`:

```yaml
readinessProbe:
  httpGet:
    path: /api/system/readiness
    port: 7000
  initialDelaySeconds: 5
  periodSeconds: 5
  timeoutSeconds: 2
  failureThreshold: 2
  successThreshold: 1
livenessProbe:
  httpGet:
    path: /api/system/health
    port: 7000
  initialDelaySeconds: 10
  periodSeconds: 30
  timeoutSeconds: 1
  failureThreshold: 3
```

Timing with the defaults:

| Stage | Time |
| --- | --- |
| Detection | Immediate if a query touches the dead connection; up to about 3 s for an idle connection (`HeartbeatSeconds` 2 s plus scheduling) |
| Readiness endpoint returns 503 | 10 s after detection (`UnavailableAfterSeconds`), evaluated directly by the endpoint |
| Kubernetes marks the pod not ready | Up to about 5 s for the first failed probe, plus 5 s for the second (`periodSeconds: 5`, `failureThreshold: 2`) |

So the readiness endpoint becomes unready about 10 s after detection, or about 10–13 s after an idle connection actually dies. Kubernetes removes the pod within about 20–23 s after an idle connection dies. A health check that itself takes up to 2 s to fail can add that time to detection.

The heartbeat (2 s) and backoff ceiling (5 s) allow several reconnect attempts before the 10 s threshold. Backoff never postpones the readiness change. To limit the load from 2 s heartbeats, skip a periodic health check when that same connection completed a successful query within the last `HeartbeatSeconds`.

Recovery is detected within about 5 s of reconnecting. Worst case for a full outage: all pods become not-ready. Kubernetes then keeps them running, and they return when the database does. If every endpoint of a Service is not-ready, behavior depends on `publishNotReadyAddresses`, which is not set, so callers get connection failures from Traefik until one pod is ready again. That is acceptable, and better than misleading errors.

The Kubernetes startup probe also uses `/api/system/readiness`, but only while a pod is starting. A pod starting while its database is down still has the existing startup window of 420 × 5 s. Draining does not change liveness.

Probe changes are a deployment change for Andrew or Garnet to apply. Dev does not deploy.

## 5. Code changes (minimal generic hooks)

| File | Function | Change |
| --- | --- | --- |
| `src/config/config_databases.h` | `DatabaseConfig`, `DatabaseConnection` | Add `Reconnect` settings struct and per-connection `required`, `reconnect`. |
| `src/config/config_databases.c`, `src/config/config_defaults.c` | database config load, defaults | Read and validate the keys in 4.1. |
| `src/database/dbqueue/dbqueue.h` | `struct DatabaseQueue` | Add connection state fields (4.2). |
| `src/database/dbqueue/heartbeat.c` | `database_queue_perform_heartbeat` | When reconnect is enabled and an existing handle fails its health check, enter LOST, clean up, schedule reconnect. Run due reconnect attempts. Keep current behavior when disabled. |
| `src/database/dbqueue/heartbeat.c` | `database_queue_check_connection`, `database_queue_handle_connection_success` | Reuse for reconnect attempts. Make sure a failed attempt frees its config and any partial handle. |
| `src/database/dbqueue/process.c` | `database_queue_worker_thread` | Check reconnect schedule each loop. Use `HeartbeatSeconds` when enabled and wake at the next heartbeat or reconnect deadline. |
| `src/database/dbqueue/process.c` | `database_queue_process_single_query` | Pre-check, connection-loss detection, safe retry once, fast failure (4.4, 4.5). |
| `src/database/database_reconnect.c/.h` (new) | classifier, backoff, database state | `database_error_is_connection_loss`, `database_reconnect_delay_ms`, `database_availability_state`. |
| `src/database/database.h` | `QueryResult` | Add `sqlstate[6]`, `failed_before_send`, `outcome_unknown`. |
| `src/database/postgresql/query.c`, `src/database/db2/query.c` | execute paths | Fill `sqlstate`; mark `failed_before_send` when the timeout setup or status check fails before the statement. |
| `src/database/dbqueue/transaction_query.c` | block execution | Keep engine error class and SQLSTATE. |
| `src/database/mysql/connection.c`, `src/database/mariadb/connection.c` | connect | When reconnect is enabled, do not set `MYSQL_OPT_RECONNECT`. |
| `src/api/system/readiness/readiness.c` | `handle_system_readiness_request` | Drain logic (4.6). |
| `src/api/api_service.c` | readiness gate | 503 + `Retry-After` for Conduit and DB-backed API (4.7). |
| `src/mcp/mcp_http.c` | POST handler | 503 + `Retry-After` before bearer validation (4.7). |
| `src/status/status_formatters.c`, `src/database/database_engine_metrics.c` | Prometheus output | New metrics (7). |

## 6. amanapada Lua

`amanapada/mcp/lua/Gate.lua`:

- Add `G.is_connection_error(err)`: true if `err` contains any of `no connection to the server`, `database unavailable`, `connection reset`, `server closed the connection`, `terminating connection due to administrator command`, `Connection refused`, or starts with `57P01`, `57P02`, `57P03`, or `08`.
- In `G.authenticate`, at lines 284 and 447: if `G.is_connection_error(rerr)` (or `verr`), return `nil, "unavailable: database connection lost; retry in a few seconds"` instead of `"auth lookup failed: " .. err`. Log nothing sensitive.
- Other `G.query` callers that report errors to clients should use the same check, so a connection loss is never reported as a data or permission problem.
- Lua cannot set HTTP status or headers on a tool result. The HTTP 503 comes from the Hydrogen gate in 4.7. The Lua change covers the DEGRADED window and deployments where drain is off.

## 7. Metrics (Prometheus format, scraped into VictoriaMetrics)

- `hydrogen_database_queue_connected{database,queue}`: gauge, 1 when CONNECTED.
- `hydrogen_database_reconnect_attempts_total{database,queue}`: counter.
- `hydrogen_database_reconnect_success_total{database,queue}`: counter.
- `hydrogen_database_connection_lost_total{database,queue,reason}`: counter.
- `hydrogen_database_query_retry_total{database,queue,result}`: counter, `result` = `success`, `failed`, `skipped_unsafe`.
- `hydrogen_database_unavailable_seconds{database}`: gauge, seconds since the database became unavailable, 0 otherwise.
- `hydrogen_database_ready{database}`: gauge, 1 when AVAILABLE.
- `hydrogen_database_unavailable_rejections_total{surface}`: counter, `surface` = `conduit`, `api`, `mcp`.

When reconnect is disabled, export the gauges from current state and leave counters at 0.

## 8. Tests

### 8.1 Unit tests (Unity, `tests/unity/src/database/`)

Add `dbqueue/heartbeat_test_reconnect.c`, `database_reconnect_test_classify.c`, `database_reconnect_test_backoff.c`, `dbqueue/process_test_retry_once.c`, and `tests/unity/src/api/readiness_test_drain.c`:

- Heartbeat: existing handle fails health check, reconnect enabled: handle is cleaned up, state BACKOFF, reconnect attempted when due. An idle dead connection is detected within 2 s plus scheduling at the default heartbeat. A recent successful query postpones the periodic check by at most `HeartbeatSeconds`. Disabled: behavior unchanged.
- Classifier: each SQLSTATE and message in 4.3; `57014` and syntax errors are not connection loss.
- Backoff: delays grow by Multiplier, cap at MaxDelayMs (default 5000) even after positive jitter, jitter stays within bounds, attempt counter resets after success.
- Retry once: SELECT retried after reconnect; UPDATE not retried when outcome unknown and returns `outcome_unknown: true`; write retried only when `failed_before_send`; transaction block never retried.
- Read detection: `WITH ... SELECT` is a read; `WITH ... UPDATE` is a write; leading comments handled.
- Readiness: drain off keeps 200. With drain on and default config, the endpoint returns 200 at 9.999 s after detection and 503 at 10 s, even while a reconnect attempt is blocked. Repeat with only the Lead, only slow, only medium, only fast, and only cache disconnected; each makes the database unavailable. Explicit override values such as 5 and 15 are honored. Repeated reconnect failures do not reset the timer. Returns 200 after reconnect. `Required: false` ignored.
- Config: defaults (including `Enabled` = true, `ReadinessDrain` = false, `UnavailableAfterSeconds` = 10, `HeartbeatSeconds` = 2, `MaxDelayMs` = 5000), out-of-range values fall back with a log, drain without enabled is disabled, heartbeat-versus-threshold warning is logged, explicit `Enabled: false` is preserved.
- Prepared cache: after reconnect the new handle has an empty cache.
- Leak check: run under the existing leak test (`tests/test_11_leaks_like_a_sieve.sh`) with repeated disconnect/reconnect cycles.

### 8.2 Engine coverage

Run the reconnect tests against PostgreSQL, MySQL, SQLite and DB2 where the test environment has them. For engines not available, run the classifier and state machine tests with mocked engine calls, and record which engines were exercised.

### 8.3 Acceptance tests (staging or a scratch namespace, never t-500nodes)

**A. Reproduce today's failure (one backend connection killed).**

1. Deploy a build with `Databases.Reconnect.Enabled: true`, `ReadinessDrain: true`.
2. Pick one pod. Find its slow-queue backend PID: in `pg_stat_activity`, the connection from that pod running the periodic suggestion-receipt query, or list backends through the Odyssey admin console (`SHOW SERVERS`/`SHOW CLIENTS`).
3. Kill it with `SELECT pg_terminate_backend(<pid>);` or the Odyssey admin console kill command.
4. Expect logs: `Database connection lost (...); reconnect scheduled`, then `Database reconnected after ...`.
5. Pass if, within **N = 10 s**, direct `tools/call Amanapada.get_tree_usage` to that pod's IP on port 7002 succeeds again, without a pod restart. Also pass if the pod never returns `no connection to the server` for longer than N seconds. The pod should stay ready, because it recovers before the 10 s threshold plus the probe window.
6. Repeat for a fast-queue, a medium-queue, a cache-queue and the Lead connection (create a scratch deployment with a cache queue if needed).
7. Repeat once with the pod idle, sending no queries after the kill. Confirm from logs that the heartbeat detects the loss within about 3 s and reconnects without a restart.

**A2. One queue stays dead while other queues are healthy.**

- In a scratch deployment, use a test hook or fault-injecting proxy to terminate one queue's connection and prevent only that queue from reconnecting.
- Pass if that pod's readiness endpoint returns 503 10 s after detection (about 13 s after the kill for an idle connection), and the pod is removed from both EndpointSlices within about 23 s after the kill.
- The other queues on that pod remain connected. Liveness stays 200. Remove the fault; the queue reconnects and the pod returns to both EndpointSlices without a restart, within about 5 s plus the reconnect backoff.

**B. Public MCP traffic during A.**

- Use test A2 to keep one pod's slow queue down, and send 50 public MCP calls across the period. Pass if none returns `auth lookup failed: no connection to the server`. Failures during the first 10 s (DEGRADED) must say `unavailable: database connection lost`. From 10 s after detection, a direct request to that pod returns HTTP 503 with `Retry-After`. Once two readiness probes fail, the pod is removed from endpoints and all calls routed through Traefik succeed.

**C. Full database outage.**

1. Block the pods from YugabyteDB/Odyssey in the scratch namespace (NetworkPolicy), or stop the scratch database.
2. Pass if: reconnect attempts continue with backoff; every pod detects the loss within about 3 s; each readiness endpoint returns 503 10 s after its detection (no later than about 13 s after the outage began); Kubernetes removes all pods within about 23 s after the outage began; liveness stays 200 and restart counts do not increase; Conduit and MCP requests return HTTP 503 with `Retry-After`.
3. Restore the database. Pass if all pods reconnect and become ready by themselves within 20 s, and MCP and web requests succeed. Kubernetes should return each pod on its next readiness probe (up to 5 s).
4. **Brief outage:** block the database for 3 s, then restore it. Pass if connections recover and the readiness endpoints never return 503.
5. **Configured override:** set `UnavailableAfterSeconds: 15` on one scratch deployment. Repeat the full outage and confirm its readiness endpoint changes at 15 s after detection, not 10 s.

**D. Compatibility.**

- With default config (reconnect on, drain off), run `tests/test_30_database.sh`, `tests/test_21_system_endpoints.sh`, `tests/test_47_mcp.sh`, and the full suite. With a healthy database, results must match the previous build, apart from the extra heartbeat checks.
- With `Databases.Reconnect.Enabled: false`, the same suites must match the previous build exactly.

## 9. Rollout

### Phase 1: implement and test

1. Dev implements reconnect with its default `true`, and `ReadinessDrain` default `false`. Live QTC refresh (section 10) is implemented in the same release but stays inert until a deployment configures it.
2. Run unit tests, and the compatibility runs in 8.3 D (defaults, and explicit `Enabled: false`).
3. Build and deploy to a scratch namespace. Run acceptance tests A, A2, B, C and D, then the QTC tests in 10.11.

### Phase 2: amanapada

- Deploy the new Hydrogen build to t-amanapada. Reconnect is on by default, so no config change is needed for it.
- Andrew or Garnet sets `Databases.Reconnect.ReadinessDrain: true` for t-amanapada, and in the **same rollout** applies the readiness probe change in section 4.8 (period 5 s, timeout 2 s, failure threshold 2). Liveness and startup probes stay unchanged.
- In the same or a following rollout, add the NATS and `Databases.LiveRefresh` blocks from 10.9 to turn on live QTC refresh.
- With approval, repeat acceptance test A on one t-amanapada pod, and QTC test Q1.
- Other deployments get reconnect on by default when they take the new build. They keep drain off, and live refresh inert, until their owners opt in.

### Phase 3: watch

- Watch t-amanapada logs and metrics for unexpected reconnects, readiness drains, or retried writes. This is monitoring, not a gate: there is no waiting period before other deployments receive the default.
- Rollback for reconnect: set `Databases.Reconnect.Enabled: false` and restart the affected deployment, or deploy the previous build.
- Rollback for drain: set `ReadinessDrain: false` and restore the old readiness probe.
- Rollback for live refresh: set `Databases.LiveRefresh.Enabled: false`.

### Later phase: local JWT and session cache

Section 11 is a separate later phase. It starts only after Andrew approves it, and after live QTC refresh has run on amanapada.

## 10. Live refresh of the query table cache (QTC)

Goal: changing a stored query no longer needs a pod roll. When a query that modifies the `queries` table commits through Hydrogen, the pod reloads its own QTC and tells the other pods of the same deployment over NATS to reload theirs. Andrew: "A system query is used to update the queries on the server via a call through hydrogen itself. We could make a note of when such a call is made, and then internally trigger the QTC refresh immediately. Importantly, we could push out that trigger to NATS so all the other pods in the same database (like amanapada) could refresh as well."

### 10.1 What exists today (read 2026 Dec 31)

- **The QTC** is `QueryTableCache` in `src/database/database_cache.c/.h`. It lives on the Lead queue of each database (`DatabaseQueue.query_cache`). Conduit lookups reach it through `database_queue_manager_get_database`, which returns the Lead queue. It is protected by its own `pthread_rwlock_t cache_lock`.
- **Lookups return borrowed pointers.** `query_cache_lookup` and `query_cache_lookup_by_ref_and_type` release the read lock before returning a `QueryCacheEntry *`. Callers keep using it: Conduit (`api/conduit/helpers/*`, `cap/cap_query.c`), auth (`api/auth/auth_service_database.c`), chat storage, blob repo, mail relay, Lua/MCP scripting (`scripting/scripting_api_mcp.c`, `scripting/orchestrator.c`), and the migration code. `prepare_and_submit_query` (`api/conduit/helpers/query_execution.c` line 67) stores the entry's `sql_template` pointer in the request (`.query_template = (char*)sql_template`) without copying, and the handler reads the entry again while it waits for the result. So an old cache must stay alive while requests that looked it up are still running.
- **The existing reload** is `database_queue_execute_bootstrap_query` (`src/database/database_bootstrap.c`). It runs the configured bootstrap SELECT, then **clears the live cache in place** (`query_cache_clear`) and repopulates it. It is called at Lead startup (`lead.c` lines 69 and 287), after a Lead reconnect (`heartbeat.c` line 224), after the migration APPLY phase (`lead_apply.c` line 367, "Reloading query cache after migration APPLY phase"), and after TestMigration (`lead_reverse.c` line 376). This is the reload to reuse, but it cannot be reused unchanged for a live reload, because it empties the cache that in-flight requests are reading, and a failed bootstrap would leave it empty or half-loaded.
- **amanapada's bootstrap SELECT** loads `query_id, query_ref, query_status_a27, query_type_a28, query_dialect_a30, query_queue_a58, query_timeout, name, code` from `amanapada.queries WHERE query_status_a27 = 1`. It does not load `collection` or `updated_at`.
- **Queries that modify queries.** In the amanapada database, the only non-migration queries whose SQL writes `amanapada.queries` are system QueryRef **28 "Update System Query"** and QueryRef **29 "Create System Query"**. There is no system query that deletes a query row, and `amanapada.queries` has no triggers.
- **Changes outside Hydrogen.** amanapada migrations (`amanapada/mcp/migrations/*.sql`) are applied with `psql` through `kubectl exec`. `mcp/deploy-mcp.sh` says: "If a migration changes QueryRefs, restart the pods afterwards so Conduit reloads them." These changes never pass through Hydrogen, so they need the manual trigger in 10.4.
- **Prepared statements.** Normal queue queries run with `use_prepared_statement = false` (`process.c` line 141). Prepared statements are used by transaction and migration execution, and their names come from `get_stmt_hash(prefix, statement, ...)`, a hash of the SQL text. A changed template therefore gets a new name and is prepared on first use. Old entries are never matched again and leave through LRU eviction or when the connection closes. No explicit invalidation is needed after a QTC reload.
- **NATS.** Hydrogen has its own NATS client in `src/nats/` (`nats_client.c`, `nats_publish.c`, `nats_subject.c`, `nats_dispatch.c`, reconnect, relay, registry), status endpoints under `api/nats/`, and config in `config/config_nats.c`. Subjects are built by `nats_subject_build(ClusterId, suffix)` as `cluster.<ClusterId>.<suffix>`. `NATS.Group`, when set, is meant to scope subjects per group. Subscriptions come from `NATS.Subscriptions[]` (`Subject` suffix, `Type` `cluster-wide` or `queue-group`, optional `QueueGroup`). `InstanceId` defaults to the hostname, which in Kubernetes is the pod name. Incoming messages go to `nats_dispatch_message`, which validates the envelope (`event`, `timestamp`, `source`, `instance_id`, `subject`), checks that the claimed subject equals the wire subject, and skips messages whose `instance_id` is this instance.
- **Existing event.** The only cache event today is `cache.invalidate_by_ref` on `cluster.<ClusterId>.cache.invalidate`. It evicts **query result** cache rows for one `(database, query_ref)`. It does not reload the QTC. Its emitters are an explicit C call or Lua `H.nats.broadcast`; no C code outside `src/nats` calls it today, and amanapada Lua does not use `H.nats`. The Lua binding cannot subscribe or unsubscribe.
- **Trigger lists.** Andrew remembered a config entry listing queries that trigger a refresh. **There is none.** `config_nats.c` has no QueryRef list. The completed NATS plan (`docs/H/plans/complete/NATS_PLAN_COMPLETE.md`) records that a declarative list was considered and left out of v1: "A declarative list on the query row (working name `invalidate_refs`) can come later. It needs a Helium column the bootstrap SELECT actually loads, plus a field on `QueryCacheEntry`. Do not store it in `collection`", and "not in v1 ... `collection` is the wrong column." No query row in amanapada has `nats`, `invalid`, `publish` or `broadcast` in `collection`. So section 10.3 proposes one new config shape, used for both QTC triggers and the later JWT triggers.
- **Cluster NATS.** `nats.nats.svc:4222`, three pods, NATS 2.11.4, plaintext. `nats.conf` has no authorization block and no TLS, and the `nats` namespace has no NetworkPolicy. Any pod in the cluster can publish to any subject today. `hydrogen-amanapada.json` has no `NATS` section, and no other `/fvl/tnt/*/hydrogen` config has one.

### 10.2 Design summary

1. After a query commits successfully, Hydrogen checks whether its QueryRef is a configured trigger for that database.
2. If it is, the pod calls the **publisher** `live_refresh_mark_dirty`. It debounces, reloads the local cache with the shared reload routine, and publishes a "dirty" message.
3. Other pods receive the message in the **subscriber handler** `live_refresh_on_message`, registered through the existing NATS dispatch. The handler validates it and schedules the same reload.
4. The reload builds a new cache off to the side and swaps it in atomically. A failed reload keeps the old cache.
5. Changes made outside Hydrogen use a manual trigger: an admin-only system endpoint, or a Lua call.
6. A slow periodic version check against the database, every 300 s (5 minutes) by default and configurable per database, catches missed messages, including while NATS is down.

### 10.3 Config

One new optional object, `Databases.LiveRefresh`, plus per-database trigger lists. Everything is inert unless `Databases.LiveRefresh.Enabled` is true **and** `NATS.Enabled` is true for the broadcast part. Local reload after a local trigger also works when NATS is disabled; only the broadcast is skipped.

| Key | Type | Default | Validation |
| --- | --- | --- | --- |
| `Databases.LiveRefresh.Enabled` | bool | `false` | Master switch for QTC live refresh. |
| `Databases.LiveRefresh.DebounceMs` | int | `500` | 0–10000. Quiet time after the last trigger before a reload runs. |
| `Databases.LiveRefresh.MaxDebounceMs` | int | `3000` | ≥ DebounceMs, ≤ 60000. Longest a reload waits during a continuous burst. |
| `Databases.LiveRefresh.MinReloadIntervalMs` | int | `2000` | 0–60000. Rate limit: at most one reload per database per interval, from any cause. Extra requests are coalesced into one later reload. |
| `Databases.LiveRefresh.SubjectSuffix` | string | `"qtc.dirty"` | Must pass `nats_event_suffix_ok` (no spaces, `*`, `>`, and not starting with `cluster.`). |
| `Databases.LiveRefresh.ManualReload.Enabled` | bool | `false` | Enables `POST <api prefix>/system/qtc/reload` (10.4). |
| `Databases.LiveRefresh.RetiredCacheGraceSeconds` | int | `0` | 0 or 30–86400. `0` means automatic: the largest query timeout in the loaded cache plus 60 s. Retired caches are freed only after this grace (10.5). |
| `Databases.Connections[].LiveRefresh.QtcTriggerQueryRefs` | array of int | `[]` | QueryRefs which, after a successful commit on this database, mark the QTC dirty. Each 1–2147483647, at most 256 entries, duplicates removed. |
| `Databases.Connections[].LiveRefresh.VersionCheckSeconds` | int | `300` | 0 or 10–86400. Per-database interval for comparing the database version with the loaded version. Default 300 s (5 minutes). Each database has its own timer. `0` turns the periodic check off for that database; NATS messages, and the checks after NATS or database reconnects, still work. |
| `Databases.Connections[].LiveRefresh.VersionQuery` | string | `""` | Read-only SQL returning one row with one text column `version`. Empty disables the version check and the stale-generation check for this database. Must start with `SELECT` or `WITH` after whitespace and comments, and must not contain `;` followed by more SQL. |

Invalid values: log ERROR `Config: <key>=<value> is invalid (<reason>); using default <default>` and use the default. `Enabled: true` with an empty `QtcTriggerQueryRefs` and `ManualReload.Enabled: false`: log ALERT `Config: Databases.LiveRefresh enabled for <db> with no triggers; only NATS messages and the version check will reload`. Unknown keys: log ALERT and ignore. Config is read at startup only.

The same `LiveRefresh` object gets JWT keys in section 11 (`JwtTriggerQueryRefs`, `JwtEvents`). They are ignored until that phase is implemented.

### 10.4 Triggers

**Automatic, through Hydrogen.** In `database_queue_process_single_query` (`src/database/dbqueue/process.c`), after a request finishes successfully, and for transaction blocks after the COMMIT succeeds (`transaction_query.c`), call:

```c
live_refresh_note_query(const char *database, int query_ref, bool committed_ok);
```

It returns immediately unless `Databases.LiveRefresh.Enabled` is true, `committed_ok` is true, and `query_ref` is in that database's `QtcTriggerQueryRefs`. Then it calls `live_refresh_mark_dirty(database, LIVE_REFRESH_QTC, "query")`. A failed statement, a rolled-back block, or `outcome_unknown` never triggers. The QueryRef must be carried on the request; Conduit and Lua requests already know it. If a path submits raw SQL without a QueryRef (for example `H.altquery_sync`), it cannot trigger automatically; that is intended, because inline SQL is not a stored query change made through a system query.

For amanapada, `QtcTriggerQueryRefs` is `[28, 29]`.

**Manual, for changes outside Hydrogen** (psql, migrations, restores):

- `POST <api prefix>/system/qtc/reload` with body `{"database":"<name>"}`. Enabled only when `ManualReload.Enabled` is true. It requires the system API key (`HYDROGEN_SYSTEM_API_KEY`), compared in constant time, the same way other system endpoints are protected. Without it: HTTP 401. It calls `live_refresh_mark_dirty(database, LIVE_REFRESH_QTC, "manual")`, which reloads locally and broadcasts. Response: `{"success":true,"database":"...","scheduled":true}`.
- Lua: `H.qtc.reload(database)`, same effect, for admin Lua scripts. It returns `true` or `nil, error`.
- A NATS command is **not** offered as a separate manual trigger. The dirty message itself is already a "reload from DB" signal, and with no NATS authorization anyone in the cluster could send it; the rate limit in 10.7 bounds that.
- `amanapada/mcp/deploy-mcp.sh`: after a migration that changes QueryRefs, call the reload endpoint instead of rolling the pods. Update the comment in its header. This is an amanapada change, done after the endpoint exists.

### 10.5 The two generic C functions and the shared reload

New files `src/database/live_refresh.c` and `src/database/live_refresh.h`.

```c
typedef enum LiveRefreshKind { LIVE_REFRESH_QTC = 1, LIVE_REFRESH_JWT = 2 } LiveRefreshKind;

/* Publisher. Marks a cache dirty. Debounces, reloads the local cache with
 * live_refresh_reload, then publishes the dirty message on NATS.
 * Safe to call from any thread; it only records the request and wakes the
 * live-refresh thread. Does nothing when LiveRefresh is disabled. */
void live_refresh_mark_dirty(const char *database, LiveRefreshKind kind, const char *reason);

/* Subscriber handler. Called by nats_dispatch_message for a qtc.dirty (or,
 * in section 11, auth.dirty) envelope. Validates database, origin,
 * generation and rate limit, then schedules the same reload. */
void live_refresh_on_message(const char *wire_subject, const json_t *envelope);

/* Shared reload. Builds the new cache off to the side and swaps it in.
 * Returns 0 on success, -1 on failure (old cache kept). */
int live_refresh_reload(const char *database, LiveRefreshKind kind, const char *reason);
```

`LIVE_REFRESH_JWT` is reserved for section 11 and is rejected until that phase exists.

One live-refresh thread per process owns the debounce timers and runs reloads, so reloads never run on a NATS thread or a queue worker. Per database and kind it keeps: `dirty` flag, `first_dirty_ms`, `last_dirty_ms`, `last_reload_ms`, `loaded_version`, and counters.

**Publisher flow** (`live_refresh_mark_dirty`):

1. Set `dirty`, update `last_dirty_ms`, set `first_dirty_ms` if it was clear.
2. The thread runs the reload when `now - last_dirty_ms >= DebounceMs` or `now - first_dirty_ms >= MaxDebounceMs`, and `now - last_reload_ms >= MinReloadIntervalMs`.
3. `live_refresh_reload` runs locally.
4. On success, read the new version and publish the dirty message (10.6), unless NATS is disabled or disconnected. A failed publish is logged; the local reload stands.
5. A burst of triggers produces one reload and one publish.

**Subscriber flow** (`live_refresh_on_message`): see 10.7.

**Shared reload for the QTC** (`live_refresh_reload(database, LIVE_REFRESH_QTC, reason)`):

1. Find the Lead queue for `database`. If it is not connected, return -1 and keep `dirty` set, so the reload is retried after reconnect (10.8).
2. Run the configured bootstrap SELECT on the Lead connection, or on a short-lived connection if the Lead worker is busy, with the bootstrap timeout. Do not run migrations.
3. Parse the rows into a **new** `QueryTableCache` created with `query_cache_create`. Use the same row parsing as `database_queue_execute_bootstrap_query`; move that parsing into a helper `qtc_build_from_bootstrap_result(QueryResult *, const char *label)` that returns a new cache or NULL, and make the existing bootstrap function call it too. After each successful insert, the helper calls `database_bootstrap_warn_short_timeout` with the original millisecond `query_timeout` and the converted seconds. That warning lives only in `database_queue_execute_bootstrap_query` today. A reload that inserts rows without it will stop warning. Skipped rows and failed inserts do not warn. Do not change `query_timeout_ms_to_seconds`.
4. Reject the new cache if parsing failed, or if it has 0 entries while the current cache has entries (treat as failure, to avoid swapping in an empty cache after a bad result).
5. Swap: under a mutex that protects the Lead queue's `query_cache` pointer, replace the pointer with the new cache. Lookups read the pointer under the same mutex and then use the cache they got. In-flight requests that already hold entries from the old cache keep using them.
6. Retire the old cache on a retired list with the swap time. Free it only after `RetiredCacheGraceSeconds` (automatic value: largest `timeout_seconds` in that cache plus 60 s), because requests can hold entry pointers while they wait for results. Retired caches are freed by the live-refresh thread. Log DEBUG `QTC <db>: freed retired cache generation <g>`.
7. Record `loaded_version`, increment the generation counter, update metrics.

The existing in-place reload stays for startup. The migration and Lead-reconnect reloads should also go through the build-and-swap helper, so they no longer clear the live cache under readers. If Dev finds that too invasive for migrations, keep the migration path as it is and say so in the implementation notes; live refresh itself must use the swap.

### 10.6 NATS message

Subject: `cluster.<ClusterId>.qtc.dirty`, or `cluster.<ClusterId>.group.<Group>.qtc.dirty` when `NATS.Group` is set. Use `NATS.ClusterId` (and `Group`) as the per-deployment scope, so amanapada pods only hear amanapada. `ClusterId` must not contain `.`, `*` or `>`, which `nats_subject_build` already enforces.

Envelope, same shape as the existing events:

```json
{
  "event": "qtc.dirty",
  "subject": "cluster.amanapada.qtc.dirty",
  "timestamp": "2026-12-31T20:15:04Z",
  "source": "amanapada-hydrogen-web-...",
  "instance_id": "amanapada-hydrogen-web-...",
  "data": {
    "database": "amanapada",
    "generation": 17,
    "version": "2026-12-31 09:45:45.366506+00|1227|5b17eee6cfd6a2197d99d9dd386ea847",
    "reason": "query"
  }
}
```

- `generation`: the publisher's local reload counter, for logs.
- `version`: the database version string from `VersionQuery`. Receivers compare it as an opaque string for equality, and use the leading timestamp only to detect older versions when it parses.
- The message never carries SQL or query text. A forged message can at worst cause a reload from the database.

Add `qtc.dirty` to the event handling beside `cache.invalidate_by_ref`: a new suffix mapping in `nats_broadcast_suffix` is not needed if the publisher builds the subject itself with `nats_subject_build`. Publish with `nats_client_publish`. Do not reuse `nats_broadcast`, because it requires the `cache.invalidate_by_ref` data shape and evicts result-cache rows.

### 10.7 Receiving and validating

In `nats_dispatch_message`, before the existing envelope checks drop unknown events, add: if `event` is `qtc.dirty` and live refresh is enabled, call `live_refresh_on_message(wire_subject, root)` and return. The handler:

1. Checks the envelope fields are strings, the claimed `subject` equals the wire subject, and the wire subject equals the subject built for `SubjectSuffix`.
2. Ignores the message if `instance_id` equals this instance (`nats_dispatch_is_self`), because the publisher already reloaded locally.
3. Checks `data.database` names an enabled database with live refresh configured. Otherwise drop.
4. Checks `data.version` is a non-empty string of at most 256 characters, and `reason` is one of `query`, `manual`, `reconnect`, `version_check`.
5. Ignores the message if `data.version` equals `loaded_version`, or is older than it when both leading timestamps parse.
6. Applies the rate limit: if the last reload was less than `MinReloadIntervalMs` ago, mark dirty and let the debounce run one later reload.
7. Otherwise marks dirty with reason `nats`. The reload reads from the database; the message content is never used as data.

Drops are logged at DEBUG, rate-limited to once per 10 s per reason: `LiveRefresh: dropped qtc.dirty (<reason>)`. Never log the payload.

**Security.** The cluster NATS server has no authentication, so any pod in the cluster can publish a dirty message. That is acceptable because the message only asks for a reload, carries no SQL, and reloads are debounced and rate-limited (`MinReloadIntervalMs`). Andrew decided that NATS stays without auth, because it is entirely internal to the cluster. Auth may be added later but is not needed now; there is no NATS auth work in this plan. If it is added later, NATS users could be limited so only the deployment's own pods can publish `cluster.<ClusterId>.qtc.dirty` and `cluster.<ClusterId>.auth.dirty`. The manual endpoint is protected by the system API key.

**Credentials for amanapada.** None are needed; leave `NATS.Username` and `NATS.Password` unset. If auth is added later, store the password in `t-amanapada-secrets`, expose it as env `NATS_PASSWORD`, and set `"Password": "${env.NATS_PASSWORD}"`. `NATS.Password` is read with `PROCESS_SENSITIVE`, and Hydrogen expands `${env.NAME}` in config strings (amanapada already uses `${env.AMANAPADA_DB_NAME}` and similar).

### 10.8 Interaction with readiness, reconnect and NATS outages

- **During a reload the pod stays ready.** A reload does not change database availability or readiness.
- **NATS down:** the local reload still happens after a local trigger. Other pods catch up through each database's periodic `Databases.Connections[].LiveRefresh.VersionCheckSeconds` check: the live-refresh thread runs that database's `VersionQuery` when its own timer is due and reloads when the version differs from `loaded_version`. With the default, other pods converge within 305 s (300 s plus debounce and reload). On NATS reconnect, run the version check once immediately for every configured database, without waiting for its timer.
- **After a database reconnect:** the existing Lead reconnect path re-runs bootstrap. Make that path use the swap helper, then compare versions and publish a dirty message with reason `reconnect` if this pod's reload found a newer version. Also run the version check on every queue reconnect of that database, in case a message was missed while the pod was disconnected.
- **Reload failure:** keep the old cache, keep `dirty` set, retry with the reconnect backoff timing (1 s, 2 s, 4 s, capped at 30 s), and log ERROR `QTC <db>: reload failed (<reason>); keeping generation <g>`.

### 10.9 amanapada config

Add to `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json`:

```json
"NATS": {
  "Enabled": true,
  "Servers": ["nats://nats.nats.svc:4222"],
  "ClusterId": "amanapada",
  "InstanceId": "${env.K8S_POD_NAME}",
  "Subscriptions": [
    { "Subject": "qtc.dirty", "Type": "cluster-wide" }
  ]
}
```

and inside the amanapada entry of `Databases.Connections`:

```json
"LiveRefresh": {
  "QtcTriggerQueryRefs": [28, 29],
  "VersionCheckSeconds": 300,
  "VersionQuery": "SELECT COALESCE(MAX(updated_at)::text, '') || '|' || COUNT(*)::text || '|' || MD5(COALESCE(STRING_AGG(query_ref::text || ':' || query_type_a28::text || ':' || query_status_a27::text || ':' || MD5(COALESCE(code, '')), ',' ORDER BY query_ref, query_type_a28), '')) AS version FROM amanapada.queries WHERE query_status_a27 = 1"
}
```

and at the top level of `Databases`:

```json
"LiveRefresh": {
  "Enabled": true,
  "ManualReload": { "Enabled": true }
}
```

Notes:

- `K8S_POD_NAME` is already set in the deployment. If `InstanceId` is left out, the hostname is used, which is also the pod name.
- `ClusterId: "amanapada"` keeps the subject separate from any other deployment that enables NATS later.
- The version query includes `query_status_a27`, so disabling a query changes the version. It reads about 1,227 rows and about 2.3 MB of SQL text once every 5 minutes per pod by default, which is small.
- `Subscriptions[].Subject` is a suffix; Hydrogen builds `cluster.amanapada.qtc.dirty`.
- The deployment config lives on the `fvl` volume, not in the repo. Andrew or Garnet applies it.

### 10.10 Observability

Logs (subsystem `LiveRefresh`):

- STATE `QTC <db>: marked dirty (<reason>)`
- STATE `QTC <db>: reloaded generation <g>, <n> entries, version <v> (<reason>)`
- STATE `QTC <db>: published qtc.dirty version <v>`
- ALERT `QTC <db>: publish failed; peers rely on the version check`
- ERROR `QTC <db>: reload failed (<reason>); keeping generation <g>`
- DEBUG `LiveRefresh: dropped qtc.dirty (<reason>)`

Metrics:

- `hydrogen_qtc_generation{database}`: gauge, local reload counter.
- `hydrogen_qtc_entries{database}`: gauge.
- `hydrogen_qtc_reloads_total{database,reason,result}`: counter, `reason` = `query`, `manual`, `nats`, `version_check`, `reconnect`; `result` = `success`, `failed`.
- `hydrogen_qtc_dirty_published_total{database}`, `hydrogen_qtc_dirty_received_total{database,result}`: counters, `result` = `accepted`, `self`, `stale`, `invalid`, `rate_limited`.
- `hydrogen_qtc_retired_caches{database}`: gauge, retired caches not yet freed.
- `hydrogen_qtc_version_mismatch{database}`: gauge, 1 when the last version check differed.

Status: add to `GET /api/system/readiness` response, or to `GET /api/nats/status` if that is easier, a `qtc` array with one object per database: `{"database":"amanapada","generation":17,"version":"...","entries":1227,"loaded_at":"...","last_reload_reason":"nats"}`. This shows each pod's cache generation. It must not change the readiness status code.

### 10.11 Tests

Unit tests (`tests/unity/src/database/live_refresh_test_*.c`):

- Trigger: success of QueryRef 28 or 29 marks dirty; failure, rollback and `outcome_unknown` do not; other QueryRefs do not; disabled config does nothing.
- Debounce: 50 triggers within 1 s give one reload and one publish; a continuous stream reloads at least every `MaxDebounceMs`.
- Rate limit: reloads are at least `MinReloadIntervalMs` apart.
- Swap: readers holding old entries still read valid data after a swap; the retired cache is freed only after the grace.
- Failed reload (query error, parse error, empty result while the old cache had entries) keeps the old cache and generation.
- Subscriber: self message ignored; equal version ignored; older version ignored; unknown database ignored; malformed envelope dropped; SQL-looking fields ignored.
- Version check: with no per-database value, no periodic check runs at 299 s and one runs at 300 s. Two databases with different intervals each use their own timer. Differing version schedules a reload. `VersionCheckSeconds: 0` disables the periodic check for that database only. Negative values and values outside 10–86400 fall back to 300 with an error log. NATS reconnect and database reconnect still run an immediate check.
- Config validation for every key in 10.3.
- Leak test with repeated reloads.

Acceptance tests (scratch namespace with 5 pods, then t-amanapada with approval):

- **Q1.** Update a harmless test query through system QueryRef 28 on one pod. Pass if all 5 pods serve the new SQL within **N = 5 s** (debounce 0.5 s plus reload), without a roll, and each pod's status shows the new version.
- **Q2.** Forged message: from another pod, publish a `qtc.dirty` message with bad fields, then a valid-looking one with a new version string. Pass if bad messages are dropped, the valid-looking one causes at most one reload, a flood of 100 messages causes no more than one reload per `MinReloadIntervalMs`, and the served queries are unchanged unless the database changed.
- **Q3.** NATS down: stop or block NATS, update a query through QueryRef 28 on one pod. Pass if that pod reloads locally, and the other pods reload within that database's `VersionCheckSeconds` + 5 s: **305 s** with the default 300 s. A shortened run may set `VersionCheckSeconds: 10` for the test database (limit 15 s); run the default timing at least once. Restore NATS; pods stay consistent.
- **Q4.** Burst: run 50 updates through QueryRef 28 in a few seconds. Pass if each pod reloads at most 3 times.
- **Q5.** Failed reload: make the bootstrap SELECT fail during a reload (revoke SELECT on a scratch copy, or fault injection). Pass if every pod keeps serving the old queries and logs the error.
- **Q6.** Manual trigger after psql: change a query with psql, then call the reload endpoint with the system API key. Pass if all pods serve the change within 5 s. Without the key: 401.
- **Q7.** Reconnect: disconnect NATS from one pod, change a query, reconnect NATS. Pass if that pod catches up within 5 s of reconnecting, or at the next version check.
- **Q8.** Readiness during reload: readiness stays 200 throughout Q1 and Q4.

## 11. Later phase: local JWT and session validity cache

Separate later phase. Start only after Andrew approves it. Andrew's design, as given: "Lookup: check the pod's local JWT table first. If the token isn't there, ask the database (the server), then store the result locally. Separately, the local table is refreshed whenever a NATS message arrives. A message goes out every time someone logs in anywhere, so new logins are on hand on every pod right away. Logouts, revocations, refreshes, account disables and similar events publish the same kind of message, so a logout reaches every pod quickly."

### 11.1 What was intended, and what exists

- The completed NATS plan says the original motivation was cache invalidation without database triggers. It lists `cluster.<cluster_id>.auth.token-refresh` as an example of a cluster-wide subscription, but later resolves: "Token table refresh mechanism: RESOLVED — OIDC sits above the query cache layer and calls queries like any other subsystem. It does not maintain its own mutable token table. ... The `token_refresh` NATS event is a phantom requirement and has been removed from the message model." So a local token table was never built. This phase builds it.
- **JWT validation** (`api/auth/auth_service_jwt.c`, around line 396): after the signature and expiry checks, every validation with a database runs `jwt_token_store_status` (QueryRef **18 "Validate JWT"**), except tokens with `aud = hydrogen-chat`. Query 18 returns a row while `amanapada.tokens` holds the token hash for that IP and it is within `valid_after`/`valid_until`. No row means revoked or logged out (`JWT_ERROR_REVOKED`); a query failure means `JWT_ERROR_UNAVAILABLE`. So each authenticated request costs one database read today.
- **Personal access tokens** (MCP): `access_token_accept_ex` runs QueryRef **178** (lookup by `secret_hash`, not revoked, not expired), then `auth_roles_from_database` (QueryRef 17), then `access_token_touch` (QueryRef **179**, a write). When session claims are configured, `mcp_pat_bind_claims` runs `jwt_session_load`, which runs `SessionClaimsQueryRef` (**184** on amanapada).
- **Conduit** `auth_query` validates the JWT through `extract_and_validate_jwt`, so it uses the same QueryRef 18 check.
- **MCP Lua** `Gate.lua` `G.authenticate` runs 1 to 3 more reads after Hydrogen has accepted the token: the researcher row, then for family callers the account row (including `accessRevoked`, roles and memberships), and if needed a viewer check.
- **Login and token issue paths:**
  - `POST <prefix>/auth/login`: `api/auth/login/login.c` line 425, `store_jwt` (QueryRef 13).
  - OIDC RP callback `<prefix>/auth/oidc/callback`: `api/auth/oidc_rp/oidc_rp_callback.c` line 692, `store_jwt`.
  - MCP token mint/exchange `<prefix>/auth/tokens`: `api/auth/tokens/tokens.c` line 519, `store_jwt` for the minted session JWT; QueryRef 176 inserts access tokens.
  - Renew `<prefix>/auth/renew`: `api/auth/renew/renew.c` line 197, `update_jwt_storage`, which stores the new token and deletes the old one.
- **Logout and revoke paths:**
  - `<prefix>/auth/logout`: `api/auth/logout/logout.c` line 160, `delete_jwt_from_storage` (QueryRef 19, sets `valid_until` to now).
  - OIDC RP end session: `api/auth/oidc_rp/oidc_rp_end_session.c` line 192, `delete_jwt_from_storage`.
  - OIDC back-channel logout: `api/auth/oidc_rp/oidc_rp_backchannel.c` line 475 (`delete_jwt_from_storage`) and line 493 (QueryRef 20, deletes all JWTs of an account).
  - `<prefix>/auth/tokens/revoke`: `api/auth/tokens/tokens.c` line 382, `access_token_revoke` (QueryRef 177).
- **Account changes** happen through Conduit queries, not dedicated C endpoints: QueryRef 4618 "Update Account Access, Personal Key & Agents" (includes `accessRevoked`), 4622 "Update Researcher" (`enabled`), 4650, 4661 and others that update accounts.

### 11.2 Design

Per pod, per database, an in-memory table `AuthStateCache`:

- Token entries keyed by token hash: `kind` (jwt or access token), `account_id`, `token_id` (access tokens), `state` (active or revoked), `expires_at`, `checked_at`, `ip_address` (Query 18 matches IP), roles ceiling for access tokens.
- Account entries keyed by `account_id`: status (enabled, disabled, access revoked), roles, and the Gate authorization facts if Lua uses the cache (11.6).
- Never store the token itself, passwords, or secrets. Store only the hash that the database already stores.

**Lookup** (Andrew's order):

1. Check the local table first.
2. If the token is there, active, not expired, and the entry is younger than the effective TTL, accept it without a database read.
3. If the token is there and revoked, refuse it.
4. If the token is not there, or the entry is older than the TTL, ask the database with the same query used today (18 or 178 plus roles), then store the result locally, including a negative result for a short negative TTL so repeated bad tokens do not hammer the database.
5. If the database cannot be reached and there is no fresh local entry, refuse with the existing unavailable result. Never accept on a miss that cannot be checked.

**Refresh on NATS.** Every login, token issue, renew, logout, revoke, and account disable publishes an `auth.dirty` message through the same publisher, `live_refresh_mark_dirty(database, LIVE_REFRESH_JWT, reason)`. Receivers handle it in `live_refresh_on_message`. The shared reload routine `live_refresh_reload(database, LIVE_REFRESH_JWT, reason)` applies the event:

- `login` / `issued`: fetch that token's row from the database and store it as active. Optionally the publisher may include only identifiers and the receiver fetches.
- `logout` / `logout_all` / `revoked` / `renewed` (old token): mark that token hash, or each hash in `token_hashes`, revoked locally. Applying a revocation directly is safe, because it only removes trust.
- `account_logout_all` / `account_disabled` / `account_changed`: mark every token of that account, and the account entry, as needing a database check, or remove them. Removing trust is safe; granting it again always needs the database.
- A message never makes an entry active by itself. Positive state always comes from the database.

**Seeding on startup.** On startup, and after a database reconnect, load the currently active tokens with a configured read-only `SeedQuery` (for amanapada, active rows of `amanapada.tokens` and `amanapada.access_tokens`, hashes and ids only), off to the side, then swap it in like the QTC. If seeding fails, start with an empty table; lookups then go to the database. Seeding is an optimization, not a requirement for correctness.

### 11.3 Publish points

Publish only after the database write committed successfully.

| Event | Code path | Hook |
| --- | --- | --- |
| Login | `api/auth/login/login.c` line 425, after `store_jwt` succeeds | `auth` login, token hash, account id |
| OIDC login | `api/auth/oidc_rp/oidc_rp_callback.c` line 692, after `store_jwt` succeeds | same |
| MCP token mint/exchange | `api/auth/tokens/tokens.c` line 519, after `store_jwt`; access token insert (QueryRef 176) in `tokens_store.c` | same, plus `token_id` |
| Renew | `api/auth/renew/renew.c` line 197, after `update_jwt_storage` | old hash revoked, new hash issued |
| Logout | `api/auth/logout/logout.c` line 160, after `delete_jwt_from_storage` | token hash revoked |
| OIDC end session | `api/auth/oidc_rp/oidc_rp_end_session.c` line 192 | token hash revoked |
| Back-channel logout, one token | `api/auth/oidc_rp/oidc_rp_backchannel.c` line 475, `oidc_rp_backchannel_revoke_jwt`, when called directly | one `logout` event for the token hash |
| Logout all: end one OIDC session | `oidc_rp_backchannel_end_sid` (line 515 onward), after its loop at line 535 has revoked each JWT of the session | one `logout_all` event per token set, with `token_hashes` |
| Logout all: end all sessions of an account | `oidc_rp_backchannel_end_sub`, then `oidc_rp_backchannel_revoke_account` (line 482), after QueryRef 20 at line 493 commits successfully | one `account_logout_all` event for the account id |
| Access token revoke | `api/auth/tokens/tokens.c` line 382, after `access_token_revoke` returns success | `token_id`, account id |
| Account disable, access revoked, role or researcher change | Conduit queries listed in `JwtTriggerQueryRefs` (for amanapada 4618, 4622, and any others Andrew names), through `live_refresh_note_query` after commit | account id from the request parameters when present; otherwise mark all account entries for recheck |

**Logout all.** Hydrogen has no separate logout-all endpoint; `/auth/logout` ends one JWT. The bulk paths are the two OIDC back-channel logout functions above. Each publishes **one** `auth.dirty` event, not one per JWT:

- `oidc_rp_backchannel_revoke_account`: after QueryRef 20 commits, mark every cached JWT of that account locally as needing a database check, then publish one `account_logout_all` message with `account_id`. Publish it before, and regardless of, the result of the later `oidc_rp_idp_purge_account`, because the JWTs are already deleted at that point. If QueryRef 20 fails, publish nothing.
- `oidc_rp_backchannel_end_sid`: collect the hashes of the JWTs revoked successfully by the loop, mark each one revoked locally, and after the loop publish one `logout_all` message with `token_hashes`. Do not also publish inside `oidc_rp_backchannel_revoke_jwt` for these calls. If some revocations fail, still publish the set that succeeded. Publish nothing if none succeeded.
- Limit one `token_hashes` list to 200 hashes to stay well below the NATS maximum payload. A larger set is split into chunks, one event per chunk of 200.
- Any future logout-all endpoint follows the same rule: one event per account, or per token set.

For the Conduit triggers, the account id is taken from the request parameters only to narrow the recheck. If it is missing, receivers recheck all cached accounts. That is slower but safe.

### 11.4 Message

Subject `cluster.<ClusterId>.auth.dirty` (with the group prefix when `NATS.Group` is set). Envelope as in 10.6, event `auth.dirty`, data:

```json
{ "database": "amanapada", "event_type": "logout", "token_hash": "<sha256 hex>", "token_id": 0, "account_id": 123, "expires_at": "2026-12-31T21:00:00Z", "generation": 42 }
```

Identifiers only: token hash (already a one-way hash), token id, account id, event type, expiry, generation. Never the token, a password, or any secret. `event_type` is one of `login`, `issued`, `renewed`, `logout`, `logout_all`, `revoked`, `account_logout_all`, `account_disabled`, `account_changed`. A `logout_all` message also carries `token_hashes`, an array of 1–200 token hashes for one token set; receivers reject a longer list or an invalid hash. The message validation enforces this before applying the event.

### 11.5 Fail closed

- A revocation, logout or disabled account must take effect on every pod within a bounded time: **N = 5 s** when NATS is healthy (publish plus apply), and at most the effective TTL when NATS messages are lost.
- TTL: `AuthCache.TtlSeconds` default 30. An entry older than the TTL is rechecked in the database before it is trusted.
- NATS outage: when this pod's NATS link is not up, or no message has been received and the link was down within the last interval, use `AuthCache.NatsDownTtlSeconds` default 5. It never extends trust. Setting it to 0 means every lookup goes to the database while NATS is down.
- Backstop: `AuthCache.VersionCheckSeconds` default 30 runs a cheap query for the latest revocation or account change time, and rechecks entries older than that change when messages may have been missed.
- These TTLs are accepted (Andrew, 2026 Dec 31). Propagation delay is always non-zero when someone logs out on one pod while the same user has a session open on another pod. "Logout all" deletes several JWTs and has the same inherent delay. The tradeoff is that most requests skip the database round trip, so the system is faster overall.
- Cache miss: check the database. Database unavailable and no fresh entry: refuse (unavailable), as today.
- Negative entries (token not found) expire after `NegativeTtlSeconds` default 5, and a `login`/`issued` message removes them.

### 11.6 Lua

`Gate.lua` `G.authenticate` does its own reads. Expose the account part of the cache to Lua as `H.auth.account_state(database, account_id)`, returning the cached account facts or nil on miss or stale, with the same TTL and fail-closed rules. Lua then falls back to `G.query` on nil. This is optional and comes after the C cache works.

### 11.7 Config

Under `Databases.LiveRefresh` (master switch shared with section 10 is not required; this has its own):

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `Databases.AuthCache.Enabled` | bool | `false` | Turns on the local JWT/session cache. |
| `Databases.AuthCache.TtlSeconds` | int | `30` | 1–3600. |
| `Databases.AuthCache.NatsDownTtlSeconds` | int | `5` | 0–TtlSeconds. |
| `Databases.AuthCache.NegativeTtlSeconds` | int | `5` | 0–60. |
| `Databases.AuthCache.MaxEntries` | int | `50000` | 100–5000000. LRU eviction. |
| `Databases.AuthCache.SubjectSuffix` | string | `"auth.dirty"` | Subject suffix. |
| `Databases.AuthCache.VersionCheckSeconds` | int | `30` | 0 or 5–3600. |
| `Databases.Connections[].LiveRefresh.JwtTriggerQueryRefs` | array of int | `[]` | Conduit QueryRefs that change account or token validity. |
| `Databases.Connections[].AuthCache.SeedQuery` | string | `""` | Read-only seed query. |

amanapada, when approved: `"AuthCache": { "Enabled": true }` under `Databases`, `"JwtTriggerQueryRefs": [4618, 4622]` in its connection, and add `{ "Subject": "auth.dirty", "Type": "cluster-wide" }` to `NATS.Subscriptions`.

### 11.8 Effect on today's outage

On 2026 Dec 31 one pod's slow queue was dead. MCP bearer validation runs QueryRef 18 (or 178) and `Gate.lua` runs its auth lookups on the slow queue, so every MCP call on that pod failed at auth with `no connection to the server`. With this cache, a token already in the local table and within its TTL would pass Hydrogen's check and Gate's account check without touching the dead queue. Calls would then fail only if the tool itself needed the dead queue, with a clear database error rather than an auth failure. Revocation stays safe: a logout or revoke on any pod publishes `auth.dirty`, which removes trust on every pod within seconds, and the TTL bounds any missed message. While the database is unreachable, an entry is trusted only until its TTL, and a miss is refused.

Database load per MCP call today: JWT callers about 1 read (QueryRef 18) plus 1–3 Gate reads; PAT callers QueryRef 178, roles (17), the touch write (179), possibly session claims (184), plus 1–3 Gate reads. That is roughly 2–4 reads for JWT callers and 4–7 queries for PAT callers. With a warm cache, the reads for token validity and account state become local, saving about 2–4 reads per JWT call and about 3–6 per PAT call. The touch write stays.

### 11.9 Tests

Unit tests: local hit within TTL; expired TTL rechecks; miss checks database and stores; revoked entry refused; database failure on miss refuses; NATS down uses the shorter TTL; messages never activate an entry; revocation message marks revoked; account message forces recheck; account logout-all of several JWTs publishes exactly one `account_logout_all` event and clears every cached JWT of that account but not other accounts; ending an OIDC session with several JWTs publishes exactly one `logout_all` event with all revoked hashes, including a partial set when one revocation fails; 201 hashes split into two events; a `logout_all` message with more than 200 hashes is dropped; identifiers only in payload; seed failure starts empty; LRU bound.

Acceptance: log in on one pod, then call MCP through each of the 5 pods; pass if the token works everywhere. Revoke an access token (or log out) on one pod; pass if all 5 pods refuse that token within **N = 5 s**, checked by direct calls to each pod IP on port 7002. Repeat with NATS down: all pods refuse within `NatsDownTtlSeconds` + 5 s, or immediately if set to 0. Disable an account through QueryRef 4618 and confirm refusal on all pods within N. Give one test account several JWTs, then end all of them through OIDC back-channel logout; pass if exactly one `auth.dirty` event is published for that account and all 5 pods refuse all of those JWTs within N. Repeat with back-channel logout of one OIDC session holding several JWTs, expecting one event for that token set. Kill one pod's slow queue and confirm cached tokens still authenticate during the outage, while a revoked token is still refused.

## 12. Decisions (Andrew, 2026 Dec 31)

1. **Reconnect default:** on everywhere from the first release. "Let's turn it on everywhere, no reason to wait 7d." The later default-change phase and its 7-day observation are removed. `Databases.Reconnect.Enabled` defaults to `true`. See sections 4.1 and 9.
2. **Unavailable threshold:** `UnavailableAfterSeconds` defaults to **10 s** and remains configurable (valid range 5–3600). See sections 4.1, 4.2, 4.6, 4.8 and 8.
3. **Which queues affect readiness:** any one dead queue of a required database makes that database unavailable, which is fatal for the pod's readiness. See section 4.6.
4. **Mid-statement write failures:** accepted. Return the error with `outcome_unknown: true`; do not retry automatically. See section 4.4.
5. **t-amanapada probes:** accepted. Apply the readiness probe change (period 5 s, timeout 2 s, failure threshold 2) at the same time as turning on `ReadinessDrain`. See sections 4.8 and 9, phase 2.
6. **Readiness drain default:** "everywhere" was about reconnect. `ReadinessDrain` stays `false` by default and is turned on for amanapada together with the probe change.
7. **Live QTC refresh:** added to this plan (section 10), with a publisher and a subscriber handler that share one reload routine.
8. **JWT cache:** a separate later phase (section 11), using Andrew's lookup-then-refresh design.
9. **QTC version-check backstop:** a per-database setting, `Databases.Connections[].LiveRefresh.VersionCheckSeconds`, default **300 s (5 minutes)**. Stored queries change rarely, so a 60 s check is more frequent than needed. See sections 10.3, 10.8, 10.9 and 10.11.
10. **NATS authentication:** NATS stays without auth because it is entirely internal to the cluster. Auth may be added later but is not needed now. The optional `${env.NATS_PASSWORD}` note for later remains in section 10.7.
11. **JWT cache TTLs:** **30 s** normally and **5 s** while NATS is down are accepted. Propagation delay is always non-zero when someone logs out on one pod while having a session open on another. "Logout all", which deletes several JWTs, has the same inherent delay. The tradeoff is that most requests skip the database lookup, so the system is more performant overall; this delay is the cost. Further reasoning: a web page already open in a browser, filled with data fetched using the JWT, does not disappear when the JWT is revoked somewhere else. Only the JWT's own expiry (around 10 to 15 minutes) eventually covers that, so a revocation window always exists. The goal is to keep the window short while making routine auth checks as fast as possible. See sections 11.3 and 11.5.

## 13. Open decisions for Andrew

None.
