# State Management

Hydrogen does not have a `State` JSON section. “State” in this
codebase means process lifecycle: starting, running, stopping,
and the volatile flags that subsystems watch during shutdown.

## What exists in source

The Prometheus handler (and other shutdown-aware code) reads
process-wide flags such as `server_running`, `server_stopping`,
`web_server_shutdown`, `print_queue_shutdown`,
`log_queue_shutdown`, `mdns_server_system_shutdown`, and
`websocket_server_shutdown`. These are not configuration keys.
They are runtime signals so a subsystem can stop accepting work
and drain.

Startup is coordinated by the launch registry (Go/No-Go messages,
subsystem dependencies). See
[registry_subsystem.md](/docs/H/core/reference/launch/registry_subsystem.md).

Configuration that *influences* startup and shutdown timing:

| Key | Default | Role |
| --- | --- | --- |
| `Server.StartupDelay` | 5 seconds | Delay during startup (`config_server.c`). |
| `Print.Timeouts.ShutdownWaitMs` | 30000 | How long Print waits on shutdown (only relevant if Print is enabled). |
| `Databases` bootstrap and watchdog | see [database_configuration.md](/docs/H/core/reference/database_configuration.md) | Connection start, query cancel, and migration apply all happen in the start path when enabled. |
| `MailRelay.Queue.StaleTimeoutSeconds` | 300 | Stale outbound work, not process shutdown. |

Application *data* state lives in the databases you configure
(QueryRef data, OIDC storage, Mail Relay storage, and so on),
not in a built-in state machine section.

## Worked example (timing only)

```json
{
  "Server": {
    "StartupDelay": 5
  },
  "Print": {
    "Enabled": false,
    "Timeouts": {
      "ShutdownWaitMs": 30000
    }
  }
}
```

## Interactions

- **Monitoring.** `/api/system/health` remains a liveness check
  while flags still say the process is running;
  `/api/system/readiness` is the “safe to send traffic” check.
- **Databases.** Lead DQM queues are created at start and torn
  down at stop. In-flight queries may be cancelled by the
  watchdog or by engine `cancel_inflight` during shutdown.
- **Thread monitoring.** Shutdown is “ask threads to exit,” not
  a distributed consensus protocol.

## Pitfalls

- Looking for a `State` or `Shutdown` object in `hydrogen.json`
  and assuming the process is misconfigured when it is absent.
- Using liveness as readiness during rolling restarts.
- Expecting `StartupDelay` to wait for database migrations;
  migrations run in the database launch path, not as a sleep.

## Related documentation

- [Service](/docs/H/core/reference/service.md)
- [Launch registry](/docs/H/core/reference/launch/registry_subsystem.md)
- [Monitoring](/docs/H/core/reference/monitoring.md)
- [Thread monitoring](/docs/H/core/reference/thread_monitoring.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
