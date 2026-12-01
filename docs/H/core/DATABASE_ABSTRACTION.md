# Database Abstraction Layer

## Overview

Hydrogen's database abstraction layer supports 7 database engines through a unified interface. This document explains how queries are executed across different engines with consistent parameter binding and queue management.

## Supported Engines

| Engine | Connection Type | Parameter Style | Thread Safety |
|--------|---------------|-----------------|--------------|
| PostgreSQL | libpq | `$1, $2, ...` | Full |
| MySQL | MySQL client | `?` placeholders | Full |
| SQLite | SQLite3 | `?` placeholders | Full |
| DB2 | CLI | `?` with explicit types | Full |
| MariaDB | MySQL client | `?` placeholders | Full |
| CockroachDB | libpq | `$1, $2, ...` | Full |
| YugabyteDB | libpq | `$1, $2, ...` | Full |

## Architecture

```diagram
┌─────────────────────────────────────────────────────────────┐
│                Database Abstraction Layer                    │
├─────────────────────────────────────────────────────────────┤
│  ┌─────────────────────────────────────────────────────────┐ │
│  │                    DatabaseQueue                        │ │
│  │  - Per-database queue management                          │ │
│  │  - Query submission and result handling                 │ │
│  └─────────────────────┬───────────────────────────────────┘ │
│                        │                                        │
│  ┌─────────────────────▼───────────────────────────────────┐ │
│  │                LeadDQM / Queue Manager                      │ │
│  │  - Tracks per-database statistics                         │ │
│  │  - Queue selection algorithm                              │ │
│  │  - Worker thread management                               │ │
│  └─────────────────────┬───────────────────────────────────┘ │
│                        │                                        │
│  ┌─────────────────────▼───────────────────────────────────┐ │
│  │                    Engine Abstraction                     │ │
│  │  - database_engine.c provides common interface            │ │
│  │  - Engine-specific implementations in /postgresql, etc.   │ │
│  │  - Parameter binding abstraction                         │ │
│  └─────────────────────┬───────────────────────────────────┘ │
│                        │                                        │
│       ┌────────────────┼────────────────┐                    │
│       ▼                ▼                ▼                │
│  ┌──────────┐    ┌───────────┐    ┌───────────┐            │
│  │  libpq   │    │ MySQL API │    │  SQLite3  │            │
│  └──────────┘    └───────────┘    └───────────┘            │
└─────────────────────────────────────────────────────────────┘
```

## Query Table Cache (QTC)

Queries are loaded during bootstrap into an in-memory cache:

```c
typedef struct {
    int query_ref;            // Unique ID (e.g., 53)
    char* sql_template;       // "SELECT * FROM themes WHERE id = :id"
    char* description;        // "Get Themes"
    int queue_type;           // 0=cache, 1=slow, 2=medium, 3=fast
    int timeout_seconds;      // Query timeout
    time_t last_used;         // Last access
    unsigned long usage_count; // Usage counter
    int query_type;           // 10=public, 0-3=internal
} QueryCacheEntry;
```

### Named Parameter Conversion

Named parameters (`:paramName`) are converted to positional at runtime:

```c
// PostgreSQL conversion
"SELECT * FROM themes WHERE id = :id" → "SELECT * FROM themes WHERE id = $1"

// MySQL/SQLite/DB2 conversion  
"SELECT * FROM themes WHERE id = :id" → "SELECT * FROM themes WHERE id = ?"
```

## Queue Types

Four queue types determine query execution strategy:

| Queue Type | Value | Use Case | Thread Pool |
|------------|-------|----------|------------|
| Cache | 0 | Cached/frequent queries | Shared |
| Slow | 1 | Long-running, non-critical | Limited |
| Medium | 2 | Standard queries | Default |
| Fast | 3 | Priority/short queries | Expansive |

### Queue Selection Algorithm

When a query is submitted:

1. **Filter by database**: Match `database` parameter to queue
2. **Prefer recommended**: Use query's `queue_type` if optimal
3. **Select minimum depth**: Choose queue with fewest pending
4. **Time-based tie-breaker**: Use earliest `last_request_time`

