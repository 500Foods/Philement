# PostgreSQL Engine Guide

Hydrogen talks to PostgreSQL through the libpq interface in
`src/database/postgresql/`. This is the engine you want for a
conventional PostgreSQL server (local or remote). YugabyteDB's YSQL
API also uses this same libpq path — that relationship, and the
pitfalls around the `yugabytedb` engine *name*, are documented
honestly in the [YugabyteDB guide](/docs/H/database/yugabytedb.md).
Treat the two as distinct products and as distinct test/SchemaTool
engines even though they share client code.

## What this engine is for

A connection whose `Engine` (or legacy `Type`) is `postgresql` or
`postgres` is resolved by
`database_get_engine_interface()` in
[`src/database/database_manage.c`](/elements/001-hydrogen/hydrogen/src/database/database_manage.c)
to `DB_ENGINE_POSTGRESQL`. The interface registered in
[`src/database/database_engine_registry.c`](/elements/001-hydrogen/hydrogen/src/database/database_engine_registry.c)
and implemented in
[`src/database/postgresql/interface.c`](/elements/001-hydrogen/hydrogen/src/database/postgresql/interface.c)
then handles connect, query, prepared statements, transactions,
health checks, and watchdog cancel.

## Connection configuration

Shared `Databases` object keys (timeouts, watchdog, queue scaling,
`MaxConnectionsPerDatabase`) are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md)
and the [Databases index](/docs/H/DATABASES.md). This section covers
keys that matter for a PostgreSQL connection.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Name` | string | none | Connection label, 1–64 characters. Launch logs `No-Go: Invalid database name` if it is missing or too long. |
| `Enabled` | boolean | false if omitted | Disabled connections are parsed but not started. |
| `Engine` | string | none | Preferred. Valid values for this engine: `postgresql`, `postgres`. Launch requires a type 1–32 characters (`No-Go: Invalid database type`). |
| `Type` | string | none | Legacy alias for `Engine`. The loader accepts either (`PROCESS_STRING` on `Engine` or `Type`). Prefer `Engine`. |
| `Host` | string | none | Required when enabled. Often `${env.ACURANZO_DB_HOST}` in tests. |
| `Port` | string (JSON string or number accepted into a string field) | none | Required. PostgreSQL default port is 5432, but Hydrogen does not assume that — you must set it. Tests often use `${env.ACURANZO_DB_PORT}`. |
| `Database` | string | none | Required. Database name (`dbname=` in the libpq conninfo). Tests often use `${env.ACURANZO_DB_NAME}`. |
| `User` | string | none | Required. Tests often use `${env.ACURANZO_DB_USER}`. |
| `Pass` | string (sensitive) | none | Required. Loaded with `PROCESS_SENSITIVE`. Tests often use `${env.ACURANZO_DB_PASS}`. Never commit a literal password. |
| `Bootstrap` | string | none | SQL run after connect to load the query table cache (QTC). |
| `Schema` | string | none | Application schema name (for example `app`). |
| `AutoMigration` | boolean | false if omitted | When true, Hydrogen applies Helium migrations at startup. |
| `TestMigration` | boolean | false if omitted | Test-mode migration flag. |
| `Migrations` | string | none | Source: `PAYLOAD:name` or a filesystem path. Tests use `PAYLOAD:acuranzo+courses+argent`. |
| `StmtCache` | integer | `1000` | Prepared-statement cache size. |
| `TransactionTimeout` | integer (seconds) | `10` | Values `<= 0` are reset to 10. |
| `MaxQueriesPerRequest` | integer | `20` (`MAX_QUERIES_PER_REQUEST` in `src/globals.h`) | Valid range 1–100. Out of range logs a WARNING and uses 20. The loader comment matches `MAX_QUERIES_PER_REQUEST` (20). |
| `Chat` | boolean | false if omitted | Enables chat for this database when the Chat subsystem is in use. |
| `Parameters` | object | none | Extra substitution parameters; environment references are resolved at load. |
| `Queues` | object | see [performance](/docs/H/core/reference/performance.md) | Optional `Slow` / `Medium` / `Fast` / `Cache` scaling (`start`, `min`, `max`, `up`, `down`, `inactivity`). |

`${env.NAME}` substitution is resolved when the JSON is loaded. The
C code never reads `ACURANZO_DB_*` by those names; it sees the
substituted strings.

### Worked example

```json
{
  "Databases": {
    "BootstrapTimeoutSeconds": 30,
    "BootstrapRetries": 3,
    "WatchdogMinSeconds": 5,
    "WatchdogMaxSeconds": 3600,
    "MaxConnectionsPerDatabase": 32,
    "Connections": [
      {
        "Name": "Acuranzo",
        "Enabled": true,
        "Engine": "${env.ACURANZO_DB_TYPE}",
        "Host": "${env.ACURANZO_DB_HOST}",
        "Port": "${env.ACURANZO_DB_PORT}",
        "Database": "${env.ACURANZO_DB_NAME}",
        "User": "${env.ACURANZO_DB_USER}",
        "Pass": "${env.ACURANZO_DB_PASS}",
        "AutoMigration": true,
        "Migrations": "PAYLOAD:acuranzo+courses+argent",
        "StmtCache": 1000,
        "TransactionTimeout": 10,
        "MaxQueriesPerRequest": 20
      }
    ]
  }
}
```

`ACURANZO_DB_TYPE` must substitute to `postgresql` or `postgres`.
Those are the only strings the C registry accepts for this engine.
[SECRETS.md](/docs/H/SECRETS.md) documents the Acuranzo variable
names.

### Connection string

If a pre-built connection string is present on the internal config,
`postgresql_connect()` uses it as-is. Otherwise it builds a libpq
conninfo in
[`src/database/postgresql/connection.c`](/elements/001-hydrogen/hydrogen/src/database/postgresql/connection.c):

```text
host=<Host> port=<Port> dbname=<Database> user=<User> password=<Pass> connect_timeout=<timeout>
```

`parse_connection_string()` in
[`src/database/database_connstring.c`](/elements/001-hydrogen/hydrogen/src/database/database_connstring.c)
also understands the URI form `postgresql://user:password@host:port/database?sslmode=require`.
Do not log or commit a populated URI.

