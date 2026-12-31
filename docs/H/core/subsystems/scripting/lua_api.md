# Hydrogen Lua Host API

This document is the authoritative reference for the `H` global table exposed to Lua scripts running inside the Hydrogen Scripting subsystem.

For a human-oriented introduction to Lua itself, multiline strings, and practical scripting patterns, start with [LUA_GUIDE.md](/docs/H/LUA_GUIDE.md).

The design reflects the decisions recorded in [Phase 2 of the Scripting implementation plan](/docs/H/plans/complete/LUA_PLAN_COMPLETE.md). If a question is not answered here, the implementation does not exist yet, or the answer is a deferred later phase.

## Conventions Used in This Document

- `lua` code blocks show the script-facing API.
- `c` code blocks show the C-side signatures where they help clarify behavior.
- All durations are seconds or milliseconds as labeled.
- "Returns a handle" means a light userdata opaque value. `H.wait` is the only correct way to consume one.

## The `H` Table

`H` is a regular Lua table installed as a global by the host at context creation. Every `H` function is implemented in C; sub-tables are also regular tables.

```lua
H.log.{trace,debug,info,warn,error,fatal}
H.system.{uptime, now, now_iso, instance_id, version, info}
H.gc.{collect, step, count, isrunning}
H.sleep
H.shutdown_requested
H.set_current_state
H.set_result
H.set_result_json
H.scoreboard.{list, get, submit, cancel}
H.query, H.altquery, H.authquery
H.query_sync, H.altquery_sync, H.authquery_sync   -- convenience wrappers
H.wait
H.http.{get, post}
H.http.{get_sync, post_sync}            -- convenience wrappers
H.llm.{call, list}
H.llm.{call_sync, list_sync}            -- convenience wrappers
H.mail.send, H.mail.send_sync
H.notify.send, H.notify.send_sync
H.mcp.{list, call, call_async, elicit_url, upload_target, files_client}
H.nats.{broadcast, broadcast_sync, status, instances}
H.blob.{probe, put, get, info, usage, mint_upload_token, fetch}
H.idp.request
H.json.{encode, decode, array, null}
H.str.{trim, lower_utf8, upper_utf8, fold_accents, html_escape, url_encode, url_decode}
H.crypto.{sha256_hex, hmac_sha256_hex, random_hex, base64_encode, base64_decode}
H.uuid.v4
H.time.{parse_iso, format_utc, format_tz}
H.system_token
```

The exact list grows as later phases land. Anything not listed above is not yet implemented.

## Implemented vs Deferred

| Status | Feature |
| -------- | --------- |
| ✅ Implemented | All `H.*` functions listed above, including dual-mode `H.mail.send` / `H.mail.send_sync` (template + freeform), `H.set_result_json`, `H.json`, `H.str`, `H.crypto`, `H.uuid.v4`, `H.time`, `H.mcp.list` / `H.mcp.call` / `H.mcp.call_async` / `H.mcp.elicit_url` / `H.mcp.upload_target` / `H.mcp.files_client`, `H.nats.broadcast` / `H.nats.broadcast_sync` / `H.nats.status` / `H.nats.instances`, `H.idp.request` when an OIDC RP account proxy is enabled, and `H.blob.probe` / `H.blob.put` / `H.blob.get` / `H.blob.info` / `H.blob.usage` / `H.blob.mint_upload_token` / `H.blob.fetch` when `scripts.options` lists a store |
| ✅ Implemented | REST client script invoke: JWT `POST /api/conduit/script`, `GET /api/conduit/script/{job_id}` ([script.md](/docs/H/api/conduit/script.md)) |
| 🔒 Permanent shim | `H.notify.send` / `H.notify.send_sync` always return `"notify: deferred to mailrelay rules"` (no channel map; use `H.mail`) |
| ⏭️ Deferred | `H.scoreboard.submit` with DB-backed script loading (Phase 20+), `H.scoreboard.cancel` (Phase 11+), durable workflow engine, advanced sandboxing, public/no-JWT invoke, WebSocket job progress |
| ✅ Implemented | Signed webhook ingress: `POST /api/conduit/webhook/{hook}` (C HMAC, one configured script, no JWT, no `H.request`) ([webhook.md](/docs/H/api/conduit/webhook.md)) |
| ⏭️ Deferred | Inbound HTTP (`H.request`) on the `H` table. Webhooks inject `params` from C. Do not open `/api/conduit/script` without JWT. |

## Async Handles and `H.wait`

### Shape

A handle is an opaque light userdata wrapping a C-allocated `H_Handle*`. Handles are single-allocation, GC-cleaned by the host via a `__gc` metamethod, and cannot be forged from Lua.

```c
typedef struct H_Handle {
    H_HandleKind    kind;           // H_HK_QUERY, H_HK_HTTP, H_HK_LLM, H_HK_MAIL, H_HK_NOTIFY
    bool            consumed;       // 1 after H.wait has returned
    int             refcount;       // Phase 17: for background HTTP workers
    bool            refcount_mutex_initialized;
    pthread_mutex_t refcount_mutex;
    char*           query_id;       // strdup'd; NULL for pre-submit failures
    DatabaseQueue*  db_queue;       // not owned; NULL for pre-submit failures
    char*           error;          // strdup'd; non-NULL means handle is in error state

    // Phase 16: HTTP kind fields
    char*           http_url;
    char*           http_method;
    char*           http_body;
    char*           http_content_type;
    int             http_timeout;
    void*           http_headers_slist;  // struct curl_slist*
    pthread_mutex_t http_mutex;
    pthread_cond_t  http_cond;
    bool            http_ready;
    bool            http_cancelled;
    bool            http_initialized;
    int             http_result_status;
    char*           http_result_headers_json;
    char*           http_result_body;
    char*           http_result_error;
    long            http_result_elapsed_ms;

    // Phase 18: LLM kind fields
    char*           llm_model_name;
    char*           llm_prompt;
    int             llm_max_tokens;
    double          llm_temperature;
    char*           llm_db_name;
    char*           llm_result;
    char*           llm_result_json;
    char*           llm_error;
    int             llm_timeout;
    bool            llm_list;

    // Phase 19: Mail and Notify stub fields
    char*           mail_error;
    char*           notify_error;
} H_Handle;
```

