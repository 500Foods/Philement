# API Overview

## Introduction

Hydrogen's API consists of multiple endpoint families that share common patterns for authentication, error handling, and request/response formats. This document provides a unified view of all available endpoints.

## Base URLs

| Interface | URL | Port |
|-----------|-----|------|
| REST API | `http://server:port/api/` | 5000 (configurable) |
| Swagger UI | `http://server:port/swagger/` | 5000 |
| WebSocket | `ws://server:port/wschat/stream` | 5001 (configurable) |

## Endpoint Families

### 1. System Endpoints (No Auth Required)

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/api/system/info` | GET | Comprehensive system information |
| `/api/system/health` | GET | Health check for load balancers |
| `/api/version` | GET | API and server version |

### 2. Authentication Endpoints (Core Auth)

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/api/auth/login` | POST | Obtain JWT token |
| `/api/auth/register` | POST | Register new user |
| `/api/auth/logout` | POST | Invalidate session |
| `/api/auth/renew` | POST | Refresh JWT token |

Logout, renewal, personal-access-token revoke, and ending every stored JWT for one account are described in [Ending sessions](/docs/H/core/configuration.md#ending-sessions).

### 3. Conduit Query Endpoints

| Endpoint | Method | Auth | Description |
|----------|--------|------|-------------|
| `/api/conduit/query` | POST | No | Single public query by reference |
| `/api/conduit/queries` | POST | No | Multiple public queries in parallel |
| `/api/conduit/auth_query` | POST | Yes | Single authenticated query |
| `/api/conduit/auth_queries` | POST | Yes | Multiple authenticated queries |
| `/api/conduit/alt_query` | POST | Yes | Query with database override |
| `/api/conduit/alt_queries` | POST | Yes | Batch queries with database override |
| `/api/conduit/status` | GET | Optional | Database readiness status |

When the token's database has `ClaimParams`, the four authenticated query endpoints check mapped parameters against the session. A missing required name is HTTP 400 `missing_auth_param`. A mapped parameter that is not the claim integer is HTTP 403 `auth_param_mismatch`. `/api/conduit/query`, `/api/conduit/queries`, `/api/conduit/cap_query`, and the webhook are unchanged. The rules are in [Databases.Connections](/docs/H/core/configuration.md#databasesconnections).

### 4. Conduit Chat Endpoints

| Endpoint | Method | Auth | Description |
|----------|--------|------|-------------|
| `/api/conduit/chat` | POST | No | Single chat completion |
| `/api/conduit/chats` | POST | No | Multiple chat completions (broadcast) |
| `/api/conduit/auth_chat` | POST | Yes | Single authenticated chat |
| `/api/conduit/auth_chats` | POST | Yes | Multiple authenticated chats (broadcast) |
| `/api/conduit/alt_chat` | POST | Yes | Chat with database override |
| `/api/conduit/alt_chats` | POST | Yes | Batch chats with database override |

### 5. OIDC Endpoints (OAuth 2.0)

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/oauth/authorize` | GET/POST | Authorization endpoint |
| `/oauth/token` | POST | Token issuance |
| `/oauth/userinfo` | GET | User profile |
| `/oauth/jwks` | GET | JSON Web Key Set |
| `/oauth/introspect` | POST | Token introspection |
| `/oauth/revoke` | POST | Token revocation |
| `/oauth/register` | POST | Client registration |
| `/.well-known/openid-configuration` | GET | Discovery document |

### 6. Reporting Endpoints (JWT Required)

| Endpoint | Method | Auth | Description |
|----------|--------|------|-------------|
| `/api/reporting/image_scale` | POST | Yes | Scale/convert base64 image (MagickWand); optional XO output |

Requires `Reporting.Enabled`. See [Reporting endpoints](/docs/H/api/reporting/reporting_endpoints.md).

### 7. MCP Endpoints

Dedicated daemon on `MCP.Port` (default 3100), not the WebServer prefix. JWT `GET /api/mcp/status` is on the API port.

| Endpoint | Method | Auth | Description |
| --- | --- | --- | --- |
| `MCP.Path` (default `/mcp`) | POST | Bearer | JSON-RPC 2.0 Streamable HTTP |
| `MCP.Path` | DELETE | Bearer | Terminate `Mcp-Session-Id` |
| `MCP.Path` | GET | n/a | **405** (no SSE in v1) |
| `<Path>/healthz` | GET | No | Listener liveness |
| `/.well-known/oauth-protected-resource` | GET | No | RFC 9728 PRM |
| `/api/mcp/status` | GET | Yes | Operator counters on WebServer |

Requires `MCP.Enabled`. See [MCP endpoints](/docs/H/api/mcp/mcp_endpoints.md).

### 8. WebSocket Chat (Streaming)

| Endpoint | Description |
|----------|-------------|
| `ws://server:5001/wschat/stream?type=chat&engine=<name>` | Streaming chat endpoint |

### 9. NATS Endpoints (JWT Required)

Both routes live on the WebServer API port. Disabled NATS is still HTTP 200.

| Endpoint | Method | Auth | Description |
| --- | --- | --- | --- |
| `/api/nats/status` | GET | Yes | Link, counters, singleton |
| `/api/nats/instances` | GET | Yes | Self state and peer list |

See [NATS endpoints](/docs/H/api/nats/nats_endpoints.md) and the [NATS subsystem guide](/docs/H/core/subsystems/nats/nats.md).

### 10. Blob endpoints (JWT Required)

Config section `Blobs`. Not a launch subsystem. Success bodies have no `success` flag.

| Endpoint | Method | Auth | Description |
| --- | --- | --- | --- |
| `/api/blob/{store}/probe` | POST | Yes | Stat a hash. A miss at or above `ProbeMinBytes` returns a put token |
| `/api/blob/{store}/{64 hex}` | PUT | Yes | Store plaintext. `WriteRoles` required. `Blob-Token` at or above `ProbeMinBytes` |
| `/api/blob/{store}/{64 hex}` | GET | Yes | Plaintext for a row in the JWT database |
| `/api/blob/{store}/{64 hex}/info` | GET | Yes | `id`, `byte_len`, `content_type`, `created_at` |
| `/api/blob/{store}/reconcile` | POST | Yes | Failing rows only. `AdminRoles` required |

See [Blob endpoints](/docs/H/api/blob/blob_endpoints.md) and [Blob stores](/docs/H/api/blob/blob_operator.md).

### 11. CORS proxy (JWT Required)

One route. Success is the image or PDF bytes. Errors are JSON.

| Endpoint | Method | Auth | Description |
| --- | --- | --- | --- |
| `/api/cors/fetch?url=` | GET | Yes | HTTPS image or PDF, 25 MB cap |

See [CORS proxy](/docs/H/api/cors/cors_proxy.md).

## Request Patterns

### Standard REST Request

All REST endpoints expect JSON bodies with consistent structure:

```bash
curl -X POST http://localhost:5000/api/conduit/query \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer <jwt>" \
  -d '{"query_ref": 53, "database": "DemoDB", "params": {...}}'
```

### Authentication

JWT tokens are obtained via login and included in the Authorization header:

```bash
# Login
curl -X POST http://localhost:5000/api/auth/login \
  -H "Content-Type: application/json" \
  -d '{"login_id": "user", "password": "pass"}'

# Use token
curl -H "Authorization: Bearer <returned_jwt>" ...
```

## Response Patterns

### Success Response Structure

All endpoints return JSON with a `success` boolean:

```json
{
  "success": true,
  "data": {...}
}
```

### Error Response Structure

```json
{
  "success": false,
  "error": "Error type",
  "message": "Human-readable description",
  "details": {...}
}
```

## HTTP Status Codes

| Code | Meaning | Usage |
|------|---------|-------|
| 200 | OK | Request processed (check `success` field) |
| 400 | Bad Request | Malformed JSON or missing required fields |
| 401 | Unauthorized | Missing or invalid authentication |
| 403 | Forbidden | Authenticated but not authorized |
| 404 | Not Found | Resource or endpoint doesn't exist |
| 422 | Unprocessable Entity | Request validation failed |
| 429 | Too Many Requests | Rate limit exceeded |
| 500 | Internal Server Error | Server-side failure |

## Authentication Model

### Public Endpoints

- No authentication required
- Limited to public queries (query_type=10)
- No user context available

### Authenticated Endpoints

- JWT in `Authorization: Bearer <token>` header
- Database extracted from JWT claims
- User context for query execution

### Admin Override Endpoints

- Authenticated plus database override parameter
- Allows cross-database access
- Rate limited separately

## Common Headers

| Header | Purpose |
|--------|---------|
| `Content-Type: application/json` | Request body format |
| `Authorization: Bearer <token>` | JWT authentication |
| `Authorization: Key <api_key>` | API key (WebSocket status) |

## Swagger Documentation

Swagger UI is available at `/swagger/` and provides:

- Interactive endpoint documentation
- Try-it console for testing
- Request/response schema validation
- Authentication support

## Related Documentation

- [Conduit API Reference](/docs/H/core/subsystems/conduit/conduit_api.md) - Query endpoints
- [Reporting endpoints](/docs/H/api/reporting/reporting_endpoints.md) - image_scale and XO format
- [WebSocket Chat](/docs/H/core/subsystems/websocket/websocket_chat.md) - Streaming chat
- [Swagger Architecture](/docs/H/core/reference/swagger_architecture.md) - API docs
- [Configuration Guide](/docs/H/core/configuration.md) - Authentication settings