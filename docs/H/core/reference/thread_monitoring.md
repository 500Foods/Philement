# Thread Monitoring

Hydrogen is a multi-threaded process: HTTP workers, database
queue workers, a query watchdog thread, optional Mail Relay and
Print workers, Terminal sessions, and various subsystem threads
(mDNS, WebSocket, logging). There is no `ThreadMonitoring` JSON
section. You observe threads through logs, Prometheus text, and
the launch registry, and you *size* them with the keys below.

## Sizing keys (not a monitor)

| Key | Default | What it scales |
| --- | --- | --- |
| `WebServer.ThreadPoolSize` | 20 | HTTP daemon workers. |
| `WebServer.MaxConnections` / `MaxConnectionsPerIP` | 200 / 100 | Concurrent HTTP connections. |
| `Databases.Connections[].Queues.*.start/min/max` | see [performance.md](/docs/H/core/reference/performance.md) | DQM workers per priority per database. |
| `MailRelay.Workers` | 2 | Mail Relay workers (when enabled). |
| `Print.MaxConcurrentJobs` | 2 | Print/Beryllium jobs (when enabled). |
| `Terminal.MaxSessions` | 4 | Concurrent PTY sessions (Terminal defaults to enabled). |

Behind a reverse proxy, `WebServer.MaxConnectionsPerIP` counts that proxy address, so use 1000 or more ([Connection limits behind a reverse proxy](/docs/H/core/reference/service.md#connection-limits-behind-a-reverse-proxy)).

The query watchdog is a dedicated thread started with
`Database query watchdog initialized (min=%ds, max=%ds, default=%ds, heartbeat=%ds)`.
It is not sized by a thread-count key.

## What you can actually see

- Launch Go/No-Go lines and subsystem registry status (see
  [registry_subsystem.md](/docs/H/core/reference/launch/registry_subsystem.md)).
- Database queue start failures:
  `Failed to start Lead queue worker thread`,
  `Failed to create Lead database queue`,
  `Global queue manager not initialized`.
- `/api/system/prometheus` (Prometheus text, not JSON) includes
  process metrics assembled in `prometheus.c` and
  `get_system_status_prometheus()`. WebSocket metrics are taken
  under `ws_context->mutex` (`active_connections`, start time).
- Logging at TRACE/DEBUG on the relevant subsystem (`Database`,
  `API`, `WebServer`) is the usual way to watch worker start and
  stop. Console defaults to TRACE unless you override it; see
  [logging_configuration.md](/docs/H/core/reference/logging_configuration.md).

This page does not invent a thread-dump API that was not found
in source during this pass.

## Worked example

```json
{
  "WebServer": {
    "ThreadPoolSize": 20,
    "MaxConnections": 200,
    "MaxConnectionsPerIP": 100
  },
  "Terminal": {
    "Enabled": true,
    "MaxSessions": 4
  },
  "Logging": {
    "Console": { "Enabled": true, "DefaultLevel": "STATE" },
    "File": {
      "Enabled": true,
      "DefaultLevel": "DEBUG",
      "Subsystems": { "Database": "TRACE" }
    }
  }
}
```

## Pitfalls

- Raising DQM `max` workers without a matching database
  `MaxConnectionsPerDatabase` and server-side `max_connections`.
- Leaving Terminal enabled and counting those PTYs against the
  same host limits as HTTP workers.
- Expecting `/api/system/health` to list threads.

## Related documentation

- [Performance](/docs/H/core/reference/performance.md)
- [Monitoring](/docs/H/core/reference/monitoring.md)
- [Service](/docs/H/core/reference/service.md)
- [Launch registry](/docs/H/core/reference/launch/registry_subsystem.md)
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