### `H.wait`

```lua
H.wait(handle)                         -- single
H.wait(handle1, handle2, ...)          -- variadic
```

For `N` handles, `H.wait` returns `2 * N` values in this order: `r1, r2, ..., rN, e1, e2, ..., eN`. Each `rI` is the result table on success, or `nil` if the corresponding `eI` is non-nil. Each `eI` is `nil` on success or a string on failure.

- Blocks the calling thread until every handle is ready or its timeout fires.
- A per-handle timeout is the same `timeout_seconds` used when the handle was created. A timeout produces `result == nil, err == "timeout after Ns"`.
- `H.wait` of zero handles returns nothing and is a no-op.
- Handles are consumed: after `H.wait` returns, the handle is invalidated and must not be used again.

```lua
local h1 = H.query("SELECT * FROM foo WHERE id = :id", { id = 123 })
local h2 = H.http.post(url, body, headers)
local r1, r2, e1, e2 = H.wait(h1, h2)
if e1 or e2 then
    H.log.error("failed: %s / %s", tostring(e1), tostring(e2))
    return
end
-- use r1.rows, r2.status, etc.
```

## Logging

### `H.log`

```lua
H.log.trace(fmt, ...)   -- LOG_LEVEL_TRACE
H.log.debug(fmt, ...)   -- LOG_LEVEL_DEBUG
H.log.info(fmt, ...)    -- LOG_LEVEL_INFO
H.log.warn(fmt, ...)    -- LOG_LEVEL_WARN
H.log.error(fmt, ...)   -- LOG_LEVEL_ERROR
H.log.fatal(fmt, ...)   -- LOG_LEVEL_FATAL
```

`fmt` is passed to `log_this` with the `Scripting` subsystem tag, so all Lua log lines appear in the same pipeline as the rest of Hydrogen, including VictoriaLogs. Variadic args must match the format specifiers exactly (the `num_args` count in `log_this`).

When called from a worker job context, the message is prefixed with `[job:<id>]` for correlation with the scoreboard.

## System Information

### `H.system.info`

```lua
H.system.info()    -- returns table, full system status JSON
```

Returns the same JSON object as an authenticated `GET /api/system/info` (including
the `scripting` scoreboard), built from the **same C collectors** — not by
HTTP-calling the REST endpoint. The returned table is the decoded JSON object.

Always includes scripting (MCP tool invocations always carry a Bearer token).
Returns `nil` if the internal collectors fail.

```lua
local info = H.system.info()
H.log.info("version: %s, uptime: %.0fs", info.version, info.uptime)
H.log.info("scripting workers: %d", info.scripting.worker_count)
```

### `H.system`

```lua
H.system.uptime()        -- returns number, seconds since server start
H.system.now()           -- returns number, epoch seconds (float)
H.system.now_iso()       -- returns string, ISO 8601 UTC
H.system.instance_id()   -- returns string, stable per-process UUID
H.system.version()       -- returns string, hydrogen VERSION
```

None of these can fail.

## Cooperative Shutdown

### `H.sleep`

```lua
H.sleep(milliseconds)
```

Blocks the calling Lua state for at most `milliseconds` ms, polling the scripting shutdown flag every 100 ms. Returns early if the subsystem is being landed. Returns nothing. Non-positive ms is treated as "no sleep" and returns immediately.

`H.sleep` is the safe way for an Orchestrator loop to wait between iterations. Plain Lua loops with no sleep will pin a worker core.

### `H.shutdown_requested`

```lua
H.shutdown_requested() -> boolean
```

Returns `true` if `landing_scripting_subsystem()` has begun. Long-running Orchestrator loops are expected to check this on every iteration and exit cleanly.

```lua
while not H.shutdown_requested() do
    do_work()
    H.sleep(1000)
end
```

## Garbage Collection Control

### `H.gc`

```lua
H.gc.collect()      -- runs a full GC cycle, returns nothing
H.gc.step()         -- runs one incremental step, returns nothing
H.gc.count()        -- returns current memory in KB
H.gc.isrunning()    -- returns boolean
```

These functions expose `lua_gc` operations to Lua. The progress hook samples memory via `H.gc.count()` but does not collect; long-running scripts (the Orchestrator) should call `H.gc.collect()` on their own cadence in their scheduling loop. Workers don't need to - `lua_close` at job end handles cleanup.

## Progress Reporting

### `H.set_current_state`

```lua
H.set_current_state("Loading customer data")
H.set_current_state("Day 47 of 300")
```

Updates the current job's `current_state` field in the scoreboard. Available only inside a worker job context. Calling from the Orchestrator is a no-op (it has no scoreboard entry).

The string is copied into a C-owned buffer immediately, so the Lua value can be garbage-collected right after the call.

### `H.set_result`

```lua
H.set_result(type, location)
```

Sets artifact metadata for the current job. `type` is a label for the artifact kind (e.g. "json", "file", "db-ref"). `location` is a path, URI, or reference to retrieve the artifact. Either may be empty to clear the field.

Available only inside a worker job context. The Orchestrator is a no-op caller.

### `H.set_result_json`

```lua
H.set_result_json({ ok = true, data = value })
```

Attaches an inline JSON **body** for the current job so REST clients
(`POST /api/conduit/script`) can return it in the response `result` field.
The host encodes the Lua table with jansson (pure 1..n integer keys → JSON
array; empty table → object). On success, `result_type` is set to `"json"`.

Size is capped by `Scripting.ClientInvokeMaxResultBytes` (default 100 MiB).
That default matches the scoreboard hard ceiling. A smaller config value
lowers the cap. A larger config value leaves the ceiling at 100 MiB.
Encode or store failures are logged; the call does not raise into Lua.

