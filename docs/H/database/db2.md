# DB2 Engine Guide

Hydrogen talks to IBM Db2 through the CLI/ODBC library in
`src/database/db2/`. It is a distinct engine (`Engine` = `db2`,
`DB_ENGINE_DB2`) and must not be confused with the MSSQL ODBC
path, even though both use an ODBC-shaped API.

## What this engine is for

`database_get_engine_interface("db2")` returns the interface
registered in
[`database_engine_registry.c`](/elements/001-hydrogen/hydrogen/src/database/database_engine_registry.c)
and implemented in
[`src/database/db2/interface.c`](/elements/001-hydrogen/hydrogen/src/database/db2/interface.c).
The Hydrotst schema in tests is the usual lab database for this
engine.

## Connection configuration

Shared `Databases` keys are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md).
Required when enabled: `Database`, `Host`, `Port`, `User`, `Pass`,
and `Engine`/`Type` equal to `db2`.

| Key | Type | Typical source (name only) |
| --- | --- | --- |
| `Engine` | string | `${env.HYDROTST_DB_TYPE}` — must resolve to `db2`. |
| `Database` | string | `${env.HYDROTST_DB_NAME}` |
| `Host` | string | Test 35 uses the literal `localhost` (no `HYDROTST_DB_HOST` in that config). |
| `Port` | number/string | Test 35 uses `55555` (no `HYDROTST_DB_PORT` in that config). |
| `User` | string | `${env.HYDROTST_DB_USER}` |
| `Pass` | string (sensitive) | `${env.HYDROTST_DB_PASS}` |

[SECRETS.md](/docs/H/SECRETS.md) documents the Hydrotst variable
names (`HYDROTST_DB_NAME`, `HYDROTST_DB_USER`, `HYDROTST_DB_PASS`,
`HYDROTST_DB_TYPE`).

### Worked example

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "Hydrotst",
        "Enabled": true,
        "Engine": "${env.HYDROTST_DB_TYPE}",
        "Database": "${env.HYDROTST_DB_NAME}",
        "Host": "localhost",
        "Port": 55555,
        "User": "${env.HYDROTST_DB_USER}",
        "Pass": "${env.HYDROTST_DB_PASS}",
        "AutoMigration": true,
        "Migrations": "PAYLOAD:acuranzo+courses+argent",
        "StmtCache": 1000,
        "TransactionTimeout": 10
      }
    ]
  }
}
```

This matches the shape of `tests/configs/hydrogen_test_35_db2.json`.

## Client library and dependencies

`load_libdb2_functions()` `dlopen`s, in order:

1. `libdb2.so`
2. `libdb2.so.1`

Failure: `Failed to load libdb2 library`. Missing symbols:
`Failed to load all required libdb2 functions`. You need the IBM
Db2 client CLI libraries on the Hydrogen host, plus a reachable
Db2 server (or local instance) at `Host`/`Port`.

## Type mappings and quirks

Named parameters become `?` placeholders (`DB_ENGINE_DB2`).
Helpers live in `src/database/db2/query_helpers.c`. See
[PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) and
[PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md).

A documented Db2 limitation drives the shared migration encoding
pipeline: the Db2 parser rejects SQL statements whose text is
larger than 32 KB when first analyzed. There is no such limit when
values are passed as parameters. Helium therefore brotli-compresses
and Base64-encodes Lua strings longer than 1,000 characters, and
Hydrogen uses a Db2 brotli UDF to unpack them. See
[DATABASES.md](/docs/H/DATABASES.md).

## Prepared statements

CLI `SQLPrepare` / `SQLExecute` / `SQLBindParameter` in
`src/database/db2/prepared.c`. Cache size is `StmtCache`
(default 1000).

## Transactions

Transactions are connection-scoped via `SQLEndTran` (`SQL_COMMIT`
/ `SQL_ROLLBACK`) in `src/database/db2/transaction.c`. A failed
commit logs `DB2 SQLEndTran commit failed`; a failed rollback
logs `DB2 SQLEndTran rollback failed`. `TransactionTimeout`
defaults to 10 seconds (the connection-level timeout is what
bounds these calls).

`database_engine_execute` has a DB2-specific branch in
`database_engine.c` (alongside MSSQL) for engine behavior that
cannot be fully genericized — if a query fails in a surprising
way, check that path before assuming a generic bug.

## Migrations (Helium)

`AutoMigration` plus `Migrations` (typically
`PAYLOAD:acuranzo+courses+argent`). Dedicated test: test 35.
The 32 KB statement-text limit is the reason large theme/CSS
blocks must go through the brotli UDF path; a raw oversized
`INSERT` will fail in the Db2 parser.

## Known limitations

- 32 KB SQL text limit at parse time (see above).
- `Engine` must be exactly `db2` (case-sensitive `strcmp`).
- Test 35 hard-codes host and port; copying that config to
  another machine without editing `Host`/`Port` will miss the
  server.
- CLI libraries are heavy and version-sensitive; a symbol-load
  failure usually means a mismatched client install, not a JSON typo.

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 35](/docs/H/tests/test_35_db2_migrations.md) (`tests/test_35_db2_migrations.sh`) |
| Typical config | `tests/configs/hydrogen_test_35_db2.json` |
| Engine filter | `HYDROGEN_ENGINES` — canonical name `db2`. No alias. |

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `Failed to load libdb2 library` | `libdb2.so` / `libdb2.so.1` not on the loader path. | Install the Db2 client; adjust the loader path (do not dump its value). |
| `Failed to load all required libdb2 functions` | Library found, symbols missing. | Align the client version with what the engine expects. |
| `Database engine not available` | `Engine` is not `db2`. | Set `HYDROTST_DB_TYPE` so it substitutes to `db2`. |
| `No-Go: Missing required fields …` | Database/Host/Port/User/Pass missing. | Set the Hydrotst keys; do not omit Host/Port just because they are literals in the test config. |
| `DB2 SQLEndTran commit failed` / `rollback failed` | CLI transaction end failed. | Check the connection, open statement handles, and Db2 diagnostics in adjacent log lines. |
| Migration fails on a large `INSERT` around 32 KB | Hit the parser text limit. | Confirm the brotli UDF is installed and that the payload used the compressed encoding. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [SECRETS.md](/docs/H/SECRETS.md) (Hydrotst names)
- [Test 35](/docs/H/tests/test_35_db2_migrations.md)