```c
DatabaseQueue* queue = select_optimal_queue(database, recommended_queue_type);
__sync_fetch_and_add(&queue->last_request_time, ...);
database_queue_submit_query(queue, query_id, converted_sql, params, timeout);
```

## Parameter Binding

### Supported Types

| Type | PostgreSQL | MySQL | SQLite | DB2 | Use Case |
|------|------------|-------|--------|-----|----------|
| INTEGER | `PGINT64_PARAM` | `MYSQL_TYPE_LONGLONG` | `SQLITE_INTEGER` | `SQL_C_SBIGINT` | IDs, counts |
| STRING | `PGTEXT_PARAM` | `MYSQL_TYPE_STRING` | `SQLITE_TEXT` | `SQL_C_CHAR` | Text fields |
| BOOLEAN | `PGBOOL_PARAM` | `MYSQL_TYPE_TINY` | `SQLITE_INTEGER` | `SQL_C_BOOLEAN` | Flags |
| FLOAT | `PGFLOAT8_PARAM` | `MYSQL_TYPE_DOUBLE` | `SQLITE_FLOAT` | `SQL_C_DOUBLE` | Decimals |
| TEXT | `PGTEXT_PARAM` | `MYSQL_TYPE_BLOB` | `SQLITE_TEXT` | `SQL_C_CHAR` | Large text |
| DATE | `PGDATE_PARAM` | String format | String format | `SQL_C_TYPE_DATE` | Dates |
| TIME | `PGTIME_PARAM` | String format | String format | `SQL_C_TYPE_TIME` | Times |
| DATETIME | `PGTIMESTAMP_PARAM` | String format | String format | `SQL_C_TYPE_TIMESTAMP` | Date+time |
| TIMESTAMP | `PGTIMESTAMP_PARAM` | String format | String format | `SQL_C_TYPE_TIMESTAMP` | With milliseconds |

### DB2 Specific Considerations

- Requires explicit parameter type declaration
- Uses `SQLBindParameter` for each parameter
- DateTime format: `"YYYY-MM-DD HH:MM:SS"` (no ms in format)
- Timestamp format: `"YYYY-MM-DD HH:MM:SS.fff"` (with ms)

## Synchronous Execution Model

For Conduit endpoints, queries execute synchronously with webserver suspension:

```c
// 1. Submit query to DQM
PendingQueryResult* pending = pending_result_register(query_id, timeout);
database_queue_submit_query(queue, query_id, sql, params, timeout);

// 2. Wait for result (releases webserver thread on timeout)
result = pending_result_wait(pending);

// 3. Return response
return json_response(result);
```

The webserver thread is suspended during long waits to prevent thread pool exhaustion.

## Migration System

Migrations run during bootstrap and are tracked per database:

```c
// Migration process
1. Connect to database
2. Check migration status table
3. Apply pending migrations
4. Update migration log
5. Populate QTC with queries
```

### Migration Files Location

- `src/database/migration/` - Migration implementation
- Database-specific SQL in migration definitions
- All 7 engines supported for bootstrapping

## Thread Safety Model

### Per-Database Isolation

- Each database connection has dedicated structures
- Queries execute on separate queue threads
- Results returned via condition variables

### Shared Resources

- **QTC**: Read-write locks for concurrent reads
- **Engine Cache**: Read-write locks for updates
- **Metrics**: Atomic operations for counters

## Configuration

```json
{
    "DatabaseConnections": {
        "DemoDB": {
            "Enabled": true,
            "Engine": "PostgreSQL",
            "Database": "acuranzo",
            "Host": "localhost",
            "Port": 5432,
            "Username": "hydrogen",
            "Password": "<from env>",
            "MaxConnections": 10,
            "ChatMaxTokensDefault": 2048,
            "ChatTemperatureDefault": 0.7
        }
    }
}
```

## Related Documentation

- [Database Architecture](/docs/H/core/reference/database_architecture.md) - Subsystem design
- [Conduit API](/docs/H/core/subsystems/conduit/conduit_api.md) - Query endpoints
- [Lead DQM](/docs/H/core/reference/lead_dqm.md) - Queue management
- [Migrations](/docs/H/plans/complete/MIGRATIONS_COMPLETE.md) - Migration system