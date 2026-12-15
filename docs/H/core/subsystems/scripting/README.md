# Scripting Subsystem

## What is the Scripting Subsystem?

The Scripting subsystem embeds a Lua 5.4 runtime inside Hydrogen and exposes a curated host API as the `H` global table to scripts. It is the in-server automation layer that turns Hydrogen into a programmable platform: scheduled jobs, event handlers, report writers, multi-stage workflows, simulations, and REST-triggered jobs all run as Lua scripts under the same host API.

The subsystem is named `Scripting` (not `Lua`) so the underlying engine can change without renaming the public surface. Lua is the initial and currently only engine.

## Why is it Important?

In a system that already exposes its capabilities over REST, the Scripting subsystem is what lets those capabilities be composed into long-running, stateful, server-side programs without leaving the server. It makes it possible to:

- **Run scheduled maintenance and queries** - Polling the database, cleaning up state, and producing periodic results without external schedulers
- **React to events from inside the server** - Log-driven handlers and notification triggers that fire as soon as the relevant event appears
- **Generate reports on demand** - Reporter-style scripts that pull data, transform it, and hand structured results back to the caller
- **Coordinate multi-stage workflows** - State machines with human gates, LLM calls, and external API calls, all running in one process with shared state
- **Run high-volume simulations** - Performance-sensitive work like Monte Carlo runs, where the script lives for a long time and the host needs to track its progress
- **Serve REST-triggered jobs that wait for results** - A job submitted over HTTP that the caller can block on, with progress, status, and final output

This subsystem makes Hydrogen a place where business logic can live in plain Lua, with the same database, HTTP, LLM, mail, and logging primitives available everywhere else in the server.

## Architecture in One Paragraph

The subsystem runs in two tiers. **Workers** each create a fresh `lua_State` for every job, run the job, then destroy the state — the same pattern the database migration engine has used safely for years, where each migration gets its own state compiled exactly once. **The Orchestrator** is one long-lived `lua_State` per server instance, configured by `config->scripting.orchestrator`, compiled once at subsystem launch, and torn down at landing. It owns the scheduling loop and the in-memory scoreboard that workers read and write.

## Status

The subsystem is being built in phases per the implementation plan. See the [`Scripting implementation plan`](/docs/H/plans/complete/LUA_PLAN_COMPLETE.md) for the phase list, current state, and decisions.

The current state of the host API (the `H.*` surface, async handle model, error convention, auth model) is recorded in [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md). That document is the authoritative reference for anyone writing Lua that runs in Hydrogen.

## Contents

- [LUA_GUIDE.md](/docs/H/LUA_GUIDE.md) - Human-oriented intro to Lua and practical Hydrogen scripting
- [LUA_FEATURES.md](/docs/H/LUA_FEATURES.md) - Pure Lua language features and standard library recipes
- [lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md) - The `H.*` host API reference

## Configuration

The `Scripting` configuration section is section `Q` of the Hydrogen configuration. It is **disabled by default**; enable it explicitly to use the subsystem.

### Configuration Options

| Option | Type | Default | Description |
|--------|------|---------|-------------|
| `Enabled` | boolean | `false` | Whether the scripting subsystem is enabled |
| `Orchestrator` | string | `"Orchestrators.Orchestrator"` | The `group.name` of the Orchestrator script to load from the `scripts` table |
| `WorkerCount` | integer | `2` | Number of worker threads for executing jobs |
| `HTTPWorkerCount` | integer | `4` | Number of HTTP worker threads for async HTTP fan-out |
| `DefaultDatabase` | string | `""` | Default database for `H.query`. If unset and exactly one DB is configured, that DB is used |
| `DefaultQueryTimeout` | integer | `30` | Default timeout in seconds for query/HTTP/LLM handles and service tokens |
| `DefaultHTTPTimeout` | integer | `30` | Default timeout in seconds for `H.http.get/post` |
| `DefaultMaxRuntime` | integer | `3600` | Default per-job max runtime in seconds |
| `InstructionHookInterval` | integer | `5000` | VM instructions between progress hook calls |
| `MemorySoftLimitKB` | integer | `32768` | Soft memory limit; logs warning + GC hint when exceeded |
| `MemoryHardLimitKB` | integer | `65536` | Hard memory limit; kills job when exceeded |
| `Sandbox.AllowOsTime` | boolean | `true` | Allow `os.time` and `os.date` |
| `Sandbox.AllowOsExecute` | boolean | `false` | Allow `os.execute`, `os.exit`, `os.remove` |
| `Sandbox.AllowIo` | boolean | `false` | Allow `io.*` library (file I/O) |
| `Sandbox.AllowDebug` | boolean | `false` | Allow `debug.*` library |
| `Sandbox.AllowLoadlib` | boolean | `false` | Allow `package.loadlib` / native module loading |
| `AllowDBModuleLoad` | boolean | `false` | Allow `require()` to load modules from the database |
| `ClientInvokeDefaultTimeout` | integer | `15` | Default wait timeout (seconds) for `POST /api/conduit/script` |
| `ClientInvokeMaxTimeout` | integer | `60` | Clamp ceiling for client `timeout_seconds` |
| `ClientInvokeMaxParamsBytes` | integer | `262144` | Max params JSON size (256 KiB) |
| `ClientInvokeMaxResultBytes` | integer | `104857600` | Max `H.set_result_json` body (100 MiB). A larger value does not raise the scoreboard ceiling. |

