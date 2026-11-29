# YugabyteDB Engine Guide

YugabyteDB is a distinct engine in Hydrogen's test tooling,
SchemaTool, and `HYDROGEN_ENGINES` list. It is *not* a distinct
C engine implementation. This page explains that relationship
honestly so a newcomer does not assume a `src/database/yugabytedb/`
tree or a `DB_ENGINE_YUGABYTE` enum value exists — they do not.

## What this engine is for

YugabyteDB's YSQL API is PostgreSQL-compatible. Hydrogen reaches a
YugabyteDB cluster by using the **PostgreSQL libpq interface**:
the same `src/database/postgresql/` code, the same
`DB_ENGINE_POSTGRESQL` slot, and the same registry keys
`postgresql` and `postgres`.

What *is* distinct:

- Canonical test/SchemaTool name: `yugabytedb` (alias `yugabyte`
  normalizes to `yugabytedb` in `tests/lib/engine_utils.sh`).
- Migration test: [Test 38](/docs/H/tests/test_38_yugabytedb_migrations.md).
- Test configs use `${env.YUGABYTE_DB_*}` names, not the Acuranzo
  PostgreSQL names.
- One PostgreSQL-engine behavior was added specifically for
  YugabyteDB compatibility: trailing-whitespace trimming of string
  results in `src/database/postgresql/query.c`.

What is *not* distinct in the C runtime:

- There is no `src/database/yugabytedb/` directory.
- `DatabaseEngine` has no Yugabyte slot (`database_manage.c`
  maps only `postgresql`/`postgres`, `sqlite`, `mysql`, `mariadb`,
  `db2`, `firebird`, and `mssql`).
- `database_get_engine_interface("yugabytedb")` returns NULL and
  launch logs `Database engine not available`, then the engine
  string itself, then returns false.
- The C code never reads an environment variable named
  `YUGABYTE_DB_TYPE`. Test JSON substitutes
  `${env.YUGABYTE_DB_TYPE}` into the `Engine` field. The
  *substituted value* must be a registry key the C code
  understands: `postgresql` or `postgres`.

If you set `Engine` to the literal `yugabytedb`, Hydrogen will not
start that connection. Set `Engine` to `postgresql` (directly or
via a substitution that yields `postgresql` or `postgres`). Keep
using the `YUGABYTE_DB_HOST` / `YUGABYTE_DB_PORT` / and related
names for the *connection target* so YugabyteDB and PostgreSQL
servers stay independently configurable.

[SECRETS.md](/docs/H/SECRETS.md) documents the `YUGABYTE_DB_*` names (section 10). Test configs under `tests/configs/hydrogen_test_*yugabytedb.json` also use them.

## Connection configuration

Shared `Databases` keys are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md).
Per-connection keys are the same as
[PostgreSQL](/docs/H/database/postgresql.md). Required when enabled:
`Database`, `Host`, `Port`, `User`, `Pass`, plus a valid `Engine`
that the registry accepts.

| Key | Type | Typical substitution (name only) |
| --- | --- | --- |
| `Engine` | string | `${env.YUGABYTE_DB_TYPE}` — the resolved value must be `postgresql` or `postgres`, not `yugabytedb`. |
| `Host` | string | `${env.YUGABYTE_DB_HOST}` |
| `Port` | string | `${env.YUGABYTE_DB_PORT}` |
| `Database` | string | `${env.YUGABYTE_DB_NAME}` |
| `User` | string | `${env.YUGABYTE_DB_USER}` |
| `Pass` | string (sensitive) | `${env.YUGABYTE_DB_PASS}` |

### Worked example

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "Yugabyte",
        "Enabled": true,
        "Engine": "${env.YUGABYTE_DB_TYPE}",
        "Host": "${env.YUGABYTE_DB_HOST}",
        "Port": "${env.YUGABYTE_DB_PORT}",
        "Database": "${env.YUGABYTE_DB_NAME}",
        "User": "${env.YUGABYTE_DB_USER}",
        "Pass": "${env.YUGABYTE_DB_PASS}",
        "AutoMigration": true,
        "Migrations": "PAYLOAD:acuranzo+courses+argent",
        "StmtCache": 1000,
        "TransactionTimeout": 10
      }
    ]
  }
}
```

This matches the shape of `tests/configs/hydrogen_test_38_yugabytedb.json`.
After substitution, `Engine` must be `postgresql` or `postgres` or
launch fails as described above.

### Connection string

The same libpq conninfo as PostgreSQL:

```text
host=<Host> port=<Port> dbname=<Database> user=<User> password=<Pass> connect_timeout=<timeout>
```

URI form `postgresql://…` is also understood by
`parse_connection_string()`. There is no `yugabytedb://` parser.

