# MariaDB Engine Guide

Hydrogen's MariaDB engine is a first-class, separate implementation
under `src/database/mariadb/`. It is not an alias of MySQL. Use
this guide when the server is MariaDB and `Engine` is `mariadb`.
For MySQL, see [mysql.md](/docs/H/database/mysql.md).

## What this engine is for

`database_get_engine_interface("mariadb")` returns the interface
registered at `DB_ENGINE_MARIADB`
([`database_engine_registry.c`](/elements/001-hydrogen/hydrogen/src/database/database_engine_registry.c),
[`src/database/mariadb/interface.c`](/elements/001-hydrogen/hydrogen/src/database/mariadb/interface.c)).
The string `mysql` does not select this engine. This engine loads
`libmariadb`, not `libmysqlclient`.

The two engines look similar — both use a MySQL-protocol C API
shape (`*_real_connect`, `*_query`, `*_stmt_*`, autocommit,
`START TRANSACTION`) — but they are compiled, registered, tested,
and packaged independently.

## Connection configuration

Shared `Databases` keys are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md).
Required when enabled: `Database`, `Host`, `Port`, `User`, `Pass`,
and `Engine`/`Type` equal to `mariadb`.

| Key | Type | Typical substitution (name only) |
| --- | --- | --- |
| `Engine` | string | `${env.MARIADB_DB_TYPE}` — must resolve to `mariadb`. |
| `Host` | string | `${env.MARIADB_DB_HOST}` |
| `Port` | string | `${env.MARIADB_DB_PORT}` (MariaDB often uses 3306, but Hydrogen does not default it, and a lab may use another port). |
| `Database` | string | `${env.MARIADB_DB_NAME}` |
| `User` | string | `${env.MARIADB_DB_USER}` |
| `Pass` | string (sensitive) | `${env.MARIADB_DB_PASS}` |

These names come from the MariaDB test configs (test 36). They are
not `MYSQL_DB_*`.

### Worked example

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "MariaDB",
        "Enabled": true,
        "Engine": "${env.MARIADB_DB_TYPE}",
        "Host": "${env.MARIADB_DB_HOST}",
        "Port": "${env.MARIADB_DB_PORT}",
        "Database": "${env.MARIADB_DB_NAME}",
        "User": "${env.MARIADB_DB_USER}",
        "Pass": "${env.MARIADB_DB_PASS}",
        "AutoMigration": true,
        "Migrations": "PAYLOAD:acuranzo+courses+argent",
        "StmtCache": 1000,
        "TransactionTimeout": 10
      }
    ]
  }
}
```

### Connection string

`parse_connection_string()` understands `mariadb://user:password@host:port/database`
as a distinct prefix from `mysql://`. Runtime connect goes through
`mariadb_connect()` and the libmariadb connect API using the
structured fields.

## Client library and dependencies

`load_libmariadb_functions()` `dlopen`s, in order:

1. `libmariadb.so.3`
2. `libmariadb.so`

Failure: `Failed to load libmariadb library`. Missing symbols:
`Failed to load all required libmariadb functions`. Install a
MariaDB client package that provides libmariadb. A MySQL-only
`libmysqlclient` install is not a substitute for this engine.

## Type mappings and quirks

Named parameters become `?` placeholders for `DB_ENGINE_MARIADB`.
Helpers live in `src/database/mariadb/query_helpers.c`. See
[PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) and
[PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md).

MariaDB and MySQL diverge in functions, JSON, CTEs, and type
details. Keep migrations and QueryRef SQL engine-specific when
they are not portable.

The shared brotli-then-Base64 migration pipeline applies; MariaDB
needs a working decompress path for large theme/CSS strings. See
[DATABASES.md](/docs/H/DATABASES.md).

## Prepared statements

libmariadb statement API in `src/database/mariadb/prepared.c`.
Cache size is `StmtCache` (default 1000).

## Transactions

`mariadb_begin_transaction` disables autocommit and issues
`START TRANSACTION`. Failures log `MariaDB BEGIN TRANSACTION failed`
or `MariaDB START TRANSACTION failed`. A timeout logs
`MariaDB BEGIN TRANSACTION execution time exceeded %d seconds`.
Commit and rollback use the libmariadb commit/rollback functions.
`TransactionTimeout` defaults to 10 seconds.

## Migrations (Helium)

`AutoMigration` plus `Migrations` (typically
`PAYLOAD:acuranzo+courses+argent`). Dedicated test: test 36.

## Known limitations

- Not interchangeable with the MySQL engine or `libmysqlclient`.
- No first-class JSON keys for SSL, charset, or Unix socket path.
- `Engine` must be exactly `mariadb` (`strcmp` is case-sensitive).

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 36](/docs/H/tests/test_36_mariadb_migrations.md) (`tests/test_36_mariadb_migrations.sh`) |
| Typical config | `tests/configs` MariaDB config used by test 36 |
| Engine filter | `HYDROGEN_ENGINES` — canonical name `mariadb`. No alias in `engine_utils.sh`. |

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `Failed to load libmariadb library` | Neither `libmariadb.so.3` nor `libmariadb.so` loaded. | Install libmariadb; do not expect `libmysqlclient` to satisfy this engine. |
| `Failed to load all required libmariadb functions` | Library found, symbols missing. | Use a complete MariaDB client package. |
| `Database engine not available` | `Engine` is not the string `mariadb` (for example `mysql` or an unresolved substitution). | Set `Engine` to `mariadb`. |
| `No-Go: Missing required fields …` | Database/Host/Port/User/Pass missing after substitution. | Define `MARIADB_DB_*` names listed above. |
| `MariaDB START TRANSACTION failed` | The session could not begin a transaction. | Check server state, privileges, and connection health. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [MySQL engine guide](/docs/H/database/mysql.md) — different engine
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Parameter binding](/docs/H/database/PARAMETER_BINDING.md)
- [Test 36](/docs/H/tests/test_36_mariadb_migrations.md)
