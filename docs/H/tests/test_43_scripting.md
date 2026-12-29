# Test 43: Scripting Subsystem — End-to-End Validation

## Overview

The [`test_43_scripting.sh`](/elements/001-hydrogen/hydrogen/tests/test_43_scripting.sh) script provides black-box testing for the Lua Scripting subsystem. It validates the complete Orchestrator lifecycle across all seven supported database engines, including Orchestrator startup, scheduled job execution, and clean shutdown.

## Purpose

This script validates:

- Orchestrator loading from the `scripts` table
- Database connectivity for script execution
- Scoreboard job tracking and completion
- One-shot data-plane probes: `H.query` / `H.wait` / `H.query_sync` / `H.altquery`
- One-shot mail/notify probes: `H.mail.send` / `send_sync` (freeform) and `H.notify.send_sync` (permanent deferred-error shim) when Mail Relay is enabled
- One-shot HTTP probes: `H.http.get` / `H.wait`, `H.http.get_sync`, and `H.http.post_sync` against this process's WebServer (`HYDROGEN_HTTP_PROBE_BASE`)
- One-shot scoreboard probes: `H.scoreboard.get` / `cancel` (plus list/submit on the tick path)
- One-shot LLM probes: `H.llm.list_sync`, `H.llm.list` + `H.wait`, and `H.llm.call` + `H.wait` against `tests/lib/mock_llm` when available (`HYDROGEN_LLM_PROBE_MODEL`, SQLite endpoint rewrite)
- One-shot system probes: `H.system.*`, `H.gc.*`, `H.log.trace` / `debug` / `fatal`
- One-shot helper probe on the SQLite-seeded Orchestrator: `H.json`, `H.str`, `H.crypto`, `H.uuid`, and `H.time`
- One-shot host-API error handles: missing `H.query` / `H.altquery` / `H.authquery` / `H.http` args, bad JWT, typed query params
- Clean shutdown with Lua state cleanup
- Graceful handling of disabled or missing Orchestrator rows

## Test Configuration

- **Test Name**: Scripting End-to-End
- **Test Abbreviation**: SCR
- **Test Number**: 43
- **Version**: 2.7.0

## Test Architecture

### Phases Covered

| Phase | Description | Test Focus |
|-------|-------------|------------|
| Phase 11f | Real Orchestrator DB load | Orchestrator loads from `scripts` table via QueryRef #087 |
| Phase 11g | DB-backed `require` | Orchestrator can require modules from database |
| Phase 12 | Waiter signaling | Jobs complete and signal waiters |
| Phase 13 | Query functions | `H.query` / `H.altquery` can run from Orchestrator |
| Phase 16 | HTTP calls | `H.http.get/post` work from Orchestrator |
| Phase 17 | Async HTTP | Background HTTP worker pool functions |
| Phase 11 | Scoreboard host API | `H.scoreboard.get` / `cancel` / list / submit |
| Phase 18 | LLM calls | `H.llm.list_sync` + `H.llm.call` via mock LLM (SQLite) |
| Phase 6 | System / GC / log | `H.system.*`, `H.gc.*`, `H.log.trace` / `debug` / `fatal` |
| Phase 13 | Query error handles | Missing args, empty DB name, `H.authquery` bad JWT |

### Configuration Files

The test uses 14 configuration files, two per engine (with/without `DefaultDatabase`):

- `hydrogen_test_43_scripting_postgres.json` and `hydrogen_test_43_scripting_postgres_no_default.json`
- `hydrogen_test_43_scripting_mysql.json` and `hydrogen_test_43_scripting_mysql_no_default.json`
- `hydrogen_test_43_scripting_sqlite.json` and `hydrogen_test_43_scripting_sqlite_no_default.json`
- `hydrogen_test_43_scripting_db2.json` and `hydrogen_test_43_scripting_db2_no_default.json`
- `hydrogen_test_43_scripting_mariadb.json` and `hydrogen_test_43_scripting_mariadb_no_default.json`
- `hydrogen_test_43_scripting_firebird.json` and `hydrogen_test_43_scripting_firebird_no_default.json`
- `hydrogen_test_43_scripting_yugabytedb.json` and `hydrogen_test_43_scripting_yugabytedb_no_default.json`

### Port Assignment

All test configs use dedicated ports in the `1543x` / `1544x` range. These ports are below Linux's default ephemeral client-port range (`32768-60999`), preventing unrelated full-suite connections from temporarily occupying a Test 43 listener port.

| Engine | With DefaultDB | Without DefaultDB |
|--------|----------------|-------------------|
| PostgreSQL | 15430 | 15440 |
| MySQL | 15431 | 15441 |
| SQLite | 15432 | 15442 |
| DB2 | 15433 | 15443 |
| MariaDB | 15434 | 15444 |
| Firebird | 15435 | 15445 |
| YugabyteDB | 15436 | 15446 |

## Test Subtests

### Subtest 1: Orchestrator Starts and Runs

