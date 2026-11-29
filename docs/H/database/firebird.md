# Firebird Engine Guide

Hydrogen talks to Firebird through libfbclient (`isc_*` API) in
`src/database/firebird/`. `Engine` must be `firebird`
(`DB_ENGINE_FIREBIRD`). The `Database` key is a database *path*
(or alias), not a catalog name in the PostgreSQL sense.

## What this engine is for

`database_get_engine_interface("firebird")` returns the interface
in [`src/database/firebird/interface.c`](/elements/001-hydrogen/hydrogen/src/database/firebird/interface.c).
Tests typically attach as `SYSDBA` to a file path provided by
`FIREBIRD_DB_PATH_TEST` (and `FIREBIRD_DB_PATH_DEMO` in some
configs). [SECRETS.md](/docs/H/SECRETS.md) also mentions
`FIREBIRD_DB_PATH` as deprecated, plus `FIREBIRD_DB_USER` and
`FIREBIRD_DB_PASS`. Test 37 uses the literal user `SYSDBA` and
`${env.FIREBIRD_SYSDBA_PASSWORD}` for `Pass`.

## Connection configuration

Shared `Databases` keys are in the
[Database Configuration Guide](/docs/H/core/reference/database_configuration.md).
Required when enabled: `Database`, `Host`, `Port`, `User`, `Pass`,
and `Engine`/`Type` equal to `firebird`.

| Key | Type | Typical source (name only) |
| --- | --- | --- |
| `Engine` | string | `firebird` |
| `Host` | string | Test 37 uses the literal `localhost`. |
| `Port` | number/string | Test 37 uses `3050` (Firebird's well-known port; Hydrogen does not default it in launch validation). |
| `Database` | string | `${env.FIREBIRD_DB_PATH_TEST}` (test) or `${env.FIREBIRD_DB_PATH_DEMO}` (demo). This is a filesystem path on the Firebird server, for example a `.fdb` file. |
| `User` | string | Test 37 uses `SYSDBA`. `FIREBIRD_DB_USER` is a documented alternative name. |
| `Pass` | string (sensitive) | `${env.FIREBIRD_SYSDBA_PASSWORD}` in test 37. |

### Worked example

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "Firebird",
        "Enabled": true,
        "Engine": "firebird",
        "Host": "localhost",
        "Port": 3050,
        "Database": "${env.FIREBIRD_DB_PATH_TEST}",
        "User": "SYSDBA",
        "Pass": "${env.FIREBIRD_SYSDBA_PASSWORD}",
        "AutoMigration": true,
        "Migrations": "PAYLOAD:acuranzo+courses+argent",
        "StmtCache": 1000,
        "TransactionTimeout": 10
      }
    ]
  }
}
```

This matches the shape of `tests/configs/hydrogen_test_37*.json`.

### Attach string (not a JDBC URI)

`isc_attach_database` does not use `host:port` with a colon
between host and port. In
[`src/database/firebird/connection.c`](/elements/001-hydrogen/hydrogen/src/database/firebird/connection.c)
Hydrogen builds:

- Remote (host not empty, not `localhost`): `host/port:/path` or
  `host:/path` if no port. If the path does not already start with
  `/`, a slash is inserted (`host/port:/path`). The code is careful
  not to produce `host/port://path`.
- Local (`localhost`, empty, or unset): a local path is used
  without the `host/port:` prefix when appropriate; non-local
  shapes still use `host/port:`.

A colon between host and port (`host:3050:/path`) is wrong for
this API.

## Client library and dependencies

`load_libfbclient_functions()` `dlopen`s, in order:

1. `libfbclient.so.2`
2. `libfbclient.so`
3. `libfbclient.so.40`
4. `libfbclient.so.30`

If none load, connect later fails with
`Firebird connection failed: libfbclient not available`
(the loader itself returns false without a separate
`Failed to load libfbclient library` line).

