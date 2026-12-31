# MCP Endpoints

MCP has two HTTP surfaces. Architecture: [mcp.md](/docs/H/core/subsystems/mcp/mcp.md).

| Surface | Port | Auth | Purpose |
| --- | --- | --- | --- |
| MCP daemon | `MCP.Port` (default 3100) | Bearer on POST/DELETE | Streamable HTTP JSON-RPC |
| WebServer API | `WebServer.Port` | JWT | Operator status only |

## MCP daemon (`MCP.Interface`:`MCP.Port`)

Default bind `127.0.0.1:3100`. Path default `/mcp`.

### Unauthenticated

| Method | Path | Response |
| --- | --- | --- |
| `GET` | `<Path>/healthz` | **200** `{"status":"ok"}` while the listener is up. No JWT, no Origin check, no JSON-RPC |
| `GET` | `/.well-known/oauth-protected-resource` | **200** RFC 9728 PRM JSON |
| `GET` | `/.well-known/oauth-protected-resource<Path>` | Same document (clients try both) |

Healthz is for container/load-balancer probes. Do not use it as a substitute for `/api/mcp/status`.

### PRM (RFC 9728)

```json
{
  "resource": "http://127.0.0.1:3100/mcp",
  "authorization_servers": [],
  "bearer_methods_supported": ["header"],
  "resource_signing_alg_values_supported": ["HS256"]
}
```

`authorization_servers` is filled at launch from `OIDC.Issuer` when `AcceptOidcIdP` and from each `OIDC_RP.Providers[].Issuer` when `AcceptOidcRp`. Hydrogen user-JWT has no AS URL — paste a login JWT as Bearer.

`resource` is `MCP.Resource` when set; otherwise derived from bind host/port/path. Behind a TLS terminator set `MCP.Resource` to the public `https://…/mcp` URL (same rule as `OIDC.Issuer`).

### Authenticated JSON-RPC

```text
POST <Path>
Authorization: Bearer <token>
Content-Type: application/json
Mcp-Session-Id: <id after initialize>
MCP-Protocol-Version: 2025-03-26
```

```bash
curl -sS -X POST "http://127.0.0.1:3100/mcp" \
  -H "Authorization: Bearer ${TOKEN}" \
  -H "Content-Type: application/json" \
  -d '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"curl","version":"1"}}}'
```

| Condition | HTTP | Body |
| --- | --- | --- |
| Missing/bad Bearer | 401 | `WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="<PRM URL>"` |
| Present mismatched `Origin` | 403 | before JWT |
| Body too large / invalid JSON | 400 | JSON-RPC `-32700` if possible |
| Batch array | 400 | JSON-RPC `-32600` |
| Unknown / expired session (non-initialize) | 404 | spec reinit signal |
| Session `sub` hijack | 401 | |
| Protocol script missing / no `mcp_access` | 404 | existence-hiding |
| Lua success or protocol `error` object | 200 | Lua JSON-RPC as-is |
| Lua crash / timeout | 200 | JSON-RPC `-32603` |
| Notification (`id` absent) | 202 | empty |
| `rpc_in_flight` would exceed `WorkerCount` | 200, or 429 when `OverloadStatus` is 429 | JSON-RPC `-32000` at 200. At 429: `{"error":"rate_limited","reason":"overloaded","retry_after":1}` and `Retry-After: 1` |
| `MaxSessions` exceeded on initialize | 200 | JSON-RPC `-32001` |
| GET on `Path` | 405 | no SSE in v1 |
| Other methods on `Path` except DELETE | 405 | |
| Non-Path URL (except healthz / PRM) | 404 | |

Tool execution failures are **HTTP 200** with `result.isError = true`. JSON-RPC `error` is reserved for envelope/dispatch failures.

### Session

- `initialize` creates `Mcp-Session-Id` and binds it to Bearer `sub`.
- Later POSTs must send that header. Unknown id → **404**.
- A different `sub` with the same session id → **401**.
- `DELETE <Path>` with a valid `Mcp-Session-Id` → **204**, then reuse → **404**.
- Idle entries expire after `SessionIdleTimeoutSeconds`.

### Origin

A **present** `Origin` must match `MCP.AllowedOrigins` exactly. No `Origin` (typical non-browser agent) is allowed. Empty allowlist means only no-`Origin` / same-origin traffic.

### Lua contract

C does not switch on MCP method. It validates the JSON-RPC envelope and submits `MCP.Protocol` with:

```lua
{
  jsonrpc = "2.0",
  id = 1,
  method = "tools/list",
  params = { ... },
  _hydrogen = {
    sub = "...",
    iss = "...",
    roles = "...",
    scopes = { ... },
    database = "...",
    session_id = "...",
    protocol_version = "2025-03-26",
    auth_kind = "hydrogen_jwt",
  },
}
```

`MCP-Protocol-Version` defaults to `2025-03-26` if absent. Lua `initialize` negotiates. Client-supplied `_hydrogen` is rejected.

## Optional MCP behaviour

