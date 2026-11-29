# SQLite Engine Guide

Hydrogen's SQLite engine lives in `src/database/sqlite/` and is
selected when `Engine` (or legacy `Type`) is `sqlite`. It is the
only engine that does not require `Host`, `Port`, `User`, or
`Pass`. The `Database` key is a filesystem path to a database
file, and that file must already exist when launch validates the
connection.

## What this engine is for

`database_get_engine_interface("sqlite")` returns the
`DB_ENGINE_SQLITE` interface
([`src/database/sqlite/interface.c`](/elements/001-hydrogen/hydrogen/src/database/sqlite/interface.c)).
This is the usual choice for local development, tests that should
not need a server, and fixtures that live under
`tests/artifacts/`.

## Connection configuration

Shared `Databases` keys are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md).

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Name` | string | none | 1–64 characters. |
| `Enabled` | boolean | false if omitted | Disabled connections are not started. |
| `Engine` / `Type` | string | none | Must be `sqlite`. `Engine` is preferred. |
| `Database` | string | none | **Required.** Path to the `.sqlite` file. Launch uses `access(…, F_OK)`. If the file exists: `Go: SQLite database file "…" found`. If not: `No-Go: SQLite database file "…" not found`. Hydrogen does not create a missing file during this check. |
| `Host`, `Port`, `User`, `Pass` | — | unused | Not required for SQLite. Do not put a server password here. |
| `AutoMigration`, `TestMigration`, `Migrations` | as in [DATABASES.md](/docs/H/DATABASES.md) | | Same Helium payload mechanism as the other engines. |
| `StmtCache` | integer | `1000` | Prepared-statement cache size. |
| `TransactionTimeout` | integer (seconds) | `10` | Values `<= 0` become 10. |

Test 34 uses a repo-relative path and does not introduce a SQLite
path environment variable:

`tests/artifacts/database/sqlite/hydrotst.sqlite`

### Worked example

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "Hydrotst",
        "Enabled": true,
        "Engine": "sqlite",
        "Database": "tests/artifacts/database/sqlite/hydrotst.sqlite",
        "AutoMigration": true,
        "Migrations": "PAYLOAD:acuranzo+courses+argent",
        "StmtCache": 1000,
        "TransactionTimeout": 10
      }
    ]
  }
}
```

This matches the shape of `tests/configs/hydrogen_test_34*.json`.
The path is resolved from the process working directory (normally
the Hydrogen repo root in tests).

## Client library and dependencies

`dlopen` order:

1. `libsqlite3.so.0`
2. `libsqlite3.so`

Failure: `Failed to load libsqlite3 library`. Missing symbols:
`Failed to load all required libsqlite3 functions`.

After the file is opened, the engine enables WAL when it can
(`PRAGMA journal_mode = WAL`) with retries if another process holds
the lock. If WAL cannot be enabled it logs
`SQLite WAL mode unavailable for %s (concurrent access may be limited)`
and continues.

It also tries to load three extensions from fixed paths:

| Path | Purpose | Failure log |
| --- | --- | --- |
| `/usr/local/lib/crypto.so` | `crypto_decode()` | `Failed to load crypto.so library from %s` |
| `/usr/local/lib/brotli_decompress.so` | brotli decompress for large migration strings | `Failed to load brotli_decompress.so library from %s` |
| `/usr/local/lib/convert_tz.so` | `CONVERT_TZ()` | `Failed to load convert_tz.so library from %s` (connect still continues) |

A later `sqlite3_load_extension` failure logs
`Failed to load crypto/brotli/convert_tz extension into SQLite (result=%d)`.

## Type mappings and quirks

Named parameters become `?` placeholders (`DB_ENGINE_SQLITE`).
Binding uses `sqlite3_bind_text` / `bind_int` / `bind_double` /
`bind_null`. See
[PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) and
[PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md).

SQLite is typeless compared with the server engines. Values that
are integers on PostgreSQL may arrive as text here unless the
binder and the SQL agree. Prefer explicit typenames in QueryRef
parameters.

The file is a shared artifact: WAL helps readers and writers
coexist, but a leftover lock or a missing file will still fail
launch or queries.

## Prepared statements

`sqlite3_prepare_v2` / `sqlite3_step` / `sqlite3_reset` in
`src/database/sqlite/prepared.c`. Cache size is `StmtCache`
(default 1000).

## Transactions

SQLite does not implement SQL-92 isolation levels the same way a
server engine does. `sqlite_begin_transaction` maps the request to
a `BEGIN` type:

| Requested isolation | SQL issued |
| --- | --- |
| `DB_ISOLATION_READ_UNCOMMITTED` | `BEGIN DEFERRED;` |
| `DB_ISOLATION_READ_COMMITTED` | `BEGIN DEFERRED;` |
| `DB_ISOLATION_REPEATABLE_READ` | `BEGIN IMMEDIATE;` |
| `DB_ISOLATION_SERIALIZABLE` | `BEGIN EXCLUSIVE;` |
| default | `BEGIN DEFERRED;` |

Timeouts log `SQLite BEGIN TRANSACTION execution time exceeded %d seconds`.
A failed begin logs `SQLite BEGIN TRANSACTION failed`.
`TransactionTimeout` defaults to 10 seconds.

## Migrations (Helium)

Same runner and typical payload
(`PAYLOAD:acuranzo+courses+argent`). The SQLite brotli extension
is what makes large compressed theme/CSS strings insertable.
Dedicated test: test 34.

## Known limitations

- The database *file must exist* at launch validation. Creating it
  first (or restoring a fixture) is an operator responsibility.
- Extension paths are hard-coded under `/usr/local/lib/`. A
  different prefix will log the load failures above.
- `database_add_database()` skips the host ping for SQLite.
- Concurrent writers without WAL are limited; the engine tries to
  turn WAL on but will proceed if it cannot.

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 34](/docs/H/tests/test_34_sqlite_migrations.md) (`tests/test_34_sqlite_migrations.sh`) |
| Typical config | `tests/configs/hydrogen_test_34*.json` |
| Engine filter | `HYDROGEN_ENGINES` — canonical name `sqlite`. No alias. Some later tests (for example test 46) soft-skip a SQLite full-fixture check when `sqlite` is not in the list. |

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `No-Go: SQLite database file "…" not found` | `Database` path does not exist at validation time. | Create or copy the file first; check the working directory. |
| `No-Go: Missing required field "Database"` | The path key is absent. | Set `Database`. |
| `Failed to load libsqlite3 library` | `libsqlite3.so.0` / `libsqlite3.so` not on the loader path. | Install libsqlite3. |
| `Failed to load crypto.so library from /usr/local/lib/crypto.so` (and the brotli/convert_tz equivalents) | The optional/required UDF `.so` is missing from that exact path. | Install the project's SQLite extensions to `/usr/local/lib/`. Migrations that need decompress or `crypto_decode` will fail without them. |
| `SQLite WAL mode unavailable for …` | Another process held the lock, or the filesystem cannot use WAL. | Close other connections; avoid network filesystems that cannot host a WAL sidecar. |
| `SQLite BEGIN TRANSACTION failed` | `BEGIN …` was rejected (locked file, corrupt DB, or closed handle). | Check `sqlite3_errmsg` in surrounding logs; confirm no stale lock. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Parameter binding](/docs/H/database/PARAMETER_BINDING.md)
- [Test 34](/docs/H/tests/test_34_sqlite_migrations.md)