Available only inside a worker job context. The Orchestrator is a no-op caller.
Prefer this over `H.set_result` when the caller needs a JSON payload rather than
type/location metadata alone.

See [script.md](/docs/H/api/conduit/script.md) for the HTTP contract and
`params` / `_hydrogen` injection.

## Scoreboard (Phase 5 and Later)

The scoreboard is the in-memory record of all jobs in flight, plus the Orchestrator's view of its own state.

```lua
H.scoreboard.list()                  -- handle: { jobs = { ... } }
H.scoreboard.get(job_id)             -- handle: { job = {...} }
H.scoreboard.submit(entry)           -- handle: { job_id = "..." }
H.scoreboard.cancel(job_id)          -- handle: { cancelled = true }
```

The exact shape of `entry` and the fields of the `job` object:

```lua
{
    job_id = "ABCDE",
    script_name = "my_script",
    status = "pending" | "running" | "completed" | "failed" | "killed",
    params_json = "{...}" | nil,
    created_at = 1234567890.123,
    started_at = 1234567891.123 | nil,
    finished_at = 1234567892.123 | nil,
    instruction_count = 1000,
    memory_used_kb = 512,
    current_state = "Processing..." | nil,
    max_runtime_seconds = 3600,
    kill_requested = false | true,
    error_message = "..." | nil,
    error_traceback = "..." | nil,
    result_type = "workflow" | nil,
    result_location = "workflow:ABCDE" | nil,
    result_json = "{...}" | nil   -- from H.set_result_json; omitted from /api/system/info
}
```

## Database Queries

All three query functions are async-first. They return a handle immediately. The `*_sync` variants are sugar: they submit and wait in one call.

A script or MCP tool invoked with a Hydrogen JWT enforces `ClaimParams` on these calls. `H.query` and `H.altquery` use the session that invoked the script. `H.authquery` uses the claims in its token argument, including when the Orchestrator calls it. The Orchestrator and webhook jobs are not checked on `H.query` or `H.altquery`. A connection without `ClaimParams` is unchanged. A target database that differs from the token database and has `ClaimParams` is refused.

A mapped parameter must be the claim integer. A required name that is absent sets the handle error to `Missing required authenticated parameter: <name>` and does not submit. Any other failure sets `Authenticated parameter mismatch`. `H.wait` and the `_sync` wrappers return that string. They do not use the HTTP status codes from the Conduit endpoints. The script can read `params._hydrogen.session` when the token carried a JSON object. Enforcement uses a server-side copy, so changing the Lua table does not change the check.

### `H.query`

```lua
H.query(sql, params, opts?) -> handle
H.query_sync(sql, params, opts?) -> result, err
```

- `sql` is a string. The query is dispatched through the conduit queue layer using the **configured default database** (`config->scripting.default_database`).
- `params` is a Lua table of named parameters. Each value is serialized using Hydrogen's typed JSON binding model: numbers → `INTEGER` or `FLOAT`, strings → `STRING`, booleans → `BOOLEAN`, nested tables → JSON objects. There is no positional `?` binding.
- `opts` is an optional table:
  - `timeout` (number, seconds) - default from `scripting.default_query_timeout` config. Used as the wait deadline and as the lifetime of any service token issued for this call.

If `scripting.default_database` is not set and there is not exactly one configured database, the handle is created in an error state and `H.wait` returns `err = "H.query: no database specified and no scripting.default_database configured"`.

```lua
local h = H.query("SELECT * FROM users WHERE id = :id", { id = 123 })
local res, err = H.wait(h)
if err then return H.log.error("query failed: %s", err) end
H.log.info("got %d rows", #res.rows)
```

### `H.altquery`

```lua
H.altquery(database_name, sql, params, opts?) -> handle
H.altquery_sync(database_name, sql, params, opts?) -> result, err
```

Same as `H.query` but the database name is explicit. `database_name` must be a non-empty string and must match a configured database.

```lua
local h = H.altquery("reporting", "SELECT count(*) FROM events WHERE day = :d",
                    { d = "2026-06-30" })
local res = H.wait(h)
```

### `H.authquery`

```lua
H.authquery(token, sql, params, opts?) -> handle
H.authquery_sync(token, sql, params, opts?) -> result, err
```

Authenticated single query. `token` is a bearer token string (a real JWT). The database is taken from the token's `database` claim, exactly like the REST `/api/conduit/auth_query` endpoint. `sql`, `params`, and `opts` are the same as `H.query`.

`H.authquery` does **not** bypass authentication. There is no server-side "trusted Lua" path; the token is validated by the same code that validates REST tokens. Audit logs and any future per-claim RBAC apply uniformly.

```lua
local h = H.authquery(token, "SELECT * FROM orders WHERE customer_id = :c",
                      { c = 42 })
local res, err = H.wait(h)
```

### Result Tables

Query results are returned as Lua tables. The shape:

```lua
{
    rows = { row1, row2, ... },           -- array of result row objects
    affected_rows = 0,                    -- engine-reported count (INSERT/UPDATE/DELETE)
    column_names = { "col1", "col2", ... }, -- field names (Phase 14)
    elapsed_ms = 42,                        -- query duration in milliseconds
}
```

`affected_rows` is the engine's reported count, used by the atomic-claim pattern. It is set to a non-zero value for `INSERT`, `UPDATE`, and `DELETE` statements on all four supported engines (SQLite, MySQL, PostgreSQL, DB2) and to `0` for `SELECT` statements.

`column_names` is an array of column name strings.

`elapsed_ms` is the query duration in wall-clock milliseconds.

The same fields are also surfaced in the conduit REST response, so REST and Lua clients see the same values for the same query.

## Atomic Task Claiming

Hydrogen's scripting layer supports **exactly-once** task claiming across multiple server instances using a single conditional `UPDATE` and the engine's `affected_rows` reporting. No transactions, no GUIDs, no claim tokens are needed: the `WHERE` clause is the lock, and `affected_rows` is the verdict.

### The Recipe