Wire encryption: before attach, Hydrogen tries to load
`libChaCha.so` because libChaCha's TomCrypt setup is not
thread-safe. One attach runs at a time (`firebird_attach_mutex`).
Search order:

1. `$FIREBIRD/plugins/libChaCha.so` if the environment variable
   `FIREBIRD` is set and non-empty (name only; do not log its
   value)
2. `/usr/lib64/firebird/plugins/libChaCha.so`
3. `/usr/lib/firebird/plugins/libChaCha.so`

The handle is deliberately left open (`dlclose` would rebind
symbols unsafely).

## Type mappings and quirks

Named parameters become `?` placeholders (`DB_ENGINE_FIREBIRD`).
Binding and result assembly are split across
`src/database/firebird/query_bind.c` and `query_result.c`. See
[PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) and
[PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md).

Firebird uses a UDR (not a scalar UDF in the PostgreSQL sense)
for brotli decompress of large migration strings.

`launch_database.c` has a Firebird-specific branch when starting
enabled `firebird` connections — if launch behaves differently
for this engine, start there.

## Prepared statements

Implemented in `src/database/firebird/prepared.c`. Cache size is
`StmtCache` (default 1000).

## Transactions

`src/database/firebird/transaction.c` calls
`isc_start_transaction`, `isc_commit_transaction`, and
`isc_rollback_transaction`. Comments in that file still mention
an earlier “Phase 6” plan to call `isc_start_transaction` and
note that a TPB may be built but not passed. The code *does* call
`isc_start_transaction_ptr` today; treat the Phase 6 wording as
a possibly stale comment (not changed in this docs pass) and
trust the function bodies when they disagree.

Watchdog cancel uses `fb_cancel_operation` and may log
`Firebird: requested cancel of in-flight query` or
`Firebird: fb_cancel_operation returned %d`.

## Migrations (Helium)

`AutoMigration` plus `Migrations` (typically
`PAYLOAD:acuranzo+courses+argent`). Dedicated test: test 37.
The Firebird UDR must be present for compressed theme/CSS
payloads.

## Known limitations

- Attach-string host/port separator is `/`, not `:`.
- ChaCha/wire-crypt plugin discovery is a short fixed path list
  plus optional `FIREBIRD`.
- `Engine` must be exactly `firebird`.
- Comments about Phase 6 / TPB may not match the current
  transaction body (noted, not fixed).

## Testing

| Item | Value |
| --- | --- |
| Migration test | [Test 37](/docs/H/tests/test_37_firebird_migrations.md) (`tests/test_37_firebird_migrations.sh`) |
| Typical config | `tests/configs/hydrogen_test_37*.json` |
| Engine filter | `HYDROGEN_ENGINES` — canonical name `firebird`. No alias. |

## Troubleshooting

| Symptom or log | What it usually means | What to do |
| --- | --- | --- |
| `Firebird connection failed: libfbclient not available` | None of the four `.so` names loaded. | Install libfbclient; check the loader path. |
| `Invalid parameters for Firebird connection` | `firebird_connect()` received a NULL or incomplete config. | Confirm the JSON keys survived substitution. |
| `Firebird health check failed` | Health query or attach state failed. | Check the database path, SYSDBA password name, and that the Firebird process is up. |
| `No-Go: Missing required fields …` | Database/Host/Port/User/Pass missing. | Set `FIREBIRD_DB_PATH_TEST` and `FIREBIRD_SYSDBA_PASSWORD` (names only). |
| Attach failures with a doubled slash or `host:3050:` | The attach string was built or copied in JDBC style. | Use `host/3050:/path/to/db.fdb`. |
| Wire encryption or first-attach hangs/crashes under threads | ChaCha plugin not preloaded, or a close/reopen rebound symbols. | Ensure `libChaCha.so` is in one of the search paths; do not `dlclose` it. |

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [SECRETS.md](/docs/H/SECRETS.md) (Firebird variable names)
- [Test 37](/docs/H/tests/test_37_firebird_migrations.md)