Each key defaults off. A deployment that omits it is unchanged. The inventory is in [configuration.md](/docs/H/core/configuration.md).

### Stateless sessions

`StatelessSessions` defaults to false, and `Mcp-Session-Id` works as above. When true, POST does not look up a session. A notification is still HTTP 202. `DELETE` is HTTP 204 and does not require a session id. Unknown-session 404 does not apply.

### Discovery

`MetadataUrl`, when set, is the absolute URL placed in `resource_metadata`. It must start with `http://` or `https://` and contain no whitespace. `MetadataPath`, when set, is an extra path on the MCP listener that serves the same PRM document. It must start with `/`.

`ScopesSupported` is the PRM `scopes_supported` array. An empty list uses `RequiredScopes` when that list is set. An empty result omits the field. `ChallengeScopes` is the `scope` parameter on the 401 `WWW-Authenticate` challenge. An empty list omits `scope`. Entries must be non-empty and contain no whitespace. At most 16.

### CORS

`CorsEnabled` defaults to false. RPC responses then carry no `Access-Control-Allow-Origin`. When true, `OPTIONS` on the MCP path is HTTP 204 and allows `POST`, `GET`, `DELETE`, and `OPTIONS`. Allowed request headers are `authorization`, `content-type`, `accept`, `mcp-session-id`, and `mcp-protocol-version`. Exposed response headers are `www-authenticate`, `mcp-session-id`, and `retry-after`. `CorsAllowedOrigins` is `*` or an `https` origin. A request `Origin` still has to match `AllowedOrigins` when that header is present. That check is separate from CORS.

### Binding, first use, and limits

`OidcAccountQueryRef` 0 uses the built-in identity lookup. Above 0, the query runs in `MCP.Database`, which is then required. `OidcProvisionOnFirstUse` defaults to false and requires `AcceptOidcRp` and `Database`. `OidcProvider` empty uses the first provider. A name must match `OIDC_RP.Providers[].Name`. `OidcRequireEmailVerified` defaults to true.

`ConnectionPolicyQueryRef` 0 skips the policy query. `ConnectionPolicyAppliesToHydrogenJWT` defaults to false. `ExemptPatFromClaims` defaults to false, so a `pat_` token still runs session claims when the database sets `ClaimParams`.

`ConnectionMaxInFlight` 0 does not cap in-flight calls. The range is 0..64. `ConnectionRatePerMinute` 0 does not rate-limit. The range is 0..10000. `ConnectionRateBurst` 0 uses the per-minute value as the bucket size. `ConnectionLimitScope` is `account_client` or `account`. A refused call is HTTP 429, no `WWW-Authenticate`, body `{"error":"rate_limited","reason":"concurrency","retry_after":1}` or `"reason":"rate"` with the computed `retry_after`. A policy denial is HTTP 403 `{"error":"connection_denied","reason":"..."}`. When that reason is `replace_required`, the body also has `limit`, `active`, and `replace_url` when `ConnectionReplaceUrl` is set. That URL is empty or an `https` URL with a host.

`LimiterSlots` is the per-process caller hash table. The default is 32768 and the range is 128..65536. The previous build used a fixed table of 128. A caller with no request in flight expires after 10 minutes, or after longer when a full token-bucket refill takes more than 10 minutes. A full table evicts the least recently used caller that has no active request. An in-flight request keeps its caller. Evicting a caller who is not yet idle drops that caller's token bucket, so the next request starts from a full bucket. Pressure is logged at most once a minute. HTTP 429, `Retry-After`, and the rate-limit body are unchanged. Each slot is 72 bytes plus a 4-byte index cell (80 fixed bytes per slot when the capacity is a power of two): about 2.5 MiB fixed at the default, or about 3.66 MiB per pod with 36-character client ids. The maximum is about 5 MiB fixed, or about 7.31 MiB per pod with those client ids. The table is allocated even when both connection limits are 0.

`MaxConnections` (default 1000) and `MaxConnectionsPerIP` (default 1000) are libmicrohttpd socket caps for this pod. A connection past either cap is closed before HTTP. `MaxConnectionsPerIP` counts the direct TCP peer. Behind a reverse proxy, clients that share that proxy address also share the per-IP cap, so leave it at 1000 or higher. `ConnectionTimeout` (default 300 seconds, `0` disables it) closes an idle socket. It is not a request deadline. These three are separate from the authenticated caller limits above.

A paused provisioning brake is HTTP 503, `Retry-After` set to the provider's `RetryAfterSeconds`, and `{"error":"signup_paused","reason":"try_again_later","retry_after":N}`. A link or query failure on that path is HTTP 503 `{"error":"auth_backend_unavailable"}` with `Retry-After: 5`.

