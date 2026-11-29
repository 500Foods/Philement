# Troubleshooting

Real launch and runtime messages, where they come from, and what
to do. This is not a generic “check the network” list. Quotes
match source strings (format specifiers left as `%s` / `%d` where
the code uses them).

## Launch (Go / No-Go)

These lines are added by `add_launch_message()` in
`src/launch/launch_database.c` and related launch files.

| Message | Source / meaning | Fix |
| --- | --- | --- |
| `No-Go: Invalid database name for connection %d` | `Name` missing, empty, or longer than 64 characters. | Set a short `Name`. |
| `No-Go: Invalid database type for %s` | `Engine`/`Type` missing, empty, or longer than 32 characters. Often an unresolved `${env.NAME}`. | Define the variable the JSON references; use a registry name. |
| `No-Go: Missing required field "Database" for SQLite connection %s` | SQLite with no path. | Set `Database` to a file path. |
| `No-Go: SQLite database file "%s" not found` | Path does not exist at validation (`access(…, F_OK)`). | Create or copy the file first. Working directory is usually the repo root in tests. |
| `Go: SQLite database file "%s" found` | SQLite path exists. | Informational. |
| `No-Go: Missing required fields "Host", "Port", "User", "Pass" … for %s connection %s` | A non-SQLite enabled connection is missing one or more of those keys (and/or `Database`). | Fill the listed keys, typically via `${env.NAME}`. |
| `Go: Database %s configuration valid (Prepared Statement Cache: %d)` | Launch accepted the connection. | Informational. The cache size is `StmtCache` (default 1000). |

Other subsystems add their own Go/No-Go lines during launch
registry checks. See
[registry_subsystem.md](/docs/H/core/reference/launch/registry_subsystem.md).

## Database runtime

| Message | Source / meaning | Fix |
| --- | --- | --- |
| `Database engine not available` then a line with the engine string | `database_get_engine_interface()` returned NULL (`database_manage.c`). Common for `yugabytedb` or a typo (`sqlserver`, `MySQL`). | Use a C registry name. For YugabyteDB, substitute `postgresql` or `postgres`. |
| `Failed to create connection string` | `database_build_connection_string()` returned NULL. | Check Host/Port/Database/User/Pass after substitution. |
| `Failed to create Lead database queue` / `Failed to start Lead queue worker thread` / `Failed to add DQM to queue manager` / `Global queue manager not initialized` | DQM startup failed after the engine was accepted. | Read earlier logs; confirm the database subsystem initialized. |
| `Database configuration not found: %s` | `database_find_connection_config()` missed the name. | `Name` in JSON must match what launch passes in. |
| `Failed to load libpq library` | `dlopen` missed `libpq.so.5` and `libpq.so`. | Install libpq. |
| `Failed to load libmysqlclient library` | None of `libmysqlclient.so.21/.18/.20` or `.so` loaded. | Install libmysqlclient, not only libmariadb. |
| `Failed to load libmariadb library` | `libmariadb.so.3` / `.so` missing. | Install libmariadb, not only libmysqlclient. |
| `Failed to load libsqlite3 library` | `libsqlite3.so.0` / `.so` missing. | Install libsqlite3. |
| `Failed to load libdb2 library` | `libdb2.so` / `.so.1` missing. | Install the Db2 client. |
| `Failed to load libodbc library` | `libodbc.so` / `.so.2` missing. | Install unixODBC (MSSQL path). |
| `Firebird connection failed: libfbclient not available` | None of `libfbclient.so.2/.so/.so.40/.so.30` loaded. | Install libfbclient. |
| `Failed to load all required … functions` | The `.so` loaded but `dlsym` missed a required symbol. | Align the client package version. |
| `Failed to load crypto.so library from /usr/local/lib/crypto.so` (also `brotli_decompress.so`, `convert_tz.so`) | SQLite UDF `.so` not at that exact path. | Install the project extensions under `/usr/local/lib/`. |
| `SQLite WAL mode unavailable for %s (concurrent access may be limited)` | `PRAGMA journal_mode = WAL` failed. | Close other lock holders; avoid filesystems that cannot host WAL. |
| `PostgreSQL BEGIN TRANSACTION failed` (and MySQL/MariaDB/SQLite equivalents) | `BEGIN` / `START TRANSACTION` failed or timed out. | Check the timeout and connection health. Timeouts use `… execution time exceeded %d seconds`. |
| `DB2 SQLEndTran commit failed` / `MSSQL SQLEndTran rollback failed - SQLSTATE: …` | ODBC/CLI transaction end failed. | Use SQLSTATE/native error on the MSSQL path; check the session. |
| `MSSQL connection failed: SQLDriverConnect returned %d` | ODBC connect failed. | Read the masked `MSSQL connection details` line; confirm `MSSQL_ODBC_DRIVER`. |
| `Database query watchdog initialized (min=%ds, max=%ds, default=%ds, heartbeat=%ds)` | Watchdog started. Defaults are min 5, max 3600, default 30. | If the numbers look wrong, check `WatchdogMinSeconds` / `WatchdogMaxSeconds` / `BootstrapTimeoutSeconds`. |
| Watchdog `ALERT` naming a missing cancel function | `dlsym` failed for `PQcancel` / `mysql_kill` / `sqlite3_interrupt` / `SQLCancel`. | The watchdog cannot cancel in-flight queries on that engine. |

