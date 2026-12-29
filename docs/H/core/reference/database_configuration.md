# Database Configuration Guide

## Overview

The `Databases` section of `hydrogen.json` configures every Hydrogen
database connection. This page is the JSON key reference. For
engine-specific client libraries, type quirks, migrations, and
tests, use the [per-engine guides](/docs/H/database/README.md) and
the [Databases index](/docs/H/DATABASES.md). Runtime architecture
(Lead DQM, watchdog, QueryRef transactions) is in the
[database subsystem page](/docs/H/core/subsystems/database/database.md).

`${env.NAME}` substitution is resolved when the JSON is loaded.
The C loaders do not read those environment names themselves.
Document names only; never commit values for `Pass` or other
secrets.

## Basic Configuration

`Connections` may be a JSON **array** (the form used by the
current test configs) or a **named object** (legacy; also
accepted by `load_database_config()`). Prefer an array with an
explicit `Name` on each connection. Prefer `Engine` over `Type`.
There is no `DefaultWorkers` or per-connection `Workers` key in
the loader; worker counts come from `Queues`.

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
        "Database": "${env.ACURANZO_DB_NAME}",
        "Host": "${env.ACURANZO_DB_HOST}",
        "Port": "${env.ACURANZO_DB_PORT}",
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

`ACURANZO_DB_TYPE` must substitute to a C registry name (for
PostgreSQL, `postgresql` or `postgres`). The documented Acuranzo
name for the database is `ACURANZO_DB_NAME` in
[SECRETS.md](/docs/H/SECRETS.md), not `ACURANZO_DB_DATABASE`.

## Available Settings

