# Conduit Subsystem

## Overview

The Conduit subsystem provides a comprehensive REST API for database query execution by reference. Instead of sending raw SQL, clients reference pre-defined queries by ID and pass typed parameters. This approach offers:

- **Security**: SQL injection prevention through parameterized queries
- **Performance**: Query Table Cache (QTC) for in-memory query lookup
- **Flexibility**: Support for 7 database engines (PostgreSQL, MySQL, SQLite, DB2, MariaDB, CockroachDB, YugabyteDB)
- **Rate Limiting**: Configurable limits on queries per request
- **Parallel Execution**: Batch endpoints for concurrent query execution

## Service Types

### Query Endpoints

Execute pre-defined SQL queries by reference:

| Endpoint | Auth | Description |
|----------|------|-------------|
| `/api/conduit/query` | No | Single public query |
| `/api/conduit/queries` | No | Multiple public queries in parallel |
| `/api/conduit/auth_query` | Yes | Single authenticated query (database from JWT) |
| `/api/conduit/auth_queries` | Yes | Multiple authenticated queries |
| `/api/conduit/alt_query` | Yes | Query with database override |
| `/api/conduit/alt_queries` | Yes | Batch queries with database override |
| `/api/conduit/script` | Yes | Run named invokable Lua script |
| `/api/conduit/script/{job_id}` | Yes | Poll script job (submitter only) |

Full contract: [script.md](/docs/H/api/conduit/script.md).

### Chat Endpoints

REST-based AI chat completions:

| Endpoint | Auth | Description |
|----------|------|-------------|
| `/api/conduit/chat` | No | Single chat completion |
| `/api/conduit/chats` | No | Multiple chat completions in parallel |
| `/api/conduit/auth_chat` | Yes | Single authenticated chat |
| `/api/conduit/auth_chats` | Yes | Multiple authenticated chats |
| `/api/conduit/alt_chat` | Yes | Chat with database override |
| `/api/conduit/alt_chats` | Yes | Batch chats with database override |

For streaming chat, use the WebSocket endpoint: `ws://server:5001/wschat/stream`

## Key Components

```directory
src/api/conduit/
├── conduit_service.c          # Core service initialization
├── conduit_helpers.h          # Shared helper functions
├── query/                   # Single public query endpoint
├── queries/                 # Multiple public queries endpoint
├── auth_query/              # Single authenticated query
├── auth_queries/            # Multiple authenticated queries
├── alt_query/               # Cross-database query with override
├── alt_queries/             # Cross-database batch queries
├── script/                  # JWT client Lua script invoke
└── status/                  # Database readiness status

src/api/wschat/
├── helpers/
│   ├── proxy_multi.c        # Multi-stream manager with curl_multi + LWS
│   ├── proxy.c              # Single chat proxy
│   ├── req_builder.c        # Request building for providers
│   └── engine_cache.c       # Chat engine configuration cache
├── auth_chat/               # Authenticated single chat endpoint
└── auth_chats/              # Authenticated batch chat endpoint
```

## Related Documentation

- [Conduit API Reference](/docs/H/core/subsystems/conduit/conduit_api.md) - Full REST API documentation
- [Script invoke](/docs/H/api/conduit/script.md) - Named Lua job POST/GET
- [WebSocket Chat](/docs/H/core/subsystems/websocket/websocket_chat.md) - Streaming chat API
- [Database Subsystem](/docs/H/core/subsystems/database/database.md) - Queue and caching system
- [Conduit Implementation Plan](/docs/H/plans/complete/CONDUIT_COMPLETE.md) - Architecture and design
- [LUA_CLIENT_COMPLETE.md](/docs/H/plans/complete/LUA_CLIENT_COMPLETE.md) - Client script invoke plan