```lua
local res, err = H.wait(H.query([[
   UPDATE tasks
      SET status      = 'taken',
          claimed_by  = :instance,
          claimed_at  = now()
    WHERE id     = :id
      AND status = 'open'
]], {
   id       = task_id,
   instance = H.system.instance_id(),
}))

if err then
   H.log.error("claim query failed: %s", err)
   return false
end

if res.affected_rows == 1 then
   -- We own the task. The WHERE clause matched exactly one row,
   -- so we are the unique winner of the claim.
   return true
else
   -- res.affected_rows == 0. Someone else already claimed it
   -- (or the task is no longer in 'open' state). Try the next one.
   return false
end
```

See Phase 14 of the implementation plan for full details.

## Service Tokens

### `H.system_token`

```lua
H.system_token(database_name, timeout_seconds?) -> string
```

Mints a short-lived service JWT for server-internal use. Useful when a Lua script needs to call `H.authquery` without holding an external user token.

- `database_name` (string) is placed in the `database` claim.
- `timeout_seconds` (number) is the lifetime of the token. Default: `scripting.default_query_timeout` config.
- `sub` claim is `"hydrogen-scripting"`.
- The token is signed with Hydrogen's own signing key, so `H.authquery` accepts it without any further configuration.

```lua
local token = H.system_token("reporting", 30)
local h = H.authquery(token, "SELECT * FROM events LIMIT :n", { n = 10 })
local res, err = H.wait(h)
```

The `exp` of the minted token is `now + timeout_seconds`. The same `timeout_seconds` is the wait deadline for any handle created from this call. The two cannot drift apart.

## HTTP

### `H.http.get`, `H.http.post`, `H.http.request`

```lua
H.http.get(url, headers?, opts?) -> handle
H.http.post(url, body?, headers?, opts?) -> handle
H.http.request(method, url, body, headers, opts) -> handle
H.http.get_sync(...) -> result, err
H.http.post_sync(...) -> result, err
H.http.request_sync(method, url, body, headers, opts) -> result, err
```

- `method` (string, required for `request`) — one of `GET`, `POST`, `PUT`, `DELETE`, `PROPFIND`, `REPORT`, `MKCALENDAR`, `PROPPATCH`. The match is exact. `CONNECT`, `TRACE`, and any other token set the handle error.
- `url` (string, required)
- `body` (string or nil) — sent as-is. `H.http.get` does not send a body. `H.http.post` still accepts a headers table in the body slot when no body string is passed.
- `headers` (table, optional) - string keys to string values; multi-value headers are collapsed per RFC 7230
- `opts.timeout` (number, seconds) - default from `config->scripting.DefaultHTTPTimeout` (30 s)
- `opts.content_type` (string) - sent when the call has a body or an explicit content type. `H.http.post` keeps its previous content-type rule.

`H.http.get` and `H.http.post` call the same path as `H.http.request`. Backed by libcurl via the OIDC RP HTTP helper, extended in Phase 16 with response-header capture and a 16 MiB body cap. PUT, DELETE, and the CalDAV verbs use `CURLOPT_CUSTOMREQUEST` on that helper. The OIDC call sites keep their 1 MiB cap; only the scripting layer uses 16 MiB. `verify_ssl` is always `true` for production `H.http` calls.

Result table:

```lua
{
    status     = 200,              -- HTTP status code (long)
    headers    = { ... },          -- response header table (RFC 7230 multi-value collapsed)
    body       = "...",            -- response body as a string
    elapsed_ms = 42,               -- wall-clock milliseconds
}
```

A status such as 207 or 412 is that table, and `err` is nil. The status is data. A transport failure is `(nil, message)`.

Always returns a handle; `H.wait` performs the call and returns `(result, err)`. On any error before the network call (missing url, rejected method, allocation failure), the handle is created with `error` set and `H.wait` returns `nil, "<message>"` without raising a Lua error.

Phase 17 moves HTTP calls onto a background thread so multiple `H.http` calls can run in parallel and join later via `H.wait`.

## LLM

### `H.llm.call`

```lua
H.llm.call(args, opts?) -> handle
H.llm.call_sync(args, opts?) -> result, err
```

- `args` is a Lua table:
  - `model` (string, required) - the model name. The server resolves it via `chat_engine_cache_lookup_by_name`; Lua never sees provider, endpoint, or API key.
  - `prompt` (string, required)
  - `max_tokens` (number, optional)
  - `temperature` (number, optional)
  - any other field is forwarded to the chat proxy
- `opts.timeout` (number, seconds)

The server uses the engine cache of the configured scripting default database. Streaming is not exposed in v1; the synchronous `chat_proxy_send_request` path is used.

### `H.llm.list`

```lua
H.llm.list() -> handle
H.llm.list_sync() -> result, err
```

Returns a handle that resolves to a result table:

```lua
{
    models = {
        { name = "grok-light", model = "grok-light", provider = "xai", is_default = true },
        { name = "llama-3", model = "llama-3", provider = "ollama", is_default = false },
        ...
    }
}
```

The models are enumerated from the ChatEngineCache in the configured database, reusing the same enumeration the conduit status endpoint produces.

## Mail and Notify

### `H.mail.send`, `H.notify.send`

```lua
H.mail.send(message, opts?) -> handle
H.mail.send_sync(message, opts?) -> result, err
H.notify.send(message, opts?) -> handle
H.notify.send_sync(message, opts?) -> result, err
```

`H.mail` queues mail through the internal Mail Relay producers. Scripts must
not open SMTP sockets or call REST to send mail. `H.wait` / `send_sync` wait
only for **queue acceptance**, not SMTP delivery.

Exactly one of two modes is required:

1. **Template mode** — `template` or `template_key` (+ optional `params`) via
   `mailrelay_send_template`.
2. **Freeform mode** — `subject` plus at least one of `text_body`, `html_body`,
   or `body` (alias for `text_body`) via `mailrelay_send_direct`. Bodies are
   literal; no `%MACRO%` expansion.

Mixing template and freeform fields is rejected with `MAIL_PARAM_MISSING`.