## Client library and dependencies

Functions are loaded at runtime with `dlopen`, not linked at build
time:

1. `libpq.so.5`
2. `libpq.so`

If both fail, Hydrogen logs `Failed to load libpq library` and the
connection cannot start. Install the PostgreSQL client package that
provides libpq (for example `libpq5` / `postgresql-libs` on typical
distributions). Cancel support for the query watchdog uses
`PQgetCancel` / `PQcancel` / `PQfreeCancel`.

## Type mappings and quirks

Named parameters are rewritten to PostgreSQL positional placeholders
(`$1`, `$2`, …) in `src/database/database_params.c` for
`DB_ENGINE_POSTGRESQL`. Execution uses `PQexecParams` in text format.
A NULL `paramValues[i]` is sent as SQL NULL.

Result strings are passed through
`postgresql_trim_trailing_whitespace()` in
[`src/database/postgresql/query.c`](/elements/001-hydrogen/hydrogen/src/database/postgresql/query.c).
The comment on that helper says it exists for YugabyteDB
compatibility; it also runs for ordinary PostgreSQL connections
because they share this query path. See
[PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) and
[PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md) for the
cross-engine type and binding tables.

Helium migrations that embed large CSS/theme strings are
brotli-compressed and Base64-encoded in the payload. PostgreSQL
uses a brotli-decompress UDF so those values can be inserted. That
pipeline is described in [DATABASES.md](/docs/H/DATABASES.md).

## Prepared statements

`PQprepare` / `PQexecPrepared` implement the cache sized by
`StmtCache` (default 1000). `postgresql_prepare_statement` and
`postgresql_execute_prepared` live in
`src/database/postgresql/prepared.c`. If `PQexecParams` is not
resolved, the engine may fall back to executing already-converted
SQL without parameters and logs that at TRACE.