Per-engine tables: [database/README.md](/docs/H/database/README.md).

## API, auth, and HTTP

| Symptom | Meaning | Fix |
| --- | --- | --- |
| Requests to `/api` fail after you set `HYDROGEN_DEMO_JWT_KEY` only | `API.JWTSecret` defaults to `${env.JWT_SECRET}`. | Point `API.JWTSecret` at the name you actually set, or set `JWT_SECRET`. |
| Prometheus scrape expects JSON | The endpoint returns Prometheus text (`Content-Type: text/plain; charset=utf-8`). | Scrape it as Prometheus text, not JSON. |
| Load balancer uses `/api/system/health` as readiness | That route is liveness, unauthenticated. | Use `/api/system/readiness` for readiness. |
| `MHD_create_response_from_buffer returned NULL for prometheus` / `MHD_queue_response returned MHD_NO for prometheus endpoint` | The HTTP daemon could not queue the Prometheus response. | Memory or MHD state; check earlier API logs. |

## Logging and config load

| Symptom | Meaning | Fix |
| --- | --- | --- |
| Console is TRACE despite `initialize_config_defaults_logging()` using STATE | `load_logging_config()` applies `DEFAULT_CONSOLE_LEVEL` (0, TRACE) from `globals.h`. | Set `Logging.Console.DefaultLevel` explicitly, or set `HYDROGEN_LOG_LEVEL`. |
| `HYDROGEN_LOG_LEVEL` seems to be ignored for one destination | An explicit `Logging.*.DefaultLevel` or `Subsystems.*` entry still wins. | Remove or lower the explicit entry. |
| Config dump shows `Type:` after you set `Engine` | The dump always labels the field `Type:`. | Informational. |
| `――― Total databases configured: %d` | Sum of enabled PostgreSQL, MySQL, MariaDB, SQLite, DB2, Firebird, and MSSQL connections. A YugabyteDB connection counted as PostgreSQL if `Engine` is `postgresql`/`postgres`. | If the total looks low, check the per-engine count lines, including `――― MSSQL Databases` and `――― Firebird Databases`. |

## Tests

| Symptom | Meaning | Fix |
| --- | --- | --- |
| `… is not in HYDROGEN_ENGINES (…) - test skipped` | The 30-series (or another filtered) test exited early. | Add the engine to `HYDROGEN_ENGINES`, or leave the variable unset. |
| `HYDROGEN_ENGINES has unknown engine(s), ignored: …` | A token did not match a canonical name or alias. | Use `postgresql`, `sqlite`, `mysql`, `db2`, `mariadb`, `firebird`, `yugabytedb`, `mssql` (or `postgres` / `yugabyte`). |

## Related documentation

- [FAQ](/docs/H/core/reference/faq.md)
- [Glossary](/docs/H/core/reference/glossary.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Per-engine guides](/docs/H/database/README.md)
- [Logging configuration](/docs/H/core/reference/logging_configuration.md)
- [API configuration](/docs/H/core/reference/api_configuration.md)