Shared keys, defaults, and the default queue table are also
summarized in [DATABASES.md](/docs/H/DATABASES.md#shared-configuration-keys).

### Core Settings

| Setting | Type | Default | Notes |
| --- | --- | --- | --- |
| `ConnectionCount` | integer | `MAX_DATABASES` (10) if omitted and `Connections` is present | If `Databases` or `Connections` is missing, the count is 0 and load still succeeds. The `connections` array is `DatabaseConnection connections[MAX_DATABASES]`. |
| `MaxConnectionsPerDatabase` | integer | `32` | Cap on connections for one database. |

There is no `DefaultWorkers` setting. Older examples that used it
were stale.

### Query Watchdog Settings

These settings configure the client-side query watchdog and the
engine-agnostic retry layer that wraps every
`database_engine_execute` call. They live at the top level of the
`Databases` object. The full architecture is under
[Query Watchdog and Transient Failure Recovery](/docs/H/core/subsystems/database/database.md#query-watchdog-and-transient-failure-recovery).

Defaults below are from `load_database_config()` /
`config_defaults.c` and the `DATABASE_WATCHDOG_*` macros in
`database_watchdog.h` (minimum 5, default timeout 30, maximum
3600).

| Setting | Description | Default | Notes |
| --- | --- | --- | --- |
| `BootstrapTimeoutSeconds` | Per-query timeout (seconds) for the bootstrap query and the orphan-DROP. Also used as the watchdog's default when a request's `timeout_seconds` is 0 or negative. | `30` | Clamped to `[WatchdogMinSeconds, WatchdogMaxSeconds]`. Raise this for slow production databases. |
| `BootstrapRetries` | Additional attempts on `DB_ERR_TRANSPORT` or `DB_ERR_TIMEOUT`. Each retry uses a full `BootstrapTimeoutSeconds` budget; backoff is 1s, 2s, 4s, … capped at 30s. | `3` | `0` disables retry. |
| `WatchdogMinSeconds` | Lower bound for any `QueryRequest.timeout_seconds` the watchdog enforces. | `5` | Positive integer. Older documentation showed `30`; the compile-time and loader default is `5`. |
| `WatchdogMaxSeconds` | Upper bound for `QueryRequest.timeout_seconds`. | `3600` | Must be `>= WatchdogMinSeconds`. If min and max are crossed, init clamps min down to max. |

The watchdog's startup log reports the effective values:

```text
Database query watchdog initialized (min=%ds, max=%ds, default=%ds, heartbeat=%ds)
```

With the code defaults this is `min=5s, max=3600s, default=30s`
plus the heartbeat interval. An older example that printed
`min=30s` was stale.

#### Example: tuning for a slow production database

```json
{
  "Databases": {
    "BootstrapTimeoutSeconds": 120,
    "BootstrapRetries": 5,
    "WatchdogMinSeconds": 60,
    "WatchdogMaxSeconds": 1800,
    "Connections": [
      {
        "Name": "Production",
        "Enabled": true,
        "Engine": "postgresql",
        "Host": "${env.PG_HOST}",
        "Port": "${env.PG_PORT}",
        "Database": "${env.PG_DB}",
        "User": "${env.PG_USER}",
        "Pass": "${env.PG_PASS}",
        "TransactionTimeout": 10
      }
    ]
  }
}
```

This raises the per-query budget to two minutes, allows up to 5
retries on transient hiccups, and raises the watchdog floor to one
minute so a long-running legitimate query is less likely to be
cancelled.

`PG_HOST` / `PG_PORT` / `PG_DB` / `PG_USER` / `PG_PASS` are
illustrative names for this example. The test suite uses
`ACURANZO_DB_*` for PostgreSQL. Use whatever names your
`hydrogen.json` references.

#### What these knobs do not control

- **Per-query timeouts for normal Conduit / migration / health-check queries** — those still use `QueryRequest.timeout_seconds` (the watchdog clamps it to `[min, max]`).
- **Server-side timeouts** — engines may still issue server-side statement timeouts (for example `SET statement_timeout`) and SQLite honors `sqlite3_busy_timeout`. The watchdog is the client-side counterpart; both layers coexist.
- **The cancel mechanism itself** — that is per-engine and is enabled when the client library symbols load. If `dlsym` fails to find `PQcancel` / `mysql_kill` / `sqlite3_interrupt` / `SQLCancel`, the watchdog logs a one-time `ALERT` at startup naming the missing function.
- **BEGIN/COMMIT/ROLLBACK duration** — those use the per-connection `TransactionTimeout` setting (default 10 seconds).

### Connection Settings

| Setting | Type | Default | Required | Notes |
| --- | --- | --- | --- | --- |
| `Name` | string | none | yes | 1–64 characters. |
| `Enabled` | boolean | false if omitted | — | Disabled connections are not started. Named examples (Acuranzo, OIDC, …) are convention, not code defaults. |
| `Engine` | string | none | when enabled | Preferred. Must be a C registry name after substitution. See [DATABASES.md](/docs/H/DATABASES.md). |
| `Type` | string | none | when enabled if `Engine` is absent | Legacy alias for `Engine`. |
| `Database` | string | none | when enabled | Catalog name, or a file/attach path for SQLite and Firebird. |
| `Host` | string | none | when enabled, except SQLite | |
| `Port` | string | none | when enabled, except SQLite | Hydrogen does not fill well-known ports at launch validation. |
| `User` | string | none | when enabled, except SQLite | |
| `Pass` | string (sensitive) | none | when enabled, except SQLite | Loaded with `PROCESS_SENSITIVE`. Dumped as `****`. |
| `Bootstrap` | string | none | no | Bootstrap SQL (query table cache). |
| `Schema` | string | none | no | Application schema. |
| `AutoMigration` | boolean | false if omitted | no | Run Helium migrations at startup. |
| `TestMigration` | boolean | false if omitted | no | Test-mode migration flag. |
| `Migrations` | string | none | no | `PAYLOAD:name` or a filesystem path. |
| `StmtCache` | integer | `1000` | no | Prepared-statement cache size. |
| `TransactionTimeout` | integer (seconds) | `10` | no | Values `<= 0` reset to 10. |
| `MaxQueriesPerRequest` | integer | `20` | no | Range 1–100. Out of range uses 20 and logs a WARNING. The loader comment matches `MAX_QUERIES_PER_REQUEST` (20). |
| `Chat` | boolean | false if omitted | no | Chat flag for this database. |
| `ClaimParams` | object | absent (feature off) | no | Parameter name to claim path (`user_id` or `session.<identifier>`). Rules: [Databases.Connections](/docs/H/core/configuration.md#databasesconnections). |
| `RequiredAuthParams` | array of strings | absent | no | Names that must be present. Each name must be a key in `ClaimParams`. |
| `SessionClaimsQueryRef` | integer | 184 when a path is `session.*`, otherwise unused | no | JSON integer from 1 to 999999. Omitted with only `user_id` paths stores no query ref. |
| `Parameters` | object | none | no | Extra substitution parameters. |
| `Queues` | object | see [DATABASES.md](/docs/H/DATABASES.md#shared-configuration-keys) | no | `Slow` / `Medium` / `Fast` / `Cache` with `start`, `min`, `max`, `up`, `down`, `inactivity`. |

Session-claim keys are validated when the file loads. The parameter naming rule is in [Databases.Connections](/docs/H/core/configuration.md#databasesconnections). How a session ends is in [Ending sessions](/docs/H/core/configuration.md#ending-sessions).

SQLite requires only `Database` (an existing file). Other engines
require `Database`, `Host`, `Port`, `User`, and `Pass`. Launch
messages:

- `No-Go: Invalid database name for connection %d`
- `No-Go: Invalid database type for %s`
- `No-Go: Missing required field "Database" for SQLite connection %s`
- `No-Go: SQLite database file "…" not found`
- `Go: SQLite database file "…" found`
- `No-Go: Missing required fields "Host", "Port", … for %s connection %s`
- `Go: Database %s configuration valid (Prepared Statement Cache: %d)`
- `Database engine not available` (unregistered `Engine` string)

## Environment Variables

Connection fields commonly use `${env.NAME}` substitutions. Names
differ by engine and are listed in the
[per-engine guides](/docs/H/database/README.md). Documented Acuranzo
and Hydrotst names are also in [SECRETS.md](/docs/H/SECRETS.md).
This page does not print values.

## Configuration Output

`dump_database_config()` logs engine counts and then each
connection. `Pass` is always `****` when set. The dump still
labels the engine field as `Type:` even when the JSON used
`Engine`. Engine-count lines exist for PostgreSQL, MySQL, MariaDB,
SQLite, DB2, Firebird, and MSSQL. The total line is the sum of those
counts (an enabled YugabyteDB connection whose `Engine` substituted to
`postgresql` or `postgres` is counted as PostgreSQL).

```text
――― PostgreSQL Databases: 1
――― MySQL Databases: 0
――― MariaDB Databases: 0
――― SQLite Databases: 0
――― DB2 Databases: 0
――― Firebird Databases: 0
――― MSSQL Databases: 0
――― Total databases configured: 1
――― Acuranzo
――― Enabled: true
――― Type: postgresql
――― Database: (substituted value, not shown here)
――― Host: (substituted value, not shown here)
――― Port: (substituted value, not shown here)
――― User: (substituted value, not shown here)
――― Pass: ****
――― Bootstrap: (not set)
――― AutoMigration: true
――― TestMigration: false
――― TransactionTimeout: 10
――― Migrations: PAYLOAD:acuranzo+courses+argent
――― Chat: disabled
――― Queues
―――   Slow: start=0, min=1, max=4, up=10, down=2, inactivity=300
```

## Connection names vs engines

`Name` is an application label (Acuranzo, OIDC, Log, Canvas,
Helium, and so on). It is not an engine type. The engine is
`Engine`/`Type`. You can point any name at any registered engine.

OIDC, logging, Canvas, and Helium features use whichever
connection you configure for them; they do not require a
special engine.

## Security Considerations

1. **Authentication**
   - Store credentials in environment variables referenced as `${env.NAME}`.
   - Never commit a literal `Pass`.
   - Rotate credentials regularly; use least-privilege accounts.
2. **Network**
   - Restrict database ports to the Hydrogen host.
   - Prefer TLS at the server or driver layer. Most engines do not
     have a first-class `SSL` JSON key; see the per-engine guides.
3. **Dump and logs**
   - `Pass` is masked as `****` in the config dump.
   - MSSQL also masks `PWD=` in the ODBC connect log. Do not add
     your own log lines that print a populated connection string.

## Best Practices

- Set `Engine` explicitly to a registry name; do not use
  `yugabytedb` as the substituted `Engine` value
  ([yugabytedb.md](/docs/H/database/yugabytedb.md)).
- Tune `Queues` rather than looking for a `Workers` key.
- Set `TransactionTimeout` and watchdog bounds for the slowest
  legitimate query you expect, not the average.
- Enable `AutoMigration` only when you intend Helium migrations to
  run at startup.
- Filter tests with `HYDROGEN_ENGINES` rather than editing configs
  by hand ([DATABASES.md](/docs/H/DATABASES.md#testing-and-hydrogen_engines)).

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `No-Go: Invalid database type` | `Engine`/`Type` empty or too long, often an unresolved `${env.NAME}`. | Define the variable *name* referenced in JSON before launch. |
| `Database engine not available` | The string is not in `database_get_engine_interface()` (including literal `yugabytedb`). | Use a registry name. See the engine guide. |
| `No-Go: Missing required fields …` | Host/Port/Database/User/Pass missing for a non-SQLite engine. | Fill the keys. SQLite only needs an existing `Database` file. |
| `No-Go: SQLite database file "…" not found` | Path does not exist at validation. | Create or copy the file first. |
| `Failed to load libpq / libmysqlclient / libmariadb / libsqlite3 / libdb2 / libodbc library` (or `libfbclient not available`) | The client `.so` is not on the loader path. | Install the client library for that engine. |
| Watchdog `ALERT` naming a missing cancel function | `dlsym` did not find the engine's cancel symbol. | The watchdog cannot cancel in-flight queries on that engine until the symbol loads. |

Client-side checks (use your own substituted values; these names
match [SECRETS.md](/docs/H/SECRETS.md)):

```bash
psql -h "$ACURANZO_DB_HOST" -p "$ACURANZO_DB_PORT" -U "$ACURANZO_DB_USER" -d "$ACURANZO_DB_NAME"
```

Hydrogen's unauthenticated liveness endpoint is
`/api/system/health`; readiness is `/api/system/readiness`.
There is no `/api/system/db/status` route.

## Related Documentation

- [Databases index](/docs/H/DATABASES.md)
- [Per-engine guides](/docs/H/database/README.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md)
- [PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md)
- [SECRETS.md](/docs/H/SECRETS.md)
- [OIDC Configuration](/docs/H/core/reference/oidc_configuration.md)
- [Logging Configuration](/docs/H/core/reference/logging_configuration.md)
- [FAQ](/docs/H/core/reference/faq.md) · [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
