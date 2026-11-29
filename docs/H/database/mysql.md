# MySQL Engine Guide

Hydrogen's MySQL engine is a first-class, separate implementation
under `src/database/mysql/`. It is not an alias of MariaDB. Use
this guide when the server is MySQL and `Engine` is `mysql`. For
MariaDB, see [mariadb.md](/docs/H/database/mariadb.md).

## What this engine is for

`database_get_engine_interface("mysql")` returns the interface
registered at `DB_ENGINE_MYSQL`
([`database_engine_registry.c`](/elements/001-hydrogen/hydrogen/src/database/database_engine_registry.c),
[`src/database/mysql/interface.c`](/elements/001-hydrogen/hydrogen/src/database/mysql/interface.c)).
The string `mariadb` does not select this engine, and this engine
loads `libmysqlclient`, not `libmariadb`.

## Connection configuration

Shared `Databases` keys are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md).
Per-connection keys match the common table in
[DATABASES.md](/docs/H/DATABASES.md). Required when enabled:
`Database`, `Host`, `Port`, `User`, `Pass`, and `Engine`/`Type`
equal to `mysql`.

| Key | Type | Typical substitution (name only) |
| --- | --- | --- |
| `Engine` | string | `${env.MYSQL_DB_TYPE}` — must resolve to `mysql`. |
| `Host` | string | `${env.MYSQL_DB_HOST}` |
| `Port` | string | `${env.MYSQL_DB_PORT}` (MySQL's well-known port is 3306; Hydrogen does not default it). |
| `Database` | string | `${env.MYSQL_DB_NAME}` |
| `User` | string | `${env.MYSQL_DB_USER}` |
| `Pass` | string (sensitive) | `${env.MYSQL_DB_PASS}` |

These names come from `tests/configs/hydrogen_test_33_mysql.json`.
They are distinct from `MARIADB_DB_*` and from the Canvas example
names (`CANVAS_DB_*`) documented in [SECRETS.md](/docs/H/SECRETS.md).

### Worked example

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "MySQL",
        "Enabled": true,
        "Engine": "${env.MYSQL_DB_TYPE}",
        "Host": "${env.MYSQL_DB_HOST}",
        "Port": "${env.MYSQL_DB_PORT}",
        "Database": "${env.MYSQL_DB_NAME}",
        "User": "${env.MYSQL_DB_USER}",
        "Pass": "${env.MYSQL_DB_PASS}",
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

`parse_connection_string()` understands `mysql://user:password@host:port/database`.
The engine itself connects with `mysql_real_connect` using the
structured `Host` / `Port` / `User` / `Pass` / `Database` fields,
not a URI, when going through `mysql_connect()` in
`src/database/mysql/connection.c`.

## Client library and dependencies

`load_libmysql_functions()` `dlopen`s, in order:

1. `libmysqlclient.so.21`
2. `libmysqlclient.so.18`
3. `libmysqlclient.so.20`
4. `libmysqlclient.so`

If all four fail: `Failed to load libmysqlclient library`. If the
library loads but a required symbol is missing:
`Failed to load all required libmysqlclient functions`. Install a
MySQL client package that provides libmysqlclient. A MariaDB-only
`libmariadb` install is not a substitute for this engine.

## Type mappings and quirks

Named parameters become `?` placeholders for `DB_ENGINE_MYSQL`
(`database_params.c`). Query helpers live in
`src/database/mysql/query_helpers.c`. See
[PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) and
[PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md).

Large Helium migration strings use the brotli-then-Base64 pipeline
and a MySQL brotli-decompress UDF (see [DATABASES.md](/docs/H/DATABASES.md)).

MySQL and MariaDB SQL dialects overlap but are not identical.
Write engine-specific SQL in migrations and queries when they
diverge; do not assume a MariaDB-tested statement will run here,
or the reverse.

## Prepared statements

The engine uses the libmysqlclient prepared-statement API
(`mysql_stmt_init`, `mysql_stmt_prepare`, `mysql_stmt_execute`)
in `src/database/mysql/prepared.c`. Cache size is `StmtCache`
(default 1000).

## Transactions

`mysql_begin_transaction` disables autocommit and issues
`START TRANSACTION`. Failures log `MySQL BEGIN TRANSACTION failed`
or `MySQL START TRANSACTION failed`. A timeout logs
`MySQL BEGIN TRANSACTION execution time exceeded %d seconds`.
Commit and rollback use `mysql_commit` / `mysql_rollback`.
`TransactionTimeout` defaults to 10 seconds.

## Migrations (Helium)

`AutoMigration` plus `Migrations` (typically
`PAYLOAD:acuranzo+courses+argent`) uses the shared migration
runner. The dedicated test is test 33.

## Known limitations

- Not interchangeable with the MariaDB engine or `libmariadb`.
- No first-class JSON keys for SSL, charset, or Unix socket path;
  behavior follows libmysqlclient defaults unless you extend the
  connection code (not documented as a supported JSON option).
- `Engine` must be exactly `mysql` (the C `strcmp` is
  case-sensitive). `HYDROGEN_ENGINES` filtering is
  case-insensitive; the runtime config is not.

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 33](/docs/H/tests/test_33_mysql_migrations.md) (`tests/test_33_mysql_migrations.sh`) |
| Typical config | `tests/configs/hydrogen_test_33_mysql.json` |
| Engine filter | `HYDROGEN_ENGINES` — canonical name `mysql`. No alias in `engine_utils.sh`. |

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `Failed to load libmysqlclient library` | None of the four `.so` names loaded. | Install libmysqlclient; do not expect `libmariadb` to satisfy this engine. |
| `Failed to load all required libmysqlclient functions` | Library found, symbols missing. | Use a complete client package, not a stub or mismatched ABI. |
| `Database engine not available` | `Engine` is not the string `mysql` (for example `MySQL`, `mariadb`, or an unresolved `${env.MYSQL_DB_TYPE}`). | Set `Engine` to `mysql`. |
| `No-Go: Missing required fields …` | One of Database/Host/Port/User/Pass is missing after substitution. | Define `MYSQL_DB_*` names listed above. |
| `MySQL START TRANSACTION failed` | The session could not begin a transaction. | Check server state, privileges, and that the connection is still up. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [MariaDB engine guide](/docs/H/database/mariadb.md) — different engine
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Parameter binding](/docs/H/database/PARAMETER_BINDING.md)
- [Test 33](/docs/H/tests/test_33_mysql_migrations.md)