Template mode:

```lua
{
    template = "mail.test",          -- or template_key (either accepted)
    to       = "alice@example.com" | { "a@x.com", "b@x.com" },
    cc       = "...",                -- optional string or array
    bcc      = "...",                -- optional string or array
    params   = { NAME = "Ada" },     -- optional string→string map for macros
    from     = "...",                -- optional; defaults to MailRelay.DefaultFrom
    reply_to = "...",                -- optional
    idempotency_key = "...",         -- optional; auto UUID if omitted
    priority = 0,                    -- optional
}
```

Freeform mode:

```lua
{
    to         = "alice@example.com" | { "a@x.com" },
    subject    = "Alert",
    text_body  = "Plain text body",  -- or body = "..." alias
    html_body  = "<p>optional</p>",  -- optional if text_body/body set
    from       = "...",              -- optional
    reply_to   = "...",              -- optional
    idempotency_key = "...",         -- optional; auto UUID if omitted
    priority   = 0,                  -- optional
}
```

At least one of `to` / `cc` / `bcc` is required. REST
`POST /api/mailrelay/send` remains template-only; freeform is Lua-only.

Success result from `H.wait` / `send_sync`:

```lua
{ message_id = "...", status = "queued" }, nil
```

Error result: `nil, "MAIL_...: ..."` (stable codes such as
`MAIL_TEMPLATE_NOT_FOUND`, `MAIL_RECIPIENT_INVALID`, `MAIL_DISABLED`,
`MAIL_QUEUE_FULL`, `MAIL_PARAM_MISSING`).

`message` shape for `H.notify.send` (accepted for API stability, ignored):

```lua
{
    channel = "sms" | "push",
    to      = "..." | { "..." },
    body    = "...",
}
```

`H.notify` is a **permanent compatibility shim**. Every send / send_sync /
wait path returns `"notify: deferred to mailrelay rules"` — no silent success,
no enqueue, no channel→template map. Production delivery is `H.mail` (template
or freeform), Mail Relay REST, events, or `LogNotify` fanout only.

## Examples

### Basic Query with Error Handling

```lua
local h = H.query("SELECT * FROM users WHERE id = :id", { id = 123 })
local res, err = H.wait(h)
if err then
    H.log.error("query failed: %s", err)
    return
end
H.log.info("got %d rows", #res.rows)
for _, row in ipairs(res.rows) do
    H.log.info("user: %s (email: %s)", row.name, row.email)
end
```

### Async Fan-Out with Multiple Handles

```lua
local h1 = H.query("SELECT count(*) FROM orders", {}, { timeout = 10 })
local h2 = H.query("SELECT count(*) FROM products", {}, { timeout = 10 })
local h3 = H.http.get("https://api.example.com/health")

local r1, r2, r3, e1, e2, e3 = H.wait(h1, h2, h3)
if e1 or e2 or e3 then
    H.log.error("wait failed: %s / %s / %s", e1 or "ok", e2 or "ok", e3 or "ok")
    return
end

H.log.info("orders: %d, products: %d, api: %s", 
           r1.rows[1][1], r2.rows[1][1], r3.status)
```

### Task Claiming Pattern

```lua
local function claim_work_item(item_id)
    local res, err = H.wait(H.query([[
        UPDATE tasks
           SET status = 'taken',
               claimed_by = :instance,
               claimed_at = :now
         WHERE id = :id AND status = 'open'
    ]], {
        id = item_id,
        instance = H.system.instance_id(),
        now = H.system.now()
    }))
    if err then
        H.log.error("claim failed: %s", err)
        return nil
    end
    return res.affected_rows == 1
end
```

### Orchestrator Loop with Shutdown

```lua
while not H.shutdown_requested() do
    local tasks = H.wait(H.query("SELECT id FROM tasks WHERE status = 'pending'"))
    for _, row in ipairs(tasks.rows) do
        H.wait(H.query("UPDATE tasks SET status = 'processing' WHERE id = :id", { id = row.id }))
    end
    H.sleep(5000)  -- 5 seconds between polls
end
H.log.info("Orchestrator shutting down gracefully")
```

### LLM Interaction

```lua
local h = H.llm.call({
    model = "grok-light",
    prompt = "Summarize this report: " .. report_text,
    max_tokens = 500
})
local res, err = H.wait(h)
if err then
    H.log.error("LLM call failed: %s", err)
    return
end
H.log.info("LLM response: %s", res.response)
```

## `H.mcp` (MCP protocol helpers)

C host functions only. Content-block builders (`text` / `image` / `audio` / `resource_link` / `tool_error`) are pure Lua in seeded `Mcp.Helpers` (not C). Subsystem: [mcp.md](/docs/H/core/subsystems/mcp/mcp.md). HTTP: [mcp_endpoints.md](/docs/H/api/mcp/mcp_endpoints.md).

```lua
rows, next_cursor = H.mcp.list(cursor?, page_size?)
result, err = H.mcp.call("Group.Name", args?)
handle = H.mcp.call_async("Group.Name", args?)
result, err = H.wait(handle)
table_or_nil, err = H.mcp.elicit_url({ message = "...", url = "https://...", elicitation_id = "..." })
target, err = H.mcp.upload_target("store", { file_id = "..." })
declared = H.mcp.files_client()
```

