# Conduit REST API Reference

## Overview

The Conduit API provides database query execution by reference, allowing clients to execute pre-defined SQL queries stored in the database. Queries are loaded into the Query Table Cache (QTC) during bootstrap and accessed via numeric reference IDs.

## Base URL

All endpoints are under `http://your-server:port/api/conduit/`

## Endpoints Summary

| Endpoint | Method | Auth Required | Description |
|----------|--------|---------------|-------------|
| `/query` | POST | No | Execute single public query |
| `/queries` | POST | No | Execute multiple public queries in parallel |
| `/cap_query` | POST | No | Execute single Cap-protected query |
| `/auth_query` | POST | Yes | Execute single authenticated query |
| `/auth_queries` | POST | Yes | Execute multiple authenticated queries in parallel |
| `/alt_query` | POST | Yes | Execute query with database override |
| `/alt_queries` | POST | Yes | Execute queries with database override |
| `/script` | POST | Yes | Run named invokable Lua script (sync wait or async) |
| `/script/{job_id}` | GET | Yes | Poll script job status (submitter only) |
| `/status` | GET | Optional | Check database readiness status |

## Authentication

JWT tokens are obtained via the `/api/auth/login` endpoint. The token must be included in the `Authorization: Bearer <token>` header for authenticated endpoints.

## Request Format

### Single Query Request

```bash
curl -X POST http://localhost:5000/api/conduit/query \
  -H "Content-Type: application/json" \
  -d '{
    "query_ref": 53,
    "database": "DemoDB",
    "params": {
      "INTEGER": {},
      "STRING": {}
    }
  }'
```

### Multiple Queries Request

```bash
curl -X POST http://localhost:5000/api/conduit/queries \
  -H "Content-Type: application/json" \
  -d '{
    "database": "DemoDB",
    "queries": [
      {"query_ref": 53, "params": {}},
      {"query_ref": 54, "params": {"INTEGER": {"limit": 10}}}
    ]
  }'
```

### Authenticated Query Request

```bash
curl -X POST http://localhost:5000/api/conduit/auth_query \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer <jwt_token>" \
  -d '{
    "query_ref": 53,
    "params": {}
  }'
```

## Parameter Types

| Type | JSON Key | Description |
|------|----------|-------------|
| INTEGER | `"INTEGER"` | 64-bit integers |
| STRING | `"STRING"` | Variable-length strings |
| BOOLEAN | `"BOOLEAN"` | true/false values |
| FLOAT | `"FLOAT"` | Double-precision floating point |
| TEXT | `"TEXT"` | Large text fields |
| DATE | `"DATE"` | Date (YYYY-MM-DD) |
| TIME | `"TIME"` | Time (HH:MM:SS) |
| DATETIME | `"DATETIME"` | Date/time without milliseconds |
| TIMESTAMP | `"TIMESTAMP"` | Date/time with milliseconds |

## Response Format

### Success Response

```json
{
  "success": true,
  "query_ref": 53,
  "database": "DemoDB",
  "rows": [
    {"id": 1, "name": "Theme 1"},
    {"id": 2, "name": "Theme 2"}
  ],
  "row_count": 2
}
```

### Error Response

```json
{
  "success": false,
  "query_ref": 53,
  "database": "DemoDB",
  "error": "Query execution failed",
  "message": "Invalid parameter value"
}
```

### Status Response

```json
{
  "success": true,
  "databases": {
    "postgresql": {"ready": true, "migration_complete": true},
    "mysql": {"ready": true, "migration_complete": true}
  }
}
```

## HTTP Status Codes

| Code | Description |
|------|-------------|
| 200 | Request completed (check `success` field) |
| 400 | Invalid request (malformed JSON, missing fields) |
| 401 | Authentication required |
| 403 | Access denied (query requires auth) |
| 404 | Query reference not found |
| 422 | Query execution error |
| 429 | Rate limit exceeded (too many queries per request) |

## Rate Limiting

- `MaxQueriesPerRequest` configuration parameter (default: 10, range: 1-100)
- Applied per-database in batch endpoints
- Duplicate query_refs are deduplicated before counting

## Implementation Components

```directory
src/api/conduit/
├── conduit_service.c          # Core service initialization
├── conduit_helpers.h          # Shared helper functions
├── query/                   # Single public query endpoint
│   ├── query.c
│   └── query.h
├── cap/                     # Single Cap-protected query endpoint
│   ├── cap_query.c
│   └── cap_query.h
├── queries/                 # Multiple public queries endpoint
│   ├── queries.c
│   └── queries.h
├── auth_query/              # Single authenticated query
│   ├── auth_query.c
│   └── auth_query.h
├── auth_queries/            # Multiple authenticated queries
│   ├── auth_queries.c
│   └── auth_queries.h
├── alt_query/               # Cross-database query with override
│   ├── alt_query.c
│   └── alt_query.h
├── alt_queries/             # Cross-database batch queries
│   ├── alt_queries.c
│   └── alt_queries.h
└── status/                  # Database readiness status
    ├── status.c
    └── status.h
```

## Query Table Cache (QTC)

Queries are cached in memory per database:

```c
typedef struct {
    int query_ref;           // Unique query reference ID
    char* sql_template;      // SQL with named parameters (:paramName)
    char* description;       // Human-readable description
    int queue_type;          // 0=cache, 1=slow, 2=medium, 3=fast
    int timeout_seconds;     // Query timeout
    time_t last_used;        // Last access timestamp
    unsigned long usage_count; // Usage counter
    int query_type;          // 10=public, 0-3=internal
} QueryCacheEntry;
```

## Queue Selection

Queries are routed to appropriate queues based on:

1. Database name matching
2. Recommended queue type from query
3. Minimum queue depth
4. Earliest `last_request_time` as tie-breaker

## Related Documentation

- [Conduit Implementation Plan](/docs/H/plans/complete/CONDUIT_COMPLETE.md) - Full implementation details
- [Cap-Protected Query Endpoint](/docs/H/api/conduit/cap_query.md) - Anonymous protected query execution with Cap verification
- [Script invoke](/docs/H/api/conduit/script.md) - JWT named Lua script POST/GET
- [Database Architecture](/docs/H/core/subsystems/database/database.md) - Queue system
- [WebSocket Chat](/docs/H/core/subsystems/websocket/websocket_chat.md) - Streaming chat