1. Start Hydrogen with scripting enabled and a real database
2. Wait for `"READY FOR REQUESTS"` in the log
3. Assert the log contains `"Orchestrator: started Orchestrators.Orchestrator"`
4. Assert the log contains `"Orchestrator: started"` (Lua-side)
5. Assert at least one `"Orchestrator: tick"` line appears
6. Assert no `"Orchestrator: failed"` or `"Lua error"` markers

### Subtest 2: Clean Shutdown

1. Send SIGTERM to the Hydrogen process
2. Assert the process exits within 15 seconds
3. Assert the log contains `"Orchestrator: destroyed"`
4. Assert the log contains `"Orchestrator: shutdown requested"`

### Subtest 3: Orchestrator Row Disabled

1. Update the `scripts` row to `status = Disabled` via direct database update
2. Restart Hydrogen
3. Wait for `READY FOR REQUESTS`
4. Assert the log contains `"continuing without one"`
5. Send SIGTERM, assert clean shutdown
6. Restore the row to `Enabled` at teardown

### Subtest 4: No DefaultDatabase Configured

1. Use the `_no_default.json` config variant
2. Restart Hydrogen
3. Wait for `READY FOR REQUESTS`
4. Assert the log contains `"using the single configured database"` (fallback) or `"no DefaultDatabase configured"`
5. Send SIGTERM, assert clean shutdown

## Lua helper probe

SQLite and SQLite (no default DB) reseed `Orchestrators.Orchestrator` from [`orchestrator.lua`](/elements/001-hydrogen/hydrogen/src/scripting/orchestrator.lua) before launch. Those two runs fail unless the log contains `Orchestrator: helpers_probe ok`. The other engines keep the scripts-table copy and are not scored on this line.

The probe logs that line only when every check matches:

- `H.json.encode(H.json.array({}))` is `[]`, and decode/encode round-trips `[]`, `{}`, and `null`
- `H.str.fold_accents("Émile François Müller")` is `emile francois muller`
- `H.str.html_escape` of `Tom & Jerry's <b>"show"</b>` is `Tom &amp; Jerry&#39;s &lt;b&gt;&quot;show&quot;&lt;/b&gt;`
- `H.crypto.sha256_hex("abc")`, `H.crypto.hmac_sha256_hex("key", fox)`, and `H.crypto.base64_encode` / `base64_decode` of `hello` match the known vectors
- `H.uuid.v4()` is 36 lowercase hex characters, version nibble `4`, variant nibble `8`, `9`, `a`, or `b`
- `H.time.format_tz(1579118400, "America/Vancouver", "%Y-%m-%dT%H:%M:%S%z")` is `2020-01-15T12:00:00-0800`, and `H.time.parse_iso` of that string returns `1579118400`

## Expected Results

- All 14 engine/variant runs complete the full Orchestrator lifecycle
- Each run produces `LIFECYCLE_COMPLETE` result
- No memory leaks (verified by Test 11)
- Scoreboard is visible via authenticated `/api/system/info` endpoint

## Test Endpoints

This test does not use REST endpoints directly; it validates the Scripting subsystem through:

- Database `scripts` table for Orchestrator source
- Scoreboard for job tracking
- System logs for lifecycle verification

## Diagnostic Output

- **Server logs**: Located in `logs/test_43_scripting_<engine>.log`
- **Result files**: `results/test_43_<engine>_<variant>.result` with `LIFECYCLE_COMPLETE` or `FAILFAST`
- **SQLite artifact**: `tests/artifacts/database/sqlite/scripting_t43.sqlite` (optional, for fresh DB runs)

## Integration

This test is part of the Hydrogen test suite and runs automatically with:

```bash
# Run this specific test
./tests/test_43_scripting.sh

# Run as part of full test suite
./tests/test_00_all.sh
```

## Related Documentation

- [LUA_PLAN_COMPLETE.md](/docs/H/plans/complete/LUA_PLAN_COMPLETE.md) - Scripting implementation roadmap
- [lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md) - Lua host API reference
- [Scripting README](/docs/H/core/subsystems/scripting/README.md) - Subsystem overview
- [TESTING.md](/docs/H/tests/TESTING.md) - Test framework overview
- [test_40_auth.md](/docs/H/tests/test_40_auth.md) - Parallel auth test structure

## Configuration Notes

### Required Database State

The test assumes the database has been migrated with scripts 1201-1210:

- `scripts` table with `Orchestrators.Orchestrator` row
- Lookup #061 (Script Types: orchestrator=0, script=1, snippet=2)
- Lookup #062 (Script Status: disabled=0, enabled=1)

If migrations are missing, the test will `FAILFAST` with a clear message.

### Single-Database Fallback

When `DefaultDatabase` is not configured but exactly one database is configured, the Orchestrator uses that database automatically. This allows the "without DefaultDatabase" variants to exercise the fallback path.

## Known Limitations

- Fresh SQLite databases may take >5 minutes for migrations on first run
- The 6 external engine databases (PostgreSQL, MySQL, etc.) require the scripting migrations to be applied
- Test uses the shared `hydrodemo.sqlite` fixture; if it lacks scripting migrations, the test will fail fast