`WebServer.MaxConnectionsPerIP` and `MCP.MaxConnectionsPerIP` count the direct TCP peer. Behind a reverse proxy, set that listener to 1000 or more ([Connection limits behind a reverse proxy](/docs/H/core/reference/service.md#connection-limits-behind-a-reverse-proxy)).

### Overload

`OverloadStatus` defaults to 200. Any value other than 200 or 429 fails config load. At 200, a full worker cap is HTTP 200 and JSON-RPC `-32000` with message `Overloaded`. At 429 the same condition is HTTP 429, `Retry-After: 1`, no `WWW-Authenticate`, and `{"error":"rate_limited","reason":"overloaded","retry_after":1}`. The in-flight slot is released on that return. The log is `MCP overloaded: in_flight=%d cap=%d` at most once every 10 seconds.

## WebServer status

### `GET /api/mcp/status`

JWT required (same as mailrelay status). No special role. Lives on the **API** port, not `MCP.Port`. Works when MCP is disabled (`enabled=false`, zeros).

```bash
curl -sS "http://127.0.0.1:5000/api/mcp/status" \
  -H "Authorization: Bearer ${TOKEN}"
```

```json
{
  "success": true,
  "enabled": true,
  "initialized": true,
  "listen": { "interface": "127.0.0.1", "port": 3100, "path": "/mcp" },
  "protocol": "Mcp.Server",
  "accept_hydrogen_jwt": true,
  "accept_oidc_idp": false,
  "accept_oidc_rp": false,
  "resource": "http://127.0.0.1:3100/mcp",
  "thread_count": 0,
  "thread_pool_size": 4,
  "counters": {
    "sessions_active": 0,
    "sessions_total": 0,
    "sessions_expired": 0,
    "rpc_received": 0,
    "rpc_succeeded": 0,
    "rpc_failed": 0,
    "rpc_in_flight": 0,
    "auth_rejected": 0,
    "auth_rejected_reasons": {
      "missing": 0,
      "malformed": 0,
      "hydrogen_jwt": 0,
      "oidc_idp": 0,
      "oidc_rp": 0,
      "aud": 0,
      "scope": 0
    },
    "origin_rejected": 0,
    "dispatch_timeouts": 0,
    "bytes_in": 0,
    "bytes_out": 0,
    "last_rpc_at": 0
  }
}
```

No tokens, no JWKS. Swagger tag **MCP Service**. Counters are also always-present on `/api/system/info` as `services.mcp` and as Prometheus `hydrogen_mcp_*`.

## Agent provisioning

v1 is Streamable HTTP plus a Bearer from a configured issuer. Do not claim Claude Desktop stdio or Dynamic Client Registration.

### Static Bearer (`mcp.json`)

Paste a Hydrogen user JWT (or a Keycloak access token once `AcceptOidcRp` is on):

```json
{
  "mcpServers": {
    "hydrogen": {
      "url": "http://127.0.0.1:3100/mcp",
      "headers": {
        "Authorization": "Bearer <paste-jwt>"
      }
    }
  }
}
```

Mint a JWT the same way as Test 46 / Test 47: `POST /api/auth/login`. Or run [`extras/mcp_probe.sh`](/elements/001-hydrogen/hydrogen/extras/mcp_probe.sh) with `--login`.

Clients that implement RFC 9728 follow `401` → `WWW-Authenticate` → PRM → `authorization_servers`. Hydrogen user-JWT has no AS URL in PRM.

### Keycloak public-client checklist

Do not duplicate IdP/RP docs. Configure the AS as usual, then:

1. Public client, PKCE.
2. Redirect `http://127.0.0.1:*` (or the MCP client's documented loopback).
3. Audience / client mapper so access tokens include `MCP.Resource`.
4. Enable `MCP.AcceptOidcRp` and list the issuer on `OIDC_RP.Providers[]`.
5. Confirm PRM `authorization_servers` contains that issuer.

IdP operator path: [oidc_endpoints.md](/docs/H/api/oidc/oidc_endpoints.md), [OIDC_IDP_OPERATOR.md](/docs/H/api/oidc/OIDC_IDP_OPERATOR.md). RP path: [oidc_rp.md](/docs/H/api/auth/oidc_rp.md).

### Compatibility

| Client class | v1 |
| --- | --- |
| Cursor / VS Code / custom `mcp.json` + static Bearer | Yes |
| Claude / Copilot remote MCP with RFC 9728 | Yes if IdP or Keycloak is on and the client is pre-registered |
| Dynamic Client Registration | No until later |
| Claude Desktop local spawn (stdio) | No — use the remote HTTP URL |
| Hosted connectors that require public HTTPS | Only behind TLS with `MCP.Resource` = public URL |

## Probe

```bash
extras/mcp_probe.sh --url http://127.0.0.1:3100/mcp --login http://127.0.0.1:5000
extras/mcp_probe.sh --url http://127.0.0.1:3100/mcp --jwt "${TOKEN}" --call Mcp.Echo '{"message":"hi"}'
```

Prints PRM GET, unauthenticated 401 `WWW-Authenticate`, `initialize`, `tools/list`, and `tools/call`.

Blackbox: [test_47_mcp.md](/docs/H/tests/test_47_mcp.md) (WebServer **15470–15476**, MCP **15480–15486**).