- `list` uses QueryRef **#152**. Each row: `name` (`Group.Name`), `group`, `script`, `summary`, `schema`, `annotations`. JSON text columns are decoded to tables; `nil` if absent (`Mcp.Server` applies the permissive `{"type":"object"}` fallback). `Mcp.Server` treats `schema.uri` as a resource, `schema.arguments` without `inputSchema` as a prompt, and other `mcp_access` names as tools (Helpers/Server hidden). Names are two-segment `Group.Name` (`H.mcp.call` splits on the first dot). There is no `mcp_kind` column.
- `call` re-checks `mcp_access` via QueryRef **#153**, injects parent `params._hydrogen`, rejects tool-supplied `_hydrogen`, and runs the tool in a **child `lua_State` on the same worker** (does not enqueue a scoreboard job).
- **Deadlock:** never implement tool dispatch as “submit job + `H.wait`” from `Mcp.Server`. Two concurrent `tools/call`s with `WorkerCount=2` would occupy both workers waiting for jobs that cannot start. `H.mcp.call` is inline so the worker stays busy on the tool itself.
- `call_async` uses the same allowlist then **queues** a job. Do not `H.wait` on more in-flight MCP jobs than `WorkerCount - 1`.
- `elicit_url` returns one table when URL elicitation is enabled, the session negotiated `2025-11-25`, and the client sent `capabilities.elicitation.url` as an object. Otherwise it returns nil and `elicitation_unavailable`. The table includes `content` and `_mcp_url_elicitation`. Hydrogen rewrites that tool result to JSON-RPC error `-32042` when the session is ready. A stateless session cannot elicit.
- `upload_target` returns nil and `files_disabled` until `MCP.Extensions.Files.Enabled`. On success it returns `fileId`, `url`, `path`, `method` (`PUT`), `headers`, `credentials` (`omit`), `expiresAt`, and `maxBytes`. The script's store list must include the store. An empty upload origin leaves `url` equal to `path`.
- `files_client` is one boolean. It is false until the files extension is enabled. When the extension is on, it reads `params._hydrogen.files_client_upload`.
- Missing and `mcp_access=0` both return `"not found"` (no existence leak). Independent of `scripts.invokable`.
- Tool scripts should `H.set_result_json({...})`. Tool failures are `result.isError` (Lua), not JSON-RPC `error`. Use `Mcp.Helpers.tool_error` rather than assembling that shape by hand.

Example `tools/call` handler in `Mcp.Server`:

```lua
local result, err = H.mcp.call(params.params.name, params.params.arguments)
if err then
    return H.set_result_json({
        jsonrpc = "2.0",
        id = params.id,
        result = { isError = true, content = { { type = "text", text = err } } },
    })
end
H.set_result_json({ jsonrpc = "2.0", id = params.id, result = result })
```

## `H.nats`

C host functions for the NATS client. Subsystem: [nats.md](/docs/H/core/subsystems/nats/nats.md). HTTP: [nats_endpoints.md](/docs/H/api/nats/nats_endpoints.md).

```lua
ok, err = H.nats.broadcast(event, data)
ok, err = H.nats.broadcast_sync(event, data)
status = H.nats.status()
instances = H.nats.instances()
```

- `broadcast` and `broadcast_sync` publish one envelope. `data` must be a JSON object. A Lua array is rejected. An empty table is an object.
- `cache.invalidate_by_ref` is the only event that deletes result-cache rows. `data` needs a non-empty string `database`, an integer `query_ref`, and a string `reason`. The wire suffix is `cache.invalidate`.
- Every other event is published with the event string as the subject suffix and does not evict. The exact name `app_state` returns `"reserved"`.
- Failure is two values: `nil` and one of `"disabled"`, `"bad event"`, `"reserved"`, `"link down"`, or `"publish failed"`. `broadcast_sync` returns `"link down"` without publishing when the link is not `up`.
- Success is boolean `true`. For `broadcast_sync` that means the flush wrote the bytes. It is not a peer acknowledgement. `broadcast` may queue while the link is down.
- `status` returns `enabled`, `link`, `presence`, `singleton`, `peers`, `alive`, and `self`. It does not return message counters.
- `instances` returns `singleton`, `self` (including `"none"`), and a 1-based `peers` array of `id`, `state`, and `websocket_connections`. Presence off still returns `self` and an empty `peers` array.
- There is no `H.nats.subscribe` and no `H.nats.unsubscribe`. The NATS thread does not call Lua.

```lua
local ok, err = H.nats.broadcast_sync("order.updated", { id = 42 })
if not ok then
    H.log.error("NATS publish failed: %s", err)
end
```

## `H.idp.request`

Installed on `H.idp`. The account proxy is off unless a provider sets `AccountProxy.Enabled`. The call does not accept a URL. It accepts an allow-listed method and path. The Hydrogen JWT hash stays in C.

```lua
result, err = H.idp.request(method, path, opts)
```

- `method` and `path` are strings. `opts` is an optional table with `query` (string) and `timeout` (seconds).
- Success is a table and then `nil`. The table has `status` (upstream HTTP status), `body` (compact JSON text, or `""`), and `json` (the decoded object, or an empty table).
- Failure is `nil` and a table `{ code = "...", message = "..." }`. Codes are `not_configured`, `unbound_session`, `path_not_allowed`, `no_idp_token`, `idp_session_expired`, `upstream_timeout`, `upstream_too_large`, and `upstream_error`.
- The proxy, the path allow-list, and the byte cap are in [oidc_oauth21.md](/docs/H/api/oidc/oidc_oauth21.md).

A post-login hook script is not this call. Hydrogen starts it after account linking. The parameter object is `account_id`, `provider`, `iss`, `sub`, `email`, `email_verified`, `preferred_username`, `name`, `given_name`, `family_name`, `linked_now`, `provisioned_now`, and `_hydrogen` with `user_id`, `database`, and `hook` set to `post_login`. A result that sets `ok` to false or 0 denies the sign-in when `OnFailure` is `deny`.

## `H.blob`

Installed only when `scripts.options` lists at least one store and the count is at least 1. An empty list leaves `H.blob` unset. The placeholder list in `H_lua_install_api` does not create the table.

```json
{ "blob": { "stores": ["mail"] } }
```

HTTP detail is [blob_endpoints.md](/docs/H/api/blob/blob_endpoints.md). Store setup is [blob_operator.md](/docs/H/api/blob/blob_operator.md).

```lua
record, err = H.blob.probe(store, id, byte_len)
record, err = H.blob.put(store, bytes)
plain, content_type = H.blob.get(store, id)
record, err = H.blob.info(store, id)
usage, err = H.blob.usage(store)
link, err = H.blob.mint_upload_token(store, opts)
```

- The database is the JWT `database` claim, copied from the host-injected JSON before the script runs. A later write to `params._hydrogen.database` does not change the row. The script does not pass a database argument. A missing claim is `"database claim missing"`. A claim of 256 characters or more is `"error"`. `Scripting.DefaultDatabase` is not a fallback. When the database sets `BlobCell`, `H.blob` reads that key from the bound `session`. A missing session, a missing key, or a value that is not a positive integer is `"Authenticated parameter mismatch"` and the call does not touch the archive. An omitted `BlobCell` leaves cell 0 and the legacy paths. `ClaimParams` does not rewrite the arguments of these calls. A blob in another cell is `"not found"`.
- A store outside the script's list is `"store denied"` before config lookup. An allowed name that is not configured is `"not found"`. A name longer than 32 characters is `"store denied"`.
- `id` is `sha256:` plus 64 lowercase hex digits. An id that does not fit is `"error"`.
- `probe` takes `byte_len` as an integer. A value below 1 is `"error"`. A value above `MaxBytes` is `"too large"`. A hit inserts the registry row. There is no `Blob-Token` and no `WriteRoles` check. `ProbeMinBytes` is not consulted.
- `put` takes the plaintext as a Lua string, including embedded NUL bytes. `expected_id` is not accepted. An empty string is `"error"`. A string over `MaxBytes` is `"too large"`.
- Success for `probe` and `put` is one table: `id`, `byte_len`, `content_type`, `created`.
- `get` returns the plaintext string and then the content type. `info` returns `id`, `byte_len`, `content_type`, and `created_at`. `info` does not include `created`.
- `usage` returns `store`, `cell`, `files`, `bytes`, and `stored_bytes`. When `BlobCellQuotaQueryRef` is set it also returns `quota_bytes`. It returns `quota` only when that limit is 0 or an exact binary megabyte or gigabyte. A new upload past the limit is `"quota exceeded"`. A healthy duplicate does not consult the quota.
- `mint_upload_token` is present on the same `H.blob` table. It returns a table only when that store's `SignedUploads.Enabled` is true. `opts` may be omitted. Absent `ttl_seconds` uses `DefaultTTLSeconds`. Absent `max_bytes` uses the effective cap, and a larger request is clamped to that cap. Absent `single_use` uses `SingleUse`. Optional `sha256` is 64 lowercase hex with no `sha256:` prefix. Optional `content_type` is a lowercase type with no parameters. The database and the cell come from the bound session, the same way `put` reads them. Success is `token`, `jti`, `path` (the API prefix, `/blob/upload/`, and the token), `method` (`PUT`), `expires_at` (UTC `YYYY-MM-DDTHH:MM:SSZ`), `max_bytes`, and `single_use`. The PUT body is not this call. Disabled is `nil, "signed uploads disabled"`. A TTL outside 30 seconds through `MaxTTLSeconds` is `nil, "invalid ttl"`.
- `fetch` is present on the same table. It returns one table only when that store's `UrlImport.Enabled` is true. `opts` may be omitted. Absent `timeout_seconds` uses `TimeoutSeconds`. Absent `max_bytes` uses the effective cap, and a larger request is clamped down. Optional `headers` rejects `Host`, `Authorization`, `Cookie`, and any `X-Forwarded-*` name. The database and the cell come from the bound session. Success is `id` (`sha256:` plus 64 lowercase hex), `byte_len`, `content_type` (the remote type, normalized), `sniffed_mime`, `final_url`, `redirect_count`, `created`, and `created_at`. Disabled is checked before the URL is read: `nil`, `"url_import_disabled"`, and a detail. The same three-value shape carries `invalid_url`, `ssrf_blocked`, `host_denied`, `too_many_redirects`, `http_error`, `timeout`, `too_large`, `unsupported_media_type`, `quota_exceeded`, and `io_error`. A bad argument shape stays two values, `nil` and `"error"`.
- Failure for the other calls is `nil` and one string: `"store denied"`, `"not found"`, `"database claim missing"`, `"Authenticated parameter mismatch"`, `"signed uploads disabled"`, `"invalid ttl"`, `"conflict"`, `"too large"`, `"insufficient storage"`, `"quota exceeded"`, `"busy"`, `"unavailable"`, or `"error"`. The call does not raise.
- There is no `H.blob.reconcile`. Reconcile is `POST /api/blob/{store}/reconcile`.

```lua
local record, err = H.blob.put("mail", "hello")
if not record then
    H.log.error("blob put failed: %s", err)
else
    local plain, content_type = H.blob.get("mail", record.id)
end
```

## `H.json`

Compact JSON through the same encoder `H.set_result_json`, MCP, and NATS use. Success is one value. Failure is `nil` and an error string. The call does not raise.

```lua
text, err = H.json.encode(value)
value, err = H.json.decode(text)
tbl = H.json.array(tbl)   -- argument optional
H.json.null
```

- `encode` with no argument is `nil, "missing value"`. An unsupported type, a depth past 64, invalid UTF-8, or a tagged array that is not a `1..n` sequence is `nil, "encode failed"`. The highest accepted index is 1000000. A hole in a tagged array becomes JSON `null`.
- A Lua nil and `H.json.null` both encode as `null`. A top-level nil encodes as `null`. An empty tagged array encodes as `[]`. A plain empty table encodes as `{}`.
- `decode` of a non-string or invalid JSON is `nil, "bad json"` or `nil` plus jansson's text. Arrays come back 1-indexed and tagged, so `encode(decode("[]"))` is `"[]"`. JSON `null` is the `H.json.null` sentinel. Query-result rows still use Lua nil for JSON null.
- `array` tags the given table, or a fresh table when the argument is absent or nil, and returns that table. Any other type is `nil, "bad table"`.
- `H.json.null` is one userdata per Lua state. `==` compares it.

```lua
local tags = H.json.encode(H.json.array({}))  -- "[]"
local note = H.json.encode(H.json.null)       -- "null"
```

## `H.str`

