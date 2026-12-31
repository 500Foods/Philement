# MCP Server Subsystem

This document is a complete guide to configuring, running, and extending
Hydrogen's **Model Context Protocol (MCP) server**. It is written so that
someone who has never used Hydrogen, or Lua, or MCP can read it straight
through and end up with a working MCP tool that queries a database and
returns a computed result.

For the transport/endpoints reference, see
[Endpoints](/docs/H/api/mcp/mcp_endpoints.md). For the implementation plan,
see [MCP_COMPLETE.md](/docs/H/plans/complete/MCP_COMPLETE.md).

## Table of Contents

1. [What Is MCP and Why Does It Matter](#what-is-mcp-and-why-does-it-matter)
2. [How MCP Fits Inside Hydrogen](#how-mcp-fits-inside-hydrogen)
3. [Before You Begin](#before-you-begin)
4. [Enabling MCP](#enabling-mcp)
5. [Configuration Reference](#configuration-reference)
6. [The Listen Surface](#the-listen-surface)
7. [Authentication](#authentication)
8. [Obtaining Your First Bearer Token](#obtaining-your-first-bearer-token)
9. [The MCP Request Flow](#the-mcp-request-flow)
10. [Sessions and Concurrency](#sessions-and-concurrency)
11. [Writing Your First MCP Tool](#writing-your-first-mcp-tool)
12. [Worked Example: Database Query and Calculation](#worked-example-database-query-and-calculation)
13. [Exposing a Tool in the Database](#exposing-a-tool-in-the-database)
14. [The Mcp.Server Protocol Script](#the-mcpserver-protocol-script)
15. [The H.mcp Host API](#the-hmcp-host-api)
16. [Hosted MCP: Letting an External Model Call Hydrogen](#hosted-mcp-letting-an-external-model-call-hydrogen)
17. [Monitoring and Status](#monitoring-and-status)
18. [Testing and Probing](#testing-and-probing)
19. [Troubleshooting](#troubleshooting)

---

## What Is MCP and Why Does It Matter

The **Model Context Protocol (MCP)** is an open standard, created by
Anthropic, that lets AI assistants (Claude, Cursor, custom agents) discover and
invoke tools exposed by a server. The protocol defines how a client:

- Asks a server "what tools do you have?" (`tools/list`)
- Calls one (`tools/call`)
- Asks for data (`resources/list`, `resources/read`)
- Asks for instructions (`prompts/list`, `prompts/get`)

MCP does not dictate *what* a tool does or *what* data it returns. That is the
server's business. Hydrogen's job is to be a correct, secure MCP server and to
let its Lua scripting layer own every tool's business logic — without a C
recompile for each new tool.

## How MCP Fits Inside Hydrogen

Hydrogen is a C server. It already embeds Lua (the [Scripting
subsystem](/docs/H/core/subsystems/scripting/README.md)), speaks JWT and OIDC
for authentication, runs migrations against seven database engines, and has a
battle-tested launch/landing lifecycle.

MCP reuses all of that. The architecture is deliberately split:

| Layer | Written in | Responsibility |
| ------- | ----------- | ---------------- |
| Transport, Bearer validation, JSON-RPC envelope, session table, counters | C | Does **not** know any tool name or MCP method semantics |
| `Mcp.Server` (the protocol script) + every tool script | Lua | Implements `initialize`, `tools/list`, `tools/call`, resources, prompts |
| Your business tools (e.g. `Catalog.Stats`) | Lua | SQL via `H.query`, HTTP via `H.http`, whatever your logic needs |

The C layer validates the transport and authentication, then submits the
**Protocol script** (`Mcp.Server`) as a Scripting job with a JSON-RPC envelope
as its `params`. The Lua Protocol script reads `params.method`, dispatches to the
right handler, and calls `H.mcp.call("Tool.Name", args)` for each tool. The
tool runs in a **child Lua state** on the same worker (see
[The H.mcp Host API](#the-hmcp-host-api)).

---

## Before You Begin

MCP depends on several other parts of Hydrogen:

1. **Running binary.** Build per the [AI Instructions](/docs/H/INSTRUCTIONS.md).
2. **Database with migrations applied.** MCP tools are seeded as rows in the
   `scripts` table. Migrations 1365–1375 (Helium `acuranzo` payload) create the
   `mcp_access` column, the listing QueryRef (#152), the tool-loading QueryRef
   (#153), and the `Mcp.Server` / `Mcp.Echo` / `Mcp.EchoStrict` / `Mcp.Sleep` /
   `Mcp.Info` / `Mcp.Intro` seed scripts.
   [`acuranzo_1365.lua`](
   elements/002-helium/acuranzo/migrations/acuranzo_1365.lua). Migration 1376
   adds the `System.Info` tool used by Grok via hosted MCP (see
   [Hosted MCP: Letting an External Model Call Hydrogen](#hosted-mcp-letting-an-external-model-call-hydrogen)
   and [`CHAT_FINALE.md`](/docs/H/plans/complete/CHAT_FINALE_COMPLETE.md) Phase 7).
3. **Scripting enabled** with `WorkerCount >= 2` (MCP enforces this at launch).
   See [Scripting README](/docs/H/core/subsystems/scripting/README.md).
4. **API / JWT enabled** so you can obtain a Bearer token from
   `POST /api/auth/login`.
5. **A JWT signing key** (`API.JWTSecret` or `PAYLOAD_KEY`).

If any of this is new, review the [Lua Guide](/docs/H/LUA_GUIDE.md) first.

---

## Enabling MCP

MCP is **disabled by default**. Add an `MCP` section to your JSON configuration
file (config letter `T`).

Minimal config:

```json
{
  "API": {
    "Enabled": true,
    "Prefix": "/api",
    "JWTSecret": "your-signing-key"
  },
  "Scripting": {
    "Enabled": true,
    "WorkerCount": 4,
    "Orchestrator": "Orchestrators.Orchestrator",
    "DefaultDatabase": "Acuranzo"
  },
  "MCP": {
    "Enabled": true,
    "Interface": "127.0.0.1",
    "Port": 3100,
    "Path": "/mcp",
    "Protocol": "Mcp.Server"
  }
}
```

When you start Hydrogen, the launch log will show the MCP readiness checks. Look
for lines tagged `[MCP]` indicating whether each gate passed, for example:

```text
[MCP] Go: MCP.Interface set
[MCP] Go: MCP.Port valid
[MCP] Go: MCP.Protocol set
[MCP] Go: Scripting.WorkerCount >= 2
[MCP] Decide: Go For Launch of MCP Subsystem
```

If any gate fails, the subsystem reports "No-Go" and the launch will be blocked
for MCP (but the rest of the server continues). The most common failures are
an empty `Protocol` field or `WorkerCount < 2`.

---

## Configuration Reference

The full set of MCP configuration fields, their defaults, and what each one
controls. All live under the `"MCP"` JSON key.

| Field | Default | Description |
| ------- | --------- | ------------- |
| `Enabled` | `false` | Master kill switch. Must be `true` to start the listener. |
| `Interface` | `"127.0.0.1"` | Bind address. The MCP spec says local servers should not bind `0.0.0.0`; Hydrogen logs an alert if you do. Set explicitly for remote access. |
| `Port` | `3100` | Dedicated listen port (separate from `WebServer.Port`). |
| `Path` | `"/mcp"` | HTTP path prefix. The listener serves `<Path>/healthz`, `<Path>` (JSON-RPC), and `/.well-known/oauth-protected-resource<Path>`. Must start with `/`. |
| `Protocol` | `null` | **Required when enabled.** The `Group.Name` of the Lua protocol script that implements the MCP method dispatch (default `Mcp.Server`). |
| `RequireJWT` | `true` | If `true`, POST and DELETE require a valid Bearer token. Set to `false` only for local testing — an alert is logged. The header is still `Authorization: Bearer`. |
| `AcceptHydrogenJWT` | `true` | Accept Hydrogen's own HS256 user JWTs (from `/api/auth/login`). |
| `AcceptOidcIdP` | `false` | Accept Hydrogen IdP access tokens (RS256). Requires `OIDC.Enabled`. |
| `AcceptOidcRp` | `false` | Accept OIDC RP / Keycloak tokens (RS256). Requires `OIDC_RP.Providers[]`. |
| `Resource` | derived | Canonical resource URI (`aud` claim) for token validation. Defaults to `http://<Interface>:<Port><Path>`. Behind TLS, set this to your public `https://…/mcp` URL. |
| `RequiredScopes` | `[]` | Optional scope strings that an OIDC token must contain. Hydrogen JWTs skip this check. |
| `Database` | `null` | Specific database to load the protocol script from. If unset, uses `Scripting.DefaultDatabase`. |
| `MaxBodyBytes` | `1048576` | JSON-RPC request body size cap (1 MiB). |
| `MaxResultBytes` | `104857600` | Cap on one MCP result before truncation (100 MiB). `Mcp.Server` reads `params._hydrogen.max_result_bytes`. A smaller value lowers the cap. |
| `RequestTimeoutSeconds` | `30` | Per-RPC timeout. The MHD connection stays suspended this long. Many MCP clients time out around 30–60s, so keep this reasonable. |
| `ThreadPoolSize` | `4` | Number of MHD worker threads for the MCP daemon. This is the HTTP thread pool, not "one thread per client." |
| `MaxConnections` | `1000` | Per-pod libmicrohttpd connection limit (1–10000). A connection over the limit is closed, not answered with HTTP 429. Restart required. |
| `MaxConnectionsPerIP` | `1000` | Per-pod limit for one direct TCP peer (1–10000). libmicrohttpd does not read `X-Forwarded-For`. Behind a reverse proxy, every client that arrives through the same proxy address shares this allowance, so keep it at 1000 or more. Restart required. |
| `ConnectionTimeout` | `300` | Seconds of inactivity before libmicrohttpd closes the socket. `0` disables the timeout. The maximum is 3600. Reading or writing resets the timer. A suspended RPC does not time out. This is separate from `ConnectionMaxInFlight` and `ConnectionRatePerMinute`. Restart required. |
| `LimiterSlots` | `32768` | Entries in the per-process caller hash table (128–65536). Restart required. The table is still allocated when `ConnectionMaxInFlight` and `ConnectionRatePerMinute` are both 0. |
| `AllowedOrigins` | `[]` | Exact-match allowlist for a **present** `Origin` header (browser DNS-rebinding mitigation). Empty means only no-`Origin` or same-origin traffic is accepted. Non-browser agents send no `Origin` and are always allowed. |
| `SessionIdleTimeoutSeconds` | `900` | Reaper interval for the session→subject table. Abandoned sessions expire after this many seconds of inactivity. |
| `MaxSessions` | `256` | Hard cap on concurrent session entries. A new `initialize` beyond this is rejected with JSON-RPC error `-32001`. |

`MaxConnectionsPerIP` counts the direct TCP peer. Behind a reverse proxy, keep it at 1000 or more. `WebServer.MaxConnectionsPerIP` uses the same rule ([Connection limits behind a reverse proxy](/docs/H/core/reference/service.md#connection-limits-behind-a-reverse-proxy)).

### Per-process caller table

`LimiterSlots` is one open-addressing hash table per process, guarded by a single mutex. Lookup, eviction, and token updates happen under that lock. The table is fixed at startup and is not shared with other pods.

Each stored caller is 72 bytes plus a 4-byte hash-index cell. When the capacity is a power of two the index adds 8 bytes, so the fixed cost is 80 bytes per slot before the client-id string.

| Capacity | Hash cells | Fixed memory at 80 bytes/slot | With 36-character client strings (37 bytes including NUL) |
| ---: | ---: | ---: | ---: |
| 128 | 256 | 10,240 bytes (10 KiB) | 14,976 bytes (about 14.6 KiB) |
| 4096 | 8192 | 327,680 bytes (320 KiB) | 479,232 bytes (468 KiB) |
| 32768 (default) | 65536 | 2,621,440 bytes (2.5 MiB) | 3,833,856 bytes (about 3.66 MiB) per pod |
| 65536 (maximum) | 131072 | 5,242,880 bytes (5 MiB) | 7,667,712 bytes (about 7.31 MiB) per pod |

A caller with no request in flight leaves after 10 minutes, or longer when the rate-bucket refill takes longer than that. A full table evicts the least recently used caller that has no request in flight. The first pressure warning is `MCP limiter pressure: reason=%s used=%d capacity=%d lru_evictions=%llu suppressed=%llu; consider raising MCP.LimiterSlots`, at most once a minute.

### Environment Variable Substitution

String fields like `Database` and `Resource` support the same `${env.VAR}`
expansion used throughout Hydrogen config. See
[Configuration](/docs/H/core/configuration.md). This is useful for keeping
secrets out of config files.

---

## The Listen Surface

When MCP is enabled, it starts its own MHD daemon on `Interface:Port` — a
fully independent HTTP listener.

### A note on "two ports"

| Port | What lives there | Used by |
|------|------------------|---------|
| `WebServer.Port` | REST API, WebSockets, Swagger, `GET /api/mcp/status` | Browsers, `curl`, operators |
| `MCP.Port` | Streamable HTTP MCP, `/healthz`, PRM | Claude, Cursor, custom agents |

This separation is deliberate — the MCP daemon is a dedicated Streamable HTTP
listener so long-running tools never block the WebServer thread pool, and so MCP's
Bearer/OIDC chain doesn't couple to the WebServer's CORS or API prefix settings.

### Endpoints on MCP.Port

| Method | Path | Auth | Purpose |
| -------- | ------ | ------ | --------- |
| `GET` | `<Path>/healthz` | none | Container/LB liveness probe. Returns `{"status":"ok"}`. |
| `GET` | `/.well-known/oauth-protected-resource` | none | RFC 9728 Protected Resource Metadata. |
| `GET` | `/.well-known/oauth-protected-resource<Path>` | none | Same document (clients try both). |
| `POST` | `<Path>` | Bearer | JSON-RPC 2.0 request. |
| `DELETE` | `<Path>` | Bearer | Terminate a session. |
| `GET` | `<Path>` | Bearer | Returns 405 (no SSE in v1). |

### Endpoints on WebServer.Port

| Method | Path | Auth | Purpose |
|--------|------|------|---------|
| `GET` | `/api/mcp/status` | JWT | Returns enabled flag, listen config, accept flags, and live counters. |

---

## Authentication

MCP uses **Bearer tokens** in the `Authorization` header:

```text
Authorization: Bearer <your-token-here>
```

The validation chain runs in priority order; the first validator that accepts
wins. If all fail, the request is rejected with HTTP 401 and a
`WWW-Authenticate` header pointing to the PRM document.

### The Three Issuers v1 Accepts

1. **Hydrogen JWT** (when `AcceptHydrogenJWT = true`). Default. HS256 tokens from
   `POST /api/auth/login`. Carry `sub`, `roles`, `database` — no `aud` or scopes,
   so the scope check is skipped. This is the test-suite path.
2. **Hydrogen OIDC IdP** (when `AcceptOidcIdP = true`). RS256 against the IdP's
   JWKS. Token `iss` must match `OIDC.Issuer`; if `aud` present it must include
   `MCP.Resource`.
3. **OIDC RP / Keycloak** (when `AcceptOidcRp = true`). RS256 validated against
   each `OIDC_RP.Providers[]` JWKS. `iss` must match a configured provider.

### The `_hydrogen` Parameter Injection

When C accepts a Bearer token, it extracts claims and injects them into the
Lua job's `params._hydrogen`:

```lua
params._hydrogen = {
  sub = "...",           -- subject (user identifier)
  iss = "...",           -- issuer (for OIDC tokens)
  roles = "...",         -- role string (Hydrogen JWT)
  scopes = { ... },      -- array of scopes (OIDC only)
  database = "...",      -- database this token is bound to
  session = { ... },     -- optional; present when the Hydrogen JWT session claim is a JSON object
  session_id = "...",    -- current Mcp-Session-Id
  protocol_version = "...",
  auth_kind = "hydrogen_jwt",  -- or "oidc_idp" / "oidc_rp"
  max_result_bytes = 104857600, -- MCP.MaxResultBytes (100 MiB when unset)
  client_invoke_max_result_bytes = 104857600, -- scoreboard ceiling, already clamped
}
```

`Mcp.Server` truncates when its estimate exceeds the smaller positive of
`max_result_bytes` and `client_invoke_max_result_bytes`. The invoke value is
already clamped to the scoreboard ceiling (100 MiB). A missing or
non-positive field falls back to 100 MiB.

A client **must not** include `_hydrogen` in a request body. C rejects any
client-supplied `_hydrogen` with 401 before it reaches Lua, preventing token
forgery. Inside `H.mcp.call`, the parent's `_hydrogen` is transparently
attached to the tool's params. `H.query`, `H.altquery`, and `H.authquery`
enforce `ClaimParams` from a server-side copy of the Hydrogen JWT session.
Changing `params._hydrogen.session` does not change that check. See
[Lua queries](/docs/H/core/subsystems/scripting/lua_api.md#database-queries).

### Origin Validation

Streamable HTTP is plain HTTP. A malicious web page could call
`fetch("http://localhost:3100/mcp", ...)` with a stolen ambient token. To
mitigate this, MCP checks the `Origin` header **before** JWT parsing:

- If `Origin` is absent (typical for non-browser agents like Claude or `curl`)
  the request is allowed.
- If `Origin` is present, it must exactly match an entry in
  `MCP.AllowedOrigins`. A mismatch is rejected with HTTP 403 before any auth
  work happens.

For local development with no browser clients, the default empty `AllowedOrigins`
array is correct — it only blocks present-but-mismatched origins.

---

## Obtaining Your First Bearer Token

The standard flow is identical to [Conduit Script](/docs/H/api/conduit/script.md):

```bash
# 1. Log in against the WebServer API port
TOKEN=$(curl -sS -X POST "http://127.0.0.1:5000/api/auth/login" \
  -H "Content-Type: application/json" \
  -d '{
       "database": "Acuranzo",
       "login_id": "your-user",
       "password": "your-password",
       "api_key": "your-api-key",
       "tz": "America/Vancouver"
     }' | jq -r '.token')

# 2. Use it against the MCP port
curl -sS -X POST "http://127.0.0.1:3100/mcp" \
  -H "Authorization: Bearer ${TOKEN}" -H "Content-Type: application/json" \
  -H "Mcp-Session-Id: ${SESSION}" \
  -d '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"curl","version":"1.0"}}}' | jq .
```

The `database` field maps to your configured database `Name` (e.g. `Acuranzo`).
The `login_id`, `password`, and `api_key` come from your Hydrogen account. See
[Auth Testing](/docs/H/tests/test_40_auth.md) for fixture credentials.

---

## The MCP Request Flow

A client follows this conversation over plain HTTP POST requests:

### 1. Initialize

The first request must be `initialize`. The server responds with
`Mcp-Session-Id`, protocol version, capabilities, and instructions.

```json
POST /mcp
Authorization: Bearer <token>
{
  "jsonrpc": "2.0", "id": 1, "method": "initialize",
  "params": {
    "protocolVersion": "2025-06-18", "capabilities": {},
    "clientInfo": { "name": "my-client", "version": "1.0" }
  }
}
```

Response (HTTP 200):

```json
{
  "jsonrpc": "2.0",
  "id": 1,
  "result": {
    "protocolVersion": "2025-06-18",
    "capabilities": { "tools": { "listChanged": false } },
    "serverInfo": { "name": "hydrogen", "version": "1.0.0" },
    "instructions": "Hydrogen MCP server. Tools are named Group.Name..."
  }
}
```

The `Mcp-Session-Id` response header identifies your session — send it back on
every subsequent request.

### 2. Initialized Notification (optional)

```json
POST /mcp
Mcp-Session-Id: <id from above>
{ "jsonrpc": "2.0", "method": "notifications/initialized" }
```

Returns HTTP 202, empty body (fire-and-forget).

### 3. List Tools

```json
POST /mcp
Mcp-Session-Id: <id>
{ "jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {} }
```

The server returns the list of available tools (only `mcp_access <> 0` rows),
each with `name`, `description`, `inputSchema`, and optional `annotations`.
Internal scripts (`Mcp.Server`, `Mcp.Helpers`) are hidden.

### 4. Call a Tool

```json
POST /mcp
Mcp-Session-Id: <id>
{
  "jsonrpc": "2.0", "id": 3,
  "method": "tools/call",
  "params": {
    "name": "Mcp.Echo",
    "arguments": { "message": "hello" }
  }
}
```

The Protocol script routes this to the named tool via `H.mcp.call`. The tool
runs, and its return value is shaped into an MCP `CallToolResult`:

```json
{
  "jsonrpc": "2.0",
  "id": 3,
  "result": {
    "content": [{ "type": "text", "text": "echo" }],
    "structuredContent": { "message": "hello" }
  }
}
```

### 5. Ping (keepalive)

```json
{ "jsonrpc": "2.0", "id": 4, "method": "ping", "params": {} }
```

Returns `{"jsonrpc":"2.0","id":4,"result":{}}`. Use to verify a session is alive.

### 6. Terminate

```bash
DELETE /mcp
Mcp-Session-Id: <id>
```

Returns HTTP 204. Reusing the session afterward returns 404, signaling the
client should re-initialize.

---

## Sessions and Concurrency

### Session Lifecycle

Each MCP session is a server-side entry binding a `Mcp-Session-Id` to the
`sub` (subject) of the Bearer token that created it. Rules enforced by the C
session table:

- A request with an **unknown session id** (other than `initialize`) returns
  HTTP 404. This tells the client to re-initialize.
- A request with a **known session but a different `sub`** returns HTTP 401
  (session hijack protection). The session is destroyed.
- `DELETE` with a valid session returns 204 and removes it.
- Idle sessions are reaped after `SessionIdleTimeoutSeconds` (default 900).
- More than `MaxSessions` concurrent sessions is rejected with JSON-RPC
  `-32001`.

### Concurrency Model

MCP Streamable HTTP is **not** a long-lived socket. Each JSON-RPC message is a
separate HTTP POST. The Protocol script routes `method` to built-in handlers and
delegates each tool to `H.mcp.call`. C validates transport + Bearer on the MHD
thread, then submits the Protocol script as a Scripting job (enqueue only) and
suspends the MHD connection. A Scripting worker runs `Mcp.Server` in a fresh Lua
state; on completion the connection is resumed and the JSON-RPC body is written.

**Critical constraint:** `H.mcp.call` is inline — it loads and runs a tool in a
child Lua state on the same worker, never a separate queued job. This prevents
deadlock when two concurrent `tools/call` requests hit `WorkerCount = 2` (both
workers busy waiting = starve). For explicit fan-out, use `H.mcp.call_async` +
`H.wait`, but never wait on more in-flight MCP jobs than `WorkerCount - 1`.
Both behaviors are tested by the overlapping-Echo case in
[Test 47](/docs/H/tests/test_47_mcp.md).

---

## Writing Your First MCP Tool

An MCP tool in Hydrogen is a Lua script stored in the `scripts` table with
`mcp_access = 1`. It is **not** required to also have `invokable = 1` — the
two allowlists are independent. A script can be REST-only, MCP-only, both, or
neither.

### What a Tool Script Looks Like

When C dispatches `tools/call`, it submits the tool script as a Scripting job
with `params` containing the client's `arguments` plus the server-injected
`_hydrogen`:

```lua
-- params.arguments comes from the MCP client
-- params._hydrogen is injected by C (subject, database, etc.)

local args = params.arguments or {}
local msg = args.message or "no message"
local reply = "Echo: " .. msg

H.set_result_json({
  content = { { type = "text", text = reply } },
  structuredContent = { echoed = msg },
})
return 0
```

That's the complete script. Here's what makes it work:

- `params` is the global table C injects. For a tool, `params.arguments` holds
  the client's `arguments` object from `tools/call`, and `params._hydrogen`
  holds the claims.
- `H.set_result_json(table)` signals the result back to the Protocol script,
  which calls `H.mcp.call` to capture and return it.
- Return `0` for success; non-zero values are logged but don't change the
  HTTP/JSON-RPC outcome.

### Content Blocks and Errors

MCP tools return "content blocks" — an array of `{ type, ... }` objects. The
simplest is `{ type = "text", text = "..." }`. You can also return
`structuredContent`. The [Protocol Script](#the-mcpserver-protocol-script) shapes
the final `CallToolResult` envelope, so tool scripts focus on data. If a tool
can fail on bad arguments, return an error-shaped result instead of crashing:

```lua
H.set_result_json({
  isError = true,
  content = { { type = "text", text = "missing required parameter 'message'" } },
})
return 0
```

This produces an MCP result with `isError = true`, which the client interprets
as "ask the agent to try different arguments" — not as a protocol or transport
failure.

### How C Loads and Runs Your Tool

1. The Protocol script calls `H.mcp.call("MyGroup.MyTool", args)`.
2. C re-checks `mcp_access` via QueryRef #153 (returns only rows where
   `mcp_access <> 0`).
3. C loads the tool script's `code` from the database, creates a **child
   `lua_State`** (fresh, sandboxed, same as any Scripting job), and runs it.
4. The tool calls `H.set_result_json(...)`, which C captures via a registry key.
5. `H.mcp.call` returns the captured value to the Protocol script, which wraps
   it into the final JSON-RPC response.

Tool scripts can use any `H.*` function: `H.query` for database access,
`H.http` for outbound calls, `H.llm` for model calls, `H.mail` for email,
`H.log` for logging, and `H.sleep` / `H.shutdown_requested` for cooperative
shutdown. See the [Host API reference](/docs/H/core/subsystems/scripting/lua_api.md).

---

## Worked Example: Database Query and Calculation

This section walks through a complete MCP tool: given a date and optional limit,
it queries the database for events on that date, computes a simple moving
average, and returns both raw rows and the calculated result.

> Assumes a table `metrics_readings` with columns `id`, `sensor_name`,
> `metric_name`, `value` (FLOAT), `ts` (timestamp). Replace with your own table.

### The SQL QueryRef

Register the SQL as a QueryRef so the tool can call it by reference:

```sql
INSERT INTO queries (query_ref, query_status_a27, query_type_a28,
                     query_dialect_a30, query_queue_a58, query_timeout,
                     name, code)
VALUES (200, 1, 'SELECT', 'postgres', 4, 30,
        'Get Metrics By Date',
        'SELECT sensor_name, metric_name, value, ts
           FROM metrics_readings
          WHERE DATE(ts) = :day
          ORDER BY ts DESC
          LIMIT :limit');
```

QueryRefs and Lua referencing are documented in
[Conduit API](/docs/H/core/subsystems/conduit/conduit_api.md). The `:day` and
`:limit` are named parameters — Lua passes them as a table.

### The Tool Script

The tool (`Metrics.Average`):

```lua
local args = params.arguments or {}
local day = args.day
local limit = args.limit or 100
local window = args.window or 5

-- Validate required input
if not day or day == "" then
  H.set_result_json({
    isError = true,
    content = { { type = "text", text =
      "missing required parameter 'day' (expected YYYY-MM-DD)" } },
  })
  return 0
end

-- Query the database via QueryRef
local db_result, db_err = H.wait(H.query(
  "Get Metrics By Date",
  { day = day, limit = limit },
  { timeout = 20 }
))

if db_err then
  H.set_result_json({
    isError = true,
    content = { { type = "text", text =
      "database query failed: " .. db_err } },
  })
  return 0
end

local rows = db_result.rows or {}

-- Empty result is not an error
if #rows == 0 then
  H.set_result_json({
    content = { { type = "text", text =
      "No metrics found for " .. day } },
    structuredContent = {
      day = day, count = 0, average = nil, moving_average = {},
    },
  })
  return 0
end

-- Moving average (reverse from DESC to chronological)
local values = {}
for i = #rows, 1, -1 do
  local v = rows[i].value
  if type(v) == "number" then
    values[#values + 1] = v
  end
end

local moving_avg = {}
local running_sum = 0
local count_in_window = 0

for i, v in ipairs(values) do
  running_sum = running_sum + v
  count_in_window = count_in_window + 1
  if count_in_window > window then
    running_sum = running_sum - values[i - window]
    count_in_window = window
  end
  moving_avg[i] = {
    index = i, value = v,
    moving_average = running_sum / count_in_window,
  }
end

-- Overall average + result
local total = 0
for _, v in ipairs(values) do total = total + v end
local overall_avg = total / #values

H.set_result_json({
  content = {
    { type = "text", text =
      string.format("Analyzed %d metric reading(s) for %s. Overall average: %.4f. Window %d.",
        #values, day, overall_avg, window) }
  },
  structuredContent = {
    day = day, count = #values, overall_average = overall_avg,
    window_size = window, moving_average = moving_avg, raw_rows = rows,
  },
})
return 0
```

### The Migration That Seeds It

```sql
INSERT INTO scripts (group_name, script_name, script_type, status, code,
                     summary, invokable, mcp_access, mcp_schema, mcp_annotations)
VALUES (
  'Metrics', 'Average', 1, 1,
  <your Lua source here>,
  'Query metrics by date and compute a moving average',
  0,  -- invokable: NOT required for MCP
  1,  -- mcp_access: this is the gate
  '{"inputSchema":{"type":"object",
    "properties":{"day":{"type":"string","description":"ISO date YYYY-MM-DD"},
                   "limit":{"type":"integer","default":100,"description":"max rows"},
                   "window":{"type":"integer","default":5,"description":"moving-average window"}},
    "required":["day"]}}',
  '{"title":"Metrics Average","readOnlyHint":true,"idempotentHint":true}'
);
```

### Calling the Tool from a Client

```bash
curl -sS -X POST "http://127.0.0.1:3100/mcp" \
  -H "Authorization: Bearer ${TOKEN}" -H "Content-Type: application/json" \
  -H "Mcp-Session-Id: ${SESSION}" \
  -d '{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"Metrics.Average","arguments":{"day":"2026-08-27","limit":50,"window":3}}}' | jq .
```

If the `metrics_readings` table has data, the agent receives:

```json
{"jsonrpc":"2.0","id":10,"result":{
  "content":[{"type":"text","text":"Analyzed 42 metric reading(s) for 2026-08-27. Overall average: 12.3456. Window 3."}],
  "structuredContent":{"day":"2026-08-27","count":42,"overall_average":12.3456,
    "window_size":3,"moving_average":[...],"raw_rows":[...]}}
}
```

This example demonstrates: tool argument reception, input validation and
tool-level errors (`isError`), `H.query` with named params + timeout, graceful
empty results, computing a moving average in pure Lua, returning text + structured
data, and how `mcp_schema` drives `inputSchema`.

---

## Exposing a Tool in the Database

Every MCP tool is a row in the `scripts` table. Relevant columns:

| Column | Purpose | MCP-relevant value |
| -------- | --------- | --------------- |
| `group_name` | First part of `Group.Name` | e.g. `Metrics` |
| `script_name` | Second part | e.g. `Average` |
| `code` | The Lua source | Full tool script |
| `invokable` | REST allowlist | 0 = not REST-callable |
| `mcp_access` | MCP allowlist | 1 = MCP-callable (must be set!) |
| `mcp_schema` | Tool schema JSON | `{"inputSchema":{...},"outputSchema":{...}}` |
| `mcp_annotations` | Tool behavior hints | `{"readOnlyHint":true,"idempotentHint":true}` |
| `summary` | Short description | Shown as `description` in `tools/list` |

### Key Differences from REST Scripts

- `invokable` gates REST, not MCP. A tool can be MCP-only.
- `mcp_access` defaults to `0` (off) — enforced at the QueryRef level.
- Internal scripts (`Mcp.Server`, `Mcp.Helpers`) are always excluded from
  `tools/list` even with `mcp_access = 1`.

`mcp_schema` (JSON) stores `inputSchema` + optional `outputSchema`. If `NULL`,
falls back to `{"type":"object"}`. `mcp_annotations` carries hints like
`readOnlyHint`, `destructiveHint`, `idempotentHint`, `openWorldHint`. Both
columns are seeded by Helium migrations alongside the tool's Lua code.

---

## The Mcp.Server Protocol Script

`Mcp.Server` is the Lua script implementing MCP JSON-RPC dispatch. It's the
`Protocol` value you set in config. C loads it fresh for each MCP request via
the Scripting worker pool and passes a JSON-RPC envelope as `params`:

```lua
params = {
  jsonrpc = "2.0",
  id = 1,            -- a number or string; absent for notifications
  method = "tools/list",
  params = { ... },  -- the MCP params object (or nil)
  _hydrogen = { ... },
}
```

The Protocol script routes `method` to built-in handlers (`initialize`, `ping`,
`tools/list`, `tools/call`) and delegates each tool to `H.mcp.call`. It is
responsible for:

- Negotiating the protocol version in `initialize`.
- Shaping `tools/list` responses from `H.mcp.list` rows.
- Wrapping tool results into `CallToolResult` content blocks.
- Truncating results that exceed the smaller of `params._hydrogen.max_result_bytes` and `params._hydrogen.client_invoke_max_result_bytes`, and setting `isError`.
- Returning JSON-RPC `-32601 Method not found` for unknown methods.
- Ignoring `notifications/*` (fire-and-forget).

The seeded `Mcp.Server` source lives in
[`acuranzo_1369.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1369.lua)
(Phase 10) and was extended in
[`acuranzo_1373.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1373.lua)
(Phase 15) with resource and prompt support.
[`acuranzo_1532.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1532.lua)
reads the result caps from `params._hydrogen`. You rarely need to modify it.

### Custom Protocol Scripts

You can point `MCP.Protocol` at any `Group.Name` script that implements the
dispatch — read `params.method`, build a JSON-RPC response, return via
`H.set_result_json`. C does not switch on method names; it submits whatever
`Protocol` you configure.

---

## The H.mcp Host API

The `H.mcp` table exposes three C-side functions. Content-block helpers and
error-shaping logic live in pure Lua inside `Mcp.Helpers` (seeded, hidden).

### H.mcp.list

```lua
rows, next_cursor = H.mcp.list(cursor?, page_size?)
```

Returns the `mcp_access <> 0` scripts for `Mcp.Server` to shape into
`tools/list`. Each row:

```lua
{
  name = "Metrics.Average",   -- "Group.Name"
  group = "Metrics", script = "Average",
  summary = "Query metrics by date...",
  schema = { inputSchema = {...}, outputSchema = {...} },   -- nil if NULL
  annotations = { readOnlyHint = true, ... },               -- nil if NULL
}
```

`cursor` is 1-based (or `nextCursor` from a prior call); `page_size` clamped
1–500; `next_cursor` is `nil` when no more pages.

### H.mcp.call

```lua
result, err = H.mcp.call("Group.Name", args?)
```

Synchronously loads (QueryRef #153) and runs a tool in a **child Lua state on
the same worker**. Returns the tool's `H.set_result_json` table, or
`nil, "not found"` / `nil, "reserved _hydrogen"`. Re-checks `mcp_access`, injects
`params._hydrogen`, rejects client-supplied `_hydrogen`, and blocks the worker
until return (prevents deadlock — see [Sessions and Concurrency](#sessions-and-concurrency)).

### H.mcp.call_async

```lua
handle = H.mcp.call_async("Group.Name", args?)
result, err = H.wait(handle)
```

Same access check and param injection as `H.mcp.call`, but **queues** a
scoreboard job instead of running inline. Use for deliberate fan-out (e.g.
calling three independent tools and waiting once). Never `H.wait` on more
in-flight async MCP jobs than `WorkerCount - 1`.

---

Same access check and param injection as `H.mcp.call`, but **queues** a
scoreboard job instead of running inline. Use this for deliberate fan-out (e.g.
calling three independent tools and waiting once).

Never `H.wait` on more in-flight async MCP jobs than `WorkerCount - 1`, or the
Protocol script will be starved and requests will time out.

---

## Hosted MCP: Letting an External Model Call Hydrogen

MCP works both directions. The previous sections describe Hydrogen as an
**MCP server** that other clients call. In the **hosted** path, an
external model (e.g. Grok / xAI) is the client and calls Hydrogen's
public MCP URL as a **tool provider**. This is the path used by 500
Courses chat in
[`CHAT_FINALE.md`](/docs/H/plans/complete/CHAT_FINALE_COMPLETE.md) (Phases 7–8).

### The shape

When `chat_request_build_responses` runs for a `use_responses_api`
engine (xAI / OpenAI), and the engine has a configured MCP Resource,
Hydrogen appends a single `tools` entry to the **provider body** before
sending it:

```json
{
  "type": "mcp",
  "server_url": "https://<public>/mcp",
  "server_label": "hydrogen",
  "authorization": "Bearer <minted JWT>",
  "allowed_tools": ["System.Info"]
}
```

The client never sees this. Client chat JSON has no `tools` field; MCP is
injected at the provider-body layer only. `authorization` must carry the
`Bearer` prefix (xAI Remote MCP rejects the raw JWT). `allowed_tools`
is locked to `["System.Info"]` and **never empty** — empty means "every
`mcp_access=1` tool Hydrogen ever grows", and per-tool MCP authorization
does not exist today.

### The minted JWT

The `Bearer <jwt>` is **not** the chat user's account JWT. It is a
**short-lived, narrowly-scoped token** minted by
`mcp_mint_resource_token(cfg, sub, database, roles, ttl, cid)`:

- `aud = mcp_auth_resource(cfg)` — the canonical MCP Resource URL, so
  the token passes the `mcp_try_hydrogen` `aud` gate (Phase 0 fix).
- `iss = "hydrogen-auth"`
- `sub` / `database` / minimal `roles` from the chat user.
- `jti` (16 random bytes, base64url) for traceability.
- Default TTL **900 seconds (15 minutes)**.
- `correlation_id` is the Phase 0 UUID v4 that threads chat → mint →
  MCP logs.

The minting primitive does not predate Phase 8; it was built from scratch
because no service-token mechanism existed. The minted token is
**treated as already leaked to xAI** on departure (xAI may log/persist
request bodies; no revocation exists). Short TTL + a minimal `aud` /
`roles` that the chat / REST endpoints **reject on purpose** are the
only controls.

### Two JWT policies

| Endpoint | Policy |
| --- | --- |
| Chat (`POST /api/conduit/auth_chat`, `auth_chats`, WS `chat`) | `aud = "hydrogen-chat"`, `roles` includes `"chat"`. The minted MCP-Resource token is rejected (403). |
| MCP (`POST /mcp`) | Bearer accepted when `AcceptHydrogenJWT = true`. For Hydrogen JWTs, `aud` must equal `mcp_auth_resource(cfg)` (after Phase 0 `mcp_try_hydrogen` fix). For OIDC IdP tokens, `aud` must include `MCP.Resource`. |

The chat and MCP tokens are intentionally **not interchangeable**.
Scoping that lives on the chat side (audience / role check on every
authenticated endpoint) and a different audience on the MCP side
(`mcp_auth_resource(cfg)`) means a leaked MCP token cannot be replayed
against chat, and a leaked chat token cannot be replayed against MCP.

### Mcp-Session-Id is not required for the Grok path

xAI does not guarantee session affinity on `Mcp-Session-Id` (sticky
ingress is a hope, not a dependency). Hydrogen already creates a session
on demand when the header is absent (`mcp_http.c:221-226`), so the
Grok path is **stateless**: every request carries the minted JWT, the
session is created on demand if needed, and replica skew is harmless.

Implications for deployment:

- `replicas: N` is fine. There is no shared session store needed for the
  chat → MCP path. (See [DEPLOYMENT.md](/docs/H/DEPLOYMENT.md) and
  [`CHAT_FINALE.md`](/docs/H/plans/complete/CHAT_FINALE_COMPLETE.md) Phase 10.)
- Clients that **do** pin a session (Cursor, persistent local agents)
  still benefit from session affinity; that is unchanged.
- A↔B sharing assumption (chat pod A, MCP pod B): both must share
  signing keys, have aligned clocks, and use the same `sub` /
  `database` claim space. Recorded as a Phase 0 lock.

### Fail-closed on the Resource URL

`mcp_mcp_resource_url_is_reachable` rejects **loopback** and **RFC 1918**
(non-routable / ClusterIP / internal DNS) before the mint is attempted.
A loopback "Grok called MCP" smoke test would otherwise lie — Grok
cannot actually reach `127.0.0.1` or `10.x.y.z`. The check runs on every
chat request that would inject hosted MCP; failure is logged with the
correlation id and the request falls back to non-MCP behavior (the
provider still answers, just without tool calls).

### What the model sees

The first MCP tool shipped via hosted MCP is `System.Info` (Phase 7).
The tool takes no arguments and returns the authenticated
`GET /api/system/info` JSON via `H.system.info()` (Phase 6) — the same
C collectors that serve the REST endpoint. **Phase 7's hard safety
bar** applies: MCP-exposed scripts may not call `H.http.get` /
`H.query` / `H.altquery` at all. `System.Info` complies by construction
(no arguments, internal collectors only).

Future hosted-MCP tools (parked in Phase 10) must pass a dedicated
security review before being enabled on a chat engine.

---

## Monitoring and Status

### GET /api/mcp/status (WebServer port, JWT required)

Returns the live configuration and runtime counters:

```json
{
  "success": true,
  "enabled": true, "initialized": true,
  "listen": { "interface": "127.0.0.1", "port": 3100, "path": "/mcp" },
  "protocol": "Mcp.Server",
  "accept_hydrogen_jwt": true, "accept_oidc_idp": false, "accept_oidc_rp": false,
  "resource": "http://127.0.0.1:3100/mcp",
  "thread_count": 2, "thread_pool_size": 4,
  "counters": {
    "sessions_active": 3, "sessions_total": 47, "sessions_expired": 12,
    "rpc_received": 156, "rpc_succeeded": 142, "rpc_failed": 14,
    "rpc_in_flight": 0, "auth_rejected": 5,
    "auth_rejected_reasons": { "missing": 1, "malformed": 2, "hydrogen_jwt": 1,
      "oidc_idp": 0, "oidc_rp": 0, "aud": 0, "scope": 1 },
    "origin_rejected": 0, "dispatch_timeouts": 1,
    "bytes_in": 34210, "bytes_out": 18432, "last_rpc_at": 1773169400
  }
}
```

This works even when MCP is disabled (`enabled: false`, counters zeroed) so
monitoring dashboards don't break during config changes.

### /api/system/info

The `services.mcp` block mirrors a subset of these fields for service discovery.

### Prometheus

MCP counters are exported with the `hydrogen_mcp_` prefix:
`hydrogen_mcp_sessions_active`, `hydrogen_mcp_sessions_total`,
`hydrogen_mcp_rpc_succeeded`, `hydrogen_mcp_rpc_failed`,
`hydrogen_mcp_auth_rejected`, `hydrogen_mcp_origin_rejected`,
`hydrogen_mcp_dispatch_timeouts`. See
[system_info](/docs/H/core/system_info.md).

### Log Lines

All MCP log lines are tagged `[MCP]`. Watch startup readiness, bind failures,
auth rejections, and dispatch timeouts. Enable debug-level logging to see
per-request envelope details (but never full tokens — MCP does not log
`Authorization` header contents).

`MCP limiter initialized: slots=%d` is logged when the caller table is allocated. `MCP limiter pressure: reason=%s used=%d capacity=%d lru_evictions=%llu suppressed=%llu; consider raising MCP.LimiterSlots` is logged at most once a minute. Neither line includes a user id, client id, or token.

---

## Testing and Probing

### Manual Probing with mcp_probe.sh

The [`extras/mcp_probe.sh`](
elements/001-hydrogen/hydrogen/extras/mcp_probe.sh) script is a thin
`curl + jq` wrapper that walks the full flow: PRM discovery, unauthenticated
401 (with `WWW-Authenticate`), `initialize`, `tools/list`, `resources/list`,
`prompts/list`, and `tools/call`. It can log in for you via `--login`.

```bash
# With a pre-existing JWT:
extras/mcp_probe.sh \
  --url http://127.0.0.1:3100/mcp \
  --jwt "${TOKEN}" \
  --call Mcp.Echo '{"message":"probe"}'

# With automated login against the WebServer API:
extras/mcp_probe.sh \
  --url http://127.0.0.1:3100/mcp \
  --login http://127.0.0.1:5000 \
  --user "${HYDROGEN_DEMO_USER_NAME}" \
  --pass "${HYDROGEN_DEMO_USER_PASS}" \
  --api-key "${HYDROGEN_DEMO_API_KEY}" \
  --call Metrics.Average '{"day":"2026-08-27"}'
```

### Automated Test (Test 47)

The full blackbox coverage is [Test 47](/docs/H/tests/test_47_mcp.md). It runs
across all seven database engines in parallel on WebServer ports
`15470`–`15476` and MCP ports `15480`–`15486`, plus a disabled-config variant
that confirms MCP does **not** bind when `Enabled = false`.

The test validates: disabled-MCP does not bind; healthz 200; PRM 200; missing
Bearer 401; mismatched Origin 403; `GET <Path>` 405; `initialize` returns
`serverInfo` + `Mcp-Session-Id`; `notifications/initialized` 202; `tools/list`
includes `Mcp.Echo`/`Mcp.EchoStrict` and omits internals; Echo succeeds;
EchoStrict bad args → `isError`; unknown tool → `isError`; client `_hydrogen`
rejected (401); unknown session 404; session hijack 401; two overlapping Echo
with `WorkerCount=2` both succeed; `Mcp.Sleep` exceeds timeout → `-32603`;
`notifications/cancelled` 202; `DELETE` 204, reuse 404; resources/prompts
list/read work.

Test fixtures live in `tests/configs/hydrogen_test_47_mcp_*.json`. The SQLite
variant uses an isolated copy of `hydrodemo.sqlite` (under diagnostics) so the
suite does not mutate the shared fixture.

### Unit Tests

Unity tests cover config loading, launch readiness, auth chain, JSON-RPC
envelope parsing, session binding and reaping, Origin validation, the MHD
suspend/resume seam, counters, and the inline `H.mcp.call` path. See
[TESTING_UNITY.md](/docs/H/tests/TESTING_UNITY.md) for the test conventions and
[mock usage](/elements/001-hydrogen/hydrogen/tests/unity/mocks/README.md).

---

## Troubleshooting

### MCP port answers but returns 401

You hit the MCP daemon without a valid Bearer. Run `mcp_probe.sh --login` to
walk the login + initialize flow, or grab a token manually:

```bash
TOKEN=$(curl -sS -X POST "http://127.0.0.1:5000/api/auth/login" \
  -H "Content-Type: application/json" \
  -d '{"database":"Acuranzo","login_id":"...","password":"...","api_key":"...","tz":"America/Vancouver"}' | jq -r '.token')
```

### `initialize` returns 404

The Protocol script could not be loaded. Check: `MCP.Protocol` is a valid
`Group.Name`; the `scripts` table has a row for it with `mcp_access <> 0`;
migrations 1365–1375 are applied; `Scripting.Enabled` is `true` and
`Scripting.DefaultDatabase` resolves to the right database.

### Two concurrent tools deadlocked

Verify `Scripting.WorkerCount >= 2`. With `WorkerCount = 2`, two long-running
tools will starve a third concurrent request. Increase `WorkerCount` or shorten
`RequestTimeoutSeconds`.

### 403 on tools/list

A browser/proxy sent an `Origin` not in `MCP.AllowedOrigins`. Add it to the
allowlist, or strip the header (`curl -H 'Origin:'`).

### `tools/list` does not show my tool

The `scripts` row must have non-zero `mcp_access` (the `invokable` column is
REST-only). Also ensure the name isn't `Mcp.Server` or `Mcp.Helpers` (hidden).

### Token has no `aud` and is rejected

Hydrogen user JWTs lack `aud` by design — MCP accepts them when
`AcceptHydrogenJWT = true`. For OIDC tokens rejected on `aud` mismatch, set
`MCP.Resource` to match the issuer's `aud` value.

### Healthz returns 200 but status shows `enabled: false`

You're hitting an instance where MCP wasn't enabled. Restart with the correct
JSON file — healthz only runs when MCP is enabled, so a 200 means it's up.

### Debug: full JSON-RPC exchange

Use `mcp_probe.sh --jwt` (no `--login`) and pipe each `curl` through `jq`. The
test helpers in `tests/lib/mcp_helpers.sh` also print full request/response
headers and bodies.

### Grok's MCP calls are not landing

The hosted-MCP path is gated on three things:

1. `use_responses_api = true` on the chat engine (xAI / OpenAI).
2. `MCP.Resource` is configured and not loopback / RFC1918 — `mcp_mcp_resource_url_is_reachable`
   rejects internal addresses because Grok cannot reach them.
3. The minted JWT is accepted by `mcp_try_hydrogen` — i.e. its `aud` claim
   matches `mcp_auth_resource(cfg)`. Phase 0 added the aud check; legacy
   integer-`aud` tokens are still accepted (the gate is a no-op when either
   side is empty). The mint primitive writes `aud` as a string.

Look for `[MCP] hosted_mcp … cid=<uuid>` log lines. A missing inject log line
means the chat engine did not pass gate 1 or 2. A `mint_resource_token
returned NULL` log line means the mint failed (NULL cfg / empty sub / empty
database / empty Resource) — fix config and re-run.

### Chat JWT rejected after Phase 8

If the same Hydrogen JWT that worked for chat before Phase 8 now returns 403
with `JWT not authorized for chat`, the mint primitive is fine — the chat JWT
simply lacks `aud = "hydrogen-chat"` and the `chat` role. Re-mint or
re-issue the chat JWT with both claims. The MCP-Resource minted token is
explicitly rejected here; that is correct, not a regression.