## Client library and dependencies

Identical to PostgreSQL: `dlopen` of `libpq.so.5` then `libpq.so`.
Failure logs `Failed to load libpq library`. You need a YugabyteDB
(or PostgreSQL) server that speaks YSQL/libpq, and the libpq client
on the Hydrogen host. There is no separate YugabyteDB C client
library in this tree.

## Type mappings and quirks

Same rewrite to `$1`, `$2`, … and `PQexecParams` as PostgreSQL.
The Yugabyte-specific behavior in this codebase is
`postgresql_trim_trailing_whitespace()` applied to string results
in `postgresql/query.c` (the comments there name YugabyteDB
compatibility as the reason). That trim also applies to genuine
PostgreSQL connections because they share the query path.

YSQL is compatible with a large subset of PostgreSQL, not the
entire dialect. Features that exist only in a newer PostgreSQL
server, or that YugabyteDB documents as unsupported, can fail at
runtime even though Hydrogen's engine code is the same. Ground
those cases in YugabyteDB's own compatibility notes, not in a
Hydrogen-specific type table — this repo does not implement a
second type mapper for YugabyteDB.

## Prepared statements

Same as PostgreSQL: `PQprepare` / `PQexecPrepared`, cache sized by
`StmtCache` (default 1000). See
`src/database/postgresql/prepared.c`.

## Transactions

Same as PostgreSQL: `BEGIN` / `COMMIT` / `ROLLBACK`, timeout from
`TransactionTimeout` (default 10 seconds). Error strings still say
`PostgreSQL BEGIN TRANSACTION failed` (and the matching elapsed-time
message) because the code path is the PostgreSQL engine.

## Migrations (Helium)

Same runner and typical payload (`PAYLOAD:acuranzo+courses+argent`).
The dedicated test is test 38, not test 32. Filter independently
with `HYDROGEN_ENGINES`: including `postgresql` does not enable
the YugabyteDB test, and including `yugabytedb` does not enable
test 32.

## Known limitations

- The C registry does not accept `yugabytedb` or `yugabyte` as
  `Engine`/`Type`. This is a real code limitation, documented here,
  not fixed in this docs pass.
- No `YUGABYTE_DB_TYPE` read in C; only JSON substitution.
- [SECRETS.md](/docs/H/SECRETS.md) lists the `YUGABYTE_DB_*` names.
- Metrics helpers that count engines
  (`database_engine_metrics.c`) treat `postgresql` and `postgres`
  as PostgreSQL; they have no `yugabytedb` branch.
- Trailing-whitespace trimming is unconditional on this query path.

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 38](/docs/H/tests/test_38_yugabytedb_migrations.md) (`tests/test_38_yugabytedb_migrations.sh`) |
| Typical config | `tests/configs/hydrogen_test_38_yugabytedb.json` (also `hydrogen_test_30_yugabytedb.json` and other `*yugabytedb.json` configs) |
| Engine filter | `HYDROGEN_ENGINES` — `yugabytedb` is a canonical name. Alias `yugabyte` → `yugabytedb`. Unset or empty enables every engine, including this test. |

Test 38 ends early with a skip message when `yugabytedb` is not in
a non-empty `HYDROGEN_ENGINES` list.

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `Database engine not available` then a line `yugabytedb` | `Engine` resolved to `yugabytedb`, which is not in `database_get_engine_interface()`. | Change the substituted `Engine` value to `postgresql` or `postgres`. Keep `YUGABYTE_DB_HOST` and the other target variables pointed at the YugabyteDB cluster. |
| `Failed to load libpq library` | Same as PostgreSQL: libpq is missing from the loader path. | Install libpq; see [postgresql.md](/docs/H/database/postgresql.md). |
| `No-Go: Missing required fields …` | Host/Port/Database/User/Pass not set after substitution. | Define the `YUGABYTE_DB_*` names listed above (values not documented here). |
| `PostgreSQL BEGIN TRANSACTION failed` against a YugabyteDB server | The PostgreSQL engine issued `BEGIN` and the server rejected it or the session was dead. | Check YugabyteDB/YSQL logs and connectivity; the log prefix is expected. |
| Test 38 skipped: `… is not in HYDROGEN_ENGINES` | The filter list omitted `yugabytedb`. | Add `yugabytedb` to the list, or leave the variable unset to run every engine. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [PostgreSQL engine guide](/docs/H/database/postgresql.md) — shared client path
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Parameter binding](/docs/H/database/PARAMETER_BINDING.md)
- [Test 38](/docs/H/tests/test_38_yugabytedb_migrations.md)
- [FAQ](/docs/H/core/reference/faq.md) · [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