Byte and UTF-8 string helpers. Success is one string. Failure is `nil` and an error string.

```lua
H.str.trim(s)
H.str.lower_utf8(s)
H.str.upper_utf8(s)
H.str.fold_accents(s)
H.str.html_escape(s)
H.str.url_encode(s)
H.str.url_decode(s)
```

- A missing value or a non-string is `nil, "bad string"`. An empty string is `""`. Allocation failure is `nil, "out of memory"`.
- `trim`, `lower_utf8`, `upper_utf8`, and `fold_accents` return `nil, "bad utf8"` on invalid UTF-8. `html_escape`, `url_encode`, and `url_decode` accept any byte string.
- `trim` drops leading and trailing Unicode White_Space. Interior whitespace stays.
- Case is Unicode 17 simple case: one code point in, one code point out. It is not locale-sensitive. `I` becomes `i`. `ß` stays `ß`.
- `fold_accents` is that simple lowercase, then canonical decomposition, then combining marks are dropped. Hangul syllables stay intact. `ß`, `æ`, `œ`, `ø`, and `ł` stay themselves. `H.str.fold_accents("Émile François Müller")` is `"emile francois muller"`.
- `html_escape` replaces `& < > " '` with `&amp;`, `&lt;`, `&gt;`, `&quot;`, and `&#39;`. `&` is escaped on its own byte.
- URL encoding is RFC 3986. Unreserved bytes stay. Space is `%20`. `+` stays `+` on decode. A bad `%` sequence is `nil, "bad url"`.

## `H.crypto` and `H.uuid`

Digests, random bytes, Base64, and a random UUID. Success is one string. Failure is `nil` and an error string. An embedded NUL is part of the Lua string.

```lua
H.crypto.sha256_hex(bytes)
H.crypto.hmac_sha256_hex(key, message)
H.crypto.random_hex(n_bytes)
H.crypto.base64_encode(bytes, url_safe)
H.crypto.base64_decode(text, url_safe)
H.uuid.v4()
```

- A missing value or a non-string is `nil, "bad string"`. An empty string is valid. SHA-256 of `""` is the empty digest. HMAC of an empty key or an empty message is valid. Allocation failure is `nil, "out of memory"`.
- `sha256_hex` and `hmac_sha256_hex` return 64 lowercase hex characters. The HMAC key is the first argument. `H.crypto.sha256_hex("abc")` is `ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad`.
- `random_hex` takes a Lua integer from 1 through 4096 and returns `2 * n_bytes` lowercase hex characters. Any other count is `nil, "bad count"`. `RAND_bytes` failure is `nil, "random failed"`.
- Base64: absent or `false` is the standard alphabet with padding. `true` is base64url, and encode omits padding. Decode accepts optional padding on both alphabets and rejects the other alphabet, whitespace, and non-zero unused bits. Those failures are `nil, "bad base64"`. A flag that is not a boolean is `nil, "bad flag"`. `H.crypto.base64_encode("hello")` is `"aGVsbG8="`. `H.crypto.base64_encode("hello", true)` is `"aGVsbG8"`.
- `H.uuid.v4` ignores extra arguments. The result is 36 lowercase hex characters with hyphens, version nibble `4`, and a variant nibble of `8`, `9`, `a`, or `b`.

## `H.time`

UTC epoch seconds and `strftime` formatting. `H.system.now()` and `H.system.now_iso()` remain the "right now" calls. Success is one value. Failure is `nil` and an error string. Bad input is not logged again.

```lua
epoch, err = H.time.parse_iso(text)
text, err = H.time.format_utc(epoch, fmt)
text, err = H.time.format_tz(epoch, tz_name, fmt)
```

- `parse_iso` of a missing value or a non-string is `nil, "bad string"`. An empty string, trailing junk, a second field of 60, a naive `T` time, or an invalid calendar date is `nil, "bad iso"`.
- `YYYY-MM-DD` is 00:00:00 UTC. `YYYY-MM-DD HH:MM:SS` may omit the zone, and a missing zone means UTC. `T` and `t` require `Z`, `z`, `±HH`, `±HHMM`, or `±HH:MM`. One ASCII space only. A fraction is 1–9 digits and is truncated. The result is a Lua integer of UTC seconds. An offset east of UTC is subtracted.
- `format_utc` and `format_tz` take an integral Lua number, so `H.system.now()` works. A numeric string, a fraction, or a value `gmtime_r` rejects is `nil, "bad epoch"`.
- The format is passed to `strftime`. `""` returns `""`. A missing format, an embedded NUL, a format longer than 8192 bytes, a result longer than 4096 bytes, or a `strftime` failure is `nil, "bad format"`. `format_utc` forces `%z %Z` to `+0000 UTC`.
- `format_tz` reads `/usr/share/zoneinfo` and does not change the process `TZ`. A missing name, a non-string, an empty name, or a name that is not a relative path of at most 64 characters from `[A-Za-z0-9/_+-]` is `nil, "bad timezone"`. A well-formed name that is not a regular file under that directory formats as UTC. The offset is the one in effect at that epoch.
- Allocation failure is `nil, "out of memory"`.

```lua
local epoch = H.time.parse_iso("2020-01-15T20:00:00Z")
local local_time = H.time.format_tz(epoch, "America/Vancouver",
    "%Y-%m-%dT%H:%M:%S%z")
-- local_time == "2020-01-15T12:00:00-0800"
-- H.time.parse_iso(local_time) == epoch
```

## What This Document Does Not Cover

- The `H_lua_install_api` C function (lives in `src/scripting/scripting_api.c`).
- Scoreboard data structures (Phase 5).
- DB-backed module loading (Phase 11g/20).
- Bytecode caching (Phase 21).
- Cross-instance messages go through [NATS](/docs/H/core/subsystems/nats/nats.md) (`H.nats`). The scripting subsystem does not store peer state. Durable claims stay with the scoreboard and the database, as documented in [Phase 14](/docs/H/plans/complete/LUA_PLAN_COMPLETE.md).