### Example Configuration

```json
{
  "Scripting": {
    "Enabled": true,
    "Orchestrator": "Orchestrators.Orchestrator",
    "DefaultDatabase": "Acuranzo",
    "WorkerCount": 4,
    "HTTPWorkerCount": 4,
    "DefaultQueryTimeout": 30,
    "DefaultHTTPTimeout": 30,
    "DefaultMaxRuntime": 3600,
    "MemorySoftLimitKB": 32768,
    "MemoryHardLimitKB": 65536,
    "Sandbox": {
      "AllowOsTime": true,
      "AllowOsExecute": false,
      "AllowIo": false,
      "AllowDebug": false,
      "AllowLoadlib": false
    },
    "AllowDBModuleLoad": true
  }
}
```

## Operational Notes

### Enabling Scripting

1. Set `Scripting.Enabled = true` in your configuration
2. Set `Scripting.DefaultDatabase` to a configured database name (or ensure exactly one database is configured)
3. Ensure the `scripts` table exists in your database with at least an `Orchestrators/Orchestrator` row (migrations 1201-1210)
4. Restart Hydrogen

### Orchestrator

The Orchestrator is a long-running Lua script that runs in its own `lua_State`. It is loaded from the `scripts` table at the `group/script_name` specified by `config->scripting.Orchestrator`. The default `Orchestrators.Orchestrator` row is seeded by migration 1210.

The Orchestrator should check `H.shutdown_requested()` on every iteration of its main loop and exit cleanly when it returns `true`. Use `H.sleep(ms)` to wait between iterations.

### Job Execution

Workers execute jobs from the scoreboard. Jobs are submitted via:

- **Client REST (JWT):** `POST /api/conduit/script` with `script` (`Group.Name`),
  `params`, optional `wait` / `timeout_seconds`. Only rows with
  `scripts.invokable = 1` are callable. See
  [script.md](/docs/H/api/conduit/script.md).
- `H.scoreboard.submit({ script_name = "...", params_json = "..." })`
- Direct database insertion into the `scripts` table (for scheduled jobs)

Each job runs in a fresh `lua_State` with its own sandbox. Workers inject the
job's params JSON as a global `params` table. Client scripts return SPA-facing
bodies with `H.set_result_json(table)`. Workers are automatically recycled;
`lua_State`s are not reused.

### Monitoring Jobs

Jobs are tracked in the scoreboard and can be queried via:

- Client REST: `GET /api/conduit/script/{job_id}` (submitting `sub` only)
- Authenticated REST: `GET /api/system/info` returns `scripting` block with job
  details (**without** `result_json` bodies)
- Lua: `H.scoreboard.list()` and `H.scoreboard.get(job_id)` (includes
  `result_json` when set)

### Timeouts and Limits

- **Query timeout**: `H.wait` deadline matches the handle's creation timeout
- **Max runtime**: Jobs exceeding `DefaultMaxRuntime` are killed
- **Memory limits**: Soft limit logs warning + GC hint; hard limit kills the job
- **Kill requests**: External kill requests are respected via `H.scoreboard.cancel(job_id)`

### Shutdown

The subsystem follows Hydrogen's launch/landing lifecycle:

1. Readiness check: Reports "No-Go" if scripting is disabled
2. Launch: Creates scoreboard, worker pool, HTTP pool; loads Orchestrator after DB ready
3. Landing: Signals Orchestrator to stop, drains workers and HTTP pool, destroys scoreboard

Clean shutdown is verified by Test 11 with ASAN.

## Related Documentation

- [LUA_GUIDE.md](/docs/H/LUA_GUIDE.md) - Intro to Lua and writing scripts against the `H` API
- [LUA_FEATURES.md](/docs/H/LUA_FEATURES.md) - Pure Lua language features and standard library recipes
- [lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md) - The `H.*` host API reference
- [LUA_PLAN_COMPLETE.md](/docs/H/plans/complete/LUA_PLAN_COMPLETE.md) - Implementation roadmap and phase details
- [LUA_CLIENT_COMPLETE.md](/docs/H/plans/complete/LUA_CLIENT_COMPLETE.md) - Client REST script invoke
- [script.md](/docs/H/api/conduit/script.md) - `POST/GET /api/conduit/script` contract
- [Test 46 conduit script](/docs/H/tests/test_46_conduit_script.md) - Blackbox invoke
- [/docs/H/tests/TESTING.md](/docs/H/tests/TESTING.md) - Testing framework overview
- [/docs/H/tests/TESTING_UNITY.md](/docs/H/tests/TESTING_UNITY.md) - Unity unit test documentation