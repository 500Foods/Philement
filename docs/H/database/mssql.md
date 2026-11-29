# Microsoft SQL Server Engine Guide

Hydrogen talks to SQL Server through unixODBC and Microsoft ODBC
Driver 18, implemented in `src/database/mssql/`. `Engine` must be
`mssql` (`DB_ENGINE_MSSQL`). This is not the Db2 CLI engine, even
though both use an ODBC-shaped API and prefixed function pointers
(`mssql_SQL*` vs `SQL*`) to avoid collisions.

The engine description string in `mssql.c` is
`Microsoft SQL Server 2022 Linux (unixODBC + ODBC Driver 18)`.

## What this engine is for

`database_get_engine_interface("mssql")` returns the interface in
[`src/database/mssql/interface.c`](/elements/001-hydrogen/hydrogen/src/database/mssql/interface.c).
Use this for SQL Server (including the 2022 Linux container used
in tests).

## Connection configuration

Shared `Databases` keys are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md).
Required when enabled: `Database`, `Host`, `Port`, `User`, `Pass`,
and `Engine`/`Type` equal to `mssql`.

| Key | Type | Typical source (name only) |
| --- | --- | --- |
| `Engine` | string | `mssql` |
| `Host` | string | `${env.MSSQL_DB_HOST}` |
| `Port` | string | `${env.MSSQL_DB_PORT}` (the string builder defaults to 1433 if the parsed port is `<= 0`, but launch validation still requires the `Port` key). |
| `Database` | string | `${env.MSSQL_DB_NAME}` |
| `User` | string | `${env.MSSQL_DB_USER}` |
| `Pass` | string (sensitive) | Test 39 uses `${env.MSSQL_SA_PASSWORD}` (not `MSSQL_DB_PASS`). [SECRETS.md](/docs/H/SECRETS.md) also documents `MSSQL_SA_PASSWORD` and `MSSQL_TEST_DB`. |
| `Schema` | string | Optional. When set, `mssql_get_connection_string()` appends `SCHEMA=…` and strips any `SCHEMA=` already present in a provided string. Config `Schema` wins. |

Environment variable `MSSQL_ODBC_DRIVER` (name only) selects the
ODBC driver. If it is unset or empty, the default is
`ODBC Driver 18 for SQL Server`. If the value already includes
braces, it is used as-is; otherwise Hydrogen wraps it in `{…}`.

