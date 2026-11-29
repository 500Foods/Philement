# Monitoring

Hydrogen exposes liveness, readiness, and Prometheus text from
the API, plus launch Go/No-Go lines, the database query watchdog,
and config dumps. There is no separate top-level `Monitoring`
JSON object in the loaders. You tune what is visible through
`Logging`, `API`, `WebServer`, and `Databases` watchdog keys.

## HTTP endpoints

| Route | Auth | Format | Purpose |
| --- | --- | --- | --- |
| `/api/system/health` | Unauthenticated | handler-defined body | Liveness. “Is the process up?” Do not use this as readiness. |
| `/api/system/readiness` | as implemented by the readiness handler | handler-defined body | Readiness (dependencies, including databases, are in a usable state). |
| `/api/system/prometheus` | subject to the API surface | Prometheus text, `Content-Type: text/plain; charset=utf-8` | Metrics scrape. Implemented in `src/api/system/prometheus/prometheus.c`. |

The handler in `src/api/system/prometheus/prometheus.c` emits Prometheus
text (`Content-Type: text/plain; charset=utf-8`). It does not return JSON.

There is no `/api/system/db/status` route. Use `/api/system/health`
for liveness and `/api/system/readiness` for readiness.

If Prometheus output cannot be buffered or queued, the handler
logs `MHD_create_response_from_buffer returned NULL for prometheus`
or `MHD_queue_response returned MHD_NO for prometheus endpoint`.

## Logs and watchdog

- Config dump (`dump_database_config()` and other dumpers) is the
  first place to confirm what actually loaded. `Pass` is `****`.
- Watchdog startup:
  `Database query watchdog initialized (min=%ds, max=%ds, default=%ds, heartbeat=%ds)`.
  Defaults: min 5, max 3600, default 30. See
  [database_configuration.md](/docs/H/core/reference/database_configuration.md).
- A one-time watchdog `ALERT` names a missing cancel function
  when `dlsym` fails (`PQcancel`, `mysql_kill`,
  `sqlite3_interrupt`, `SQLCancel`).
- Thread and queue behavior is covered in
  [thread_monitoring.md](/docs/H/core/reference/thread_monitoring.md)
  and [performance.md](/docs/H/core/reference/performance.md).

## Worked scrape sketch

```text
# typ: Prometheus text, not JSON
curl -sS "http://127.0.0.1:5000/api/system/prometheus"
```

Port 5000 is the default `WebServer.Port`. Prefix `/api` is the
default `API.Prefix`. Adjust if you changed them. Do not print
tokens or cookies in a ticket.

## Interactions

- **API / WebServer.** These endpoints are served only if the
  HTTP daemon and API are up (`API.Enabled` defaults true).
- **Logging.** If console/file levels hide DEBUG, you will miss
  `Handling prometheus endpoint request` but still see ALERTs
  if the destination allows them.
- **Databases.** Readiness is the signal for “connections and
  migrations are usable,” not `/health`.

## Pitfalls

- Scraping Prometheus as JSON.
- Using `/health` as a readiness probe and sending traffic
  before databases are up.
- Assuming a `Monitoring` JSON section exists.

## Related documentation

- [API configuration](/docs/H/core/reference/api_configuration.md)
- [Logging configuration](/docs/H/core/reference/logging_configuration.md)
- [Performance](/docs/H/core/reference/performance.md)
- [Thread monitoring](/docs/H/core/reference/thread_monitoring.md)
- [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
