# Performance

Performance knobs in Hydrogen are spread across database queues,
the HTTP thread pool, Mail Relay workers, and Print job limits.
There is no single `Performance` JSON section.

## Database queues (the usual first lever)

Each connection may set `Queues.Slow`, `Queues.Medium`,
`Queues.Fast`, and `Queues.Cache`. Each queue has `start`,
`min`, `max`, `up`, `down`, and `inactivity` (seconds). Defaults
from `load_database_config()`:

| Queue | start | min | max | up | down | inactivity |
| --- | --- | --- | --- | --- | --- | --- |
| Slow | 0 | 1 | 4 | 10 | 2 | 300 |
| Medium | 0 | 1 | 8 | 15 | 3 | 240 |
| Fast | 0 | 2 | 16 | 20 | 5 | 180 |
| Cache | 0 | 1 | 4 | 5 | 1 | 600 |

`start` is the number of workers at launch; `min`/`max` bound
scaling; `up`/`down` are queue-length thresholds; `inactivity`
is idle seconds before scale-down. There is no `DefaultWorkers`
or per-connection `Workers` key for databases.

Other database caps:

| Key | Default | Notes |
| --- | --- | --- |
| `Databases.MaxConnectionsPerDatabase` | 32 | |
| `StmtCache` | 1000 | Prepared-statement cache. |
| `TransactionTimeout` | 10 seconds | BEGIN/COMMIT/ROLLBACK. |
| `MaxQueriesPerRequest` | 20 (range 1–100) | |
| `BootstrapTimeoutSeconds` | 30 | |
| `WatchdogMinSeconds` / `WatchdogMaxSeconds` | 5 / 3600 | Client-side cancel. |

A watchdog that is too aggressive cancels legitimate work (look
for cancel logs such as `Firebird: requested cancel of in-flight
query` or PostgreSQL cancel paths). A floor that is too low was
the reason `WatchdogMinSeconds` exists.

DB2 migrations are often slower than other engines because Db2
flushes more aggressively; that is described in
[DATABASES.md](/docs/H/DATABASES.md) and is not a queue-tuning
bug. SQLite without WAL logs
`SQLite WAL mode unavailable for %s (concurrent access may be limited)`.

## HTTP and other subsystems

| Key | Default | Notes |
| --- | --- | --- |
| `WebServer.ThreadPoolSize` | 20 | |
| `WebServer.MaxConnections` | 200 | |
| `WebServer.MaxConnectionsPerIP` | 100 | |
| `WebServer.ConnectionTimeout` | 60 seconds | |
| `MailRelay.Workers` | 2 | Only when Mail Relay is enabled. |
| `Print.MaxQueuedJobs` | 100 | Print defaults to disabled. |
| `Print.MaxConcurrentJobs` | 2 | |

Behind a reverse proxy, `WebServer.MaxConnectionsPerIP` counts that proxy address, so use 1000 or more ([Connection limits behind a reverse proxy](/docs/H/core/reference/service.md#connection-limits-behind-a-reverse-proxy)).

## Worked example (database queues)

```json
{
  "Databases": {
    "MaxConnectionsPerDatabase": 32,
    "WatchdogMinSeconds": 5,
    "WatchdogMaxSeconds": 3600,
    "Connections": [
      {
        "Name": "Acuranzo",
        "Enabled": true,
        "Engine": "postgresql",
        "Host": "${env.ACURANZO_DB_HOST}",
        "Port": "${env.ACURANZO_DB_PORT}",
        "Database": "${env.ACURANZO_DB_NAME}",
        "User": "${env.ACURANZO_DB_USER}",
        "Pass": "${env.ACURANZO_DB_PASS}",
        "StmtCache": 1000,
        "TransactionTimeout": 10,
        "Queues": {
          "Fast": { "start": 2, "min": 2, "max": 16, "up": 20, "down": 5, "inactivity": 180 },
          "Cache": { "start": 0, "min": 1, "max": 4, "up": 5, "down": 1, "inactivity": 600 }
        }
      }
    ]
  }
}
```

## Interactions

- **DQM / Lead queue.** Scaling is per database, per priority.
  See [database.md](/docs/H/core/subsystems/database/database.md).
- **Monitoring.** Prometheus text and watchdog logs are how you
  see whether cancels or queue growth are happening.
- **Thread monitoring.** Workers are threads; see
  [thread_monitoring.md](/docs/H/core/reference/thread_monitoring.md).

## Pitfalls

- Looking for `Workers` on a database connection.
- Raising `max` queue workers past what the database or
  `MaxConnectionsPerDatabase` can hold.
- Lowering `WatchdogMinSeconds` so far that healthy queries
  get cancelled.

## Related documentation

- [Databases index](/docs/H/DATABASES.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Monitoring](/docs/H/core/reference/monitoring.md)
- [Service](/docs/H/core/reference/service.md)