## Transactions

`postgresql_begin_transaction` issues `BEGIN`. Commit and rollback
use `COMMIT` and `ROLLBACK`. If `BEGIN` exceeds
`TransactionTimeout` (default 10 seconds), the log is
`PostgreSQL BEGIN TRANSACTION execution time exceeded %d seconds`.
A failed `BEGIN` logs `PostgreSQL BEGIN TRANSACTION failed`.

## Migrations (Helium)

With `AutoMigration` true and `Migrations` set to a `PAYLOAD:…`
source, the migration runner in `src/database/migration/` applies
Helium-generated SQL at startup. Test 32 is the PostgreSQL
migration test and uses the same payload name as the other engine
tests: `PAYLOAD:acuranzo+courses+argent`.

## Known limitations

- There is no separate C enum slot or directory for YugabyteDB;
  see [yugabytedb.md](/docs/H/database/yugabytedb.md).
- libpq is resolved only by those two `.so` names. A custom install
  prefix that is not on the dynamic loader path will fail with
  `Failed to load libpq library`.
- `connect_timeout` is part of the constructed conninfo; it is not a
  first-class JSON key on the connection object.
- SSL/TLS settings are not dedicated JSON keys. Put them in a
  connection string or server/libpq defaults if you need them.
- `MAX_DATABASES` is 10 in `src/globals.h`. A comment on the
- `MAX_DATABASES` is 10 in `src/globals.h`. The `connections` array is `DatabaseConnection connections[MAX_DATABASES]`.

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 32](/docs/H/tests/test_32_postgresql_migrations.md) (`tests/test_32_postgresql_migrations.sh`) |
| Typical config | `tests/configs/hydrogen_test_32_postgres.json` |
| Engine filter | `HYDROGEN_ENGINES` — comma-separated canonical names. Unset or empty means every engine. Alias `postgres` normalizes to `postgresql` in `tests/lib/engine_utils.sh`. If `postgresql` is omitted from a non-empty list, test 32 exits early as skipped. |

Other suites (Conduit, QueryRef transactions, Mail Relay API, and
similar) also honor `HYDROGEN_ENGINES`. See
[DATABASES.md](/docs/H/DATABASES.md#testing-and-hydrogen_engines).

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `Failed to load libpq library` | `dlopen` could not find `libpq.so.5` or `libpq.so`. | Install the libpq package; check `ldconfig` / `LD_LIBRARY_PATH` (name only — do not dump the value). |
| `Database engine not available` followed by a second error line with the engine string | `database_get_engine_interface()` returned NULL. Common if `Engine`/`Type` is `yugabytedb` or another unregistered name. | Use `postgresql` or `postgres`. See the YugabyteDB guide. |
| `No-Go: Missing required fields "Host", "Port", "User", "Pass" …` (or a subset) | Launch validation in `launch_database.c` requires those fields for every non-SQLite engine. | Set the missing keys, typically via `${env.ACURANZO_DB_*}` names listed above. |
| `No-Go: Invalid database type` | `Engine`/`Type` empty or longer than 32 characters, often because an env substitution was unresolved. | Confirm the `${env.NAME}` names exist in the environment before launch. |
| `PostgreSQL BEGIN TRANSACTION failed` | `BEGIN` was rejected or the connection was not usable. | Check server logs, credentials, and that the connection is still alive; the watchdog may have cancelled an earlier query. |
| `Host (…) ping not measurable` | `interface_time()` could not measure RTT. Informational; not by itself a connect failure. | Useful when diagnosing network path issues to a remote host. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [YugabyteDB engine guide](/docs/H/database/yugabytedb.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Parameter binding](/docs/H/database/PARAMETER_BINDING.md)
- [Parameter types](/docs/H/database/PARAMETER_TYPES.md)
- [SECRETS.md](/docs/H/SECRETS.md) (Acuranzo variable names)
- [Test 32](/docs/H/tests/test_32_postgresql_migrations.md)
- [FAQ](/docs/H/core/reference/faq.md) · [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