### Worked example

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "MSSQL",
        "Enabled": true,
        "Engine": "mssql",
        "Host": "${env.MSSQL_DB_HOST}",
        "Port": "${env.MSSQL_DB_PORT}",
        "Database": "${env.MSSQL_DB_NAME}",
        "User": "${env.MSSQL_DB_USER}",
        "Pass": "${env.MSSQL_SA_PASSWORD}",
        "AutoMigration": true,
        "Migrations": "PAYLOAD:acuranzo+courses+argent",
        "StmtCache": 1000,
        "TransactionTimeout": 10
      }
    ]
  }
}
```

This matches the shape of `tests/configs/hydrogen_test_39*.json`.

### Connection string

Built in
[`src/database/mssql/utils.c`](/elements/001-hydrogen/hydrogen/src/database/mssql/utils.c):

```text
DRIVER={ODBC Driver 18 for SQL Server};SERVER=<host>,<port>;DATABASE=<database>;UID=<user>;PWD=<pass>;
```

If the driver name contains `FreeTDS`, Hydrogen also appends
`TDS_VERSION=7.4;ClientCharset=UTF-8;` because FreeTDS defaults to
a single-byte client charset and `NVARCHAR` is fetched as
`SQL_C_CHAR`.

Logs mask `PWD=` with asterisks before printing
`MSSQL connecting with: …`. Do not bypass that by logging the raw
string yourself.

## Client library and dependencies

`dlopen` order:

1. `libodbc.so`
2. `libodbc.so.2`

Failure: `Failed to load libodbc library`. Missing symbols:
`Failed to load all required libodbc functions`. You also need the
named ODBC driver installed (Driver 18 by default, or whatever
`MSSQL_ODBC_DRIVER` names). Connect uses `SQLDriverConnect` with
`SQL_DRIVER_NOPROMPT`.

On a successful connect, the engine sets:

- Query timeout 30 seconds (`SQL_ATTR_QUERY_TIMEOUT`) — a failure
  logs `Failed to set query timeout` at ALERT
- Autocommit **off** (`SQL_AUTOCOMMIT_OFF`) so multi-statement
  LOAD/APPLY can roll back — failure logs
  `Failed to disable autocommit`
- Row array size 100 — failure logs `Failed to set row array size`

A failed `SQLDriverConnect` logs
`MSSQL connection failed: SQLDriverConnect returned %d` and
`MSSQL connection details: …` with the masked string, plus
diagnostic records when available.

## Type mappings and quirks

Named parameters become `?` placeholders. Helpers live in
`src/database/mssql/query_helpers.c` and `query_result.c`. See
[PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) and
[PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md).

SQL Server's CLR brotli assembly is **not** deployed in the
current project setup; COMPRESS macros for this engine stay unset
(see [DATABASES.md](/docs/H/DATABASES.md)). Plan migrations
accordingly: a payload that requires an in-database brotli UDF
will not have one here.

`database_engine_execute` has an MSSQL-specific branch (alongside
DB2) in `database_engine.c`.

## Prepared statements

ODBC `SQLPrepare` / `SQLExecute` / `SQLBindParameter` in
`src/database/mssql/prepared.c`. Cache size is `StmtCache`
(default 1000).

## Transactions

Autocommit is off on the connection. Begin/commit/rollback use
`SQLEndTran` (`SQL_COMMIT` / `SQL_ROLLBACK`) in
`src/database/mssql/transaction.c`. Failures log
`MSSQL SQLEndTran commit failed` or
`MSSQL SQLEndTran rollback failed` (the rollback path also logs
SQLSTATE, native error, and message when diagnostics are
available). `TransactionTimeout` defaults to 10 seconds.

## Migrations (Helium)

`AutoMigration` plus `Migrations` (typically
`PAYLOAD:acuranzo+courses+argent`). Dedicated test: test 39.
Remember the undeployed CLR/brotli limitation above.

## Known limitations

- Default constructed DSN does not add `Encrypt=` or
  `TrustServerCertificate=` keys. Driver 18 defaults may still
  require encryption settings in the driver or a custom
  connection string; this was not verified against every Driver 18
  default in this pass.
- CLR brotli assembly is not deployed.
- `Engine` must be exactly `mssql`.
- Test 39 uses `MSSQL_SA_PASSWORD` for `Pass`, not `MSSQL_DB_PASS`.

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 39](/docs/H/tests/test_39_mssql_migrations.md) (`tests/test_39_mssql_migrations.sh`) |
| Typical config | `tests/configs/hydrogen_test_39*.json` |
| Engine filter | `HYDROGEN_ENGINES` — canonical name `mssql`. No alias. |

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `Failed to load libodbc library` | `libodbc.so` / `libodbc.so.2` missing. | Install unixODBC. |
| `Failed to load all required libodbc functions` | unixODBC found, symbols missing. | Use a complete unixODBC install. |
| `MSSQL connection failed: SQLDriverConnect returned %d` | Driver connect failed (auth, host, driver name, TLS). | Read the following `MSSQL connection details` line (password already masked) and SQLSTATE diagnostics. Confirm `MSSQL_ODBC_DRIVER` names an installed driver. |
| `MSSQL connection failed: Unable to get connection string` | `mssql_get_connection_string()` returned NULL. | Check that the parsed config is populated. |
| `Failed to disable autocommit` | `SQLSetConnectAttr` for autocommit failed. | Multi-statement rollback may not work until this succeeds. |
| `MSSQL SQLEndTran rollback failed - SQLSTATE: …` | Rollback failed; diagnostics included. | Use the SQLSTATE/native error; a dead connection often appears here after a watchdog cancel. |
| `No-Go: Missing required fields …` | Database/Host/Port/User/Pass missing. | Define `MSSQL_DB_HOST`, `MSSQL_DB_PORT`, `MSSQL_DB_NAME`, `MSSQL_DB_USER`, and `MSSQL_SA_PASSWORD`. |
| `Database engine not available` | `Engine` is not `mssql` (for example `sqlserver`). | Use `mssql`. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [SECRETS.md](/docs/H/SECRETS.md) (MSSQL variable names)
- [Test 39](/docs/H/tests/test_39_mssql_migrations.md)
