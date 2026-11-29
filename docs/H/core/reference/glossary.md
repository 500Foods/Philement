# Glossary

Short definitions for terms that appear in Hydrogen logs,
configuration, and tests. When a term is a log line or a JSON
key, the wording matches source.

## A–D

**AutoMigration.** Per-connection boolean. When true, Hydrogen
applies Helium-generated migrations from `Migrations` at startup.

**Bootstrap.** Per-connection SQL run after connect to load the
query table cache (QTC). Timeouts and retries are
`Databases.BootstrapTimeoutSeconds` (default 30) and
`BootstrapRetries` (default 3).

**Beryllium.** The G-code / print analyser in `src/print/`, not
element 004. See [beryllium.md](/docs/H/core/reference/beryllium.md).

**Chat (connection flag).** Per-database boolean `Chat`. It does
not by itself start a chat product; it marks that database for
the Chat subsystem when Chat is configured.

**Conduit.** The query/API path that runs QueryRef templates
against configured databases (tests in the 4x/5x/6x range, plus
test 50/51). Filtered by `HYDROGEN_ENGINES` in several tests.

**DQM (Lead DQM).** Database Queue Manager. Each database has a
Lead queue that starts Slow / Medium / Fast / Cache worker
queues. See [database.md](/docs/H/core/subsystems/database/database.md).

**`Database engine not available`.** Log from
`database_add_database()` when
`database_get_engine_interface()` returns NULL. The next log line
is the engine string that was rejected.

## E–H

**Engine / Type.** JSON keys for the database product. `Engine`
is preferred; `Type` is the legacy alias. Registry names:
`postgresql`/`postgres`, `sqlite`, `mysql`, `mariadb`, `db2`,
`firebird`, `mssql`. `yugabytedb` is a test/SchemaTool name, not
a C registry name. See [yugabytedb.md](/docs/H/database/yugabytedb.md).

**`${env.NAME}`.** Substitution syntax in `hydrogen.json`,
resolved at load.

**Go / No-Go.** Launch validation messages from
`add_launch_message()`. Example: `No-Go: Missing required fields
"Host", "Port" …` or `Go: Database %s configuration valid
(Prepared Statement Cache: %d)`.

**Helium.** Element 002. Generates engine-specific SQL migrations
(Lua, macros, LOAD/APPLY). Hydrogen applies them; it does not
embed SQL in the C app.

**HYDROGEN_ENGINES.** Comma-separated test filter of canonical
engine names. Unset or empty enables every engine. Implemented in
`tests/lib/engine_utils.sh`.

**HYDROGEN_LOG_LEVEL.** When set, becomes the default level for
any logging destination or subsystem the JSON does not set
explicitly (`load_logging_config()`).

**Health / readiness.** `/api/system/health` is unauthenticated
liveness. `/api/system/readiness` is readiness.

## I–P

**JWT_SECRET / HYDROGEN_DEMO_JWT_KEY.** Different environment
names. `API.JWTSecret` defaults to `${env.JWT_SECRET}`. The demo
key is documented in [SECRETS.md](/docs/H/SECRETS.md) and is only
used if referenced.

**JSON_INGEST.** Migration helper that accepts pretty-printed
JSON and strips newlines so PostgreSQL, MySQL, MariaDB, and DB2
will take it.

**Lead queue.** The orchestrating DQM queue for one database
connection. Created by `database_queue_create_lead()`.

**libpq / libmysqlclient / libmariadb / libsqlite3 / libdb2 /
libfbclient / libodbc.** Client libraries loaded with `dlopen`
per engine. Missing libraries produce `Failed to load … library`
(Firebird: `Firebird connection failed: libfbclient not available`).

**Mail Relay.** The subsystem that actually sends and receives
mail (`MailRelay` in JSON). Distinct from Notify.

**MAX_DATABASES.** `10` in `src/globals.h`. A comment in
The `connections` array is sized by this constant.

**Migrations.** Per-connection string, usually
`PAYLOAD:acuranzo+courses+argent`, naming the Helium payload
source.

**Notify.** Config/launch scaffold only. It does not send mail.

**OIDC vs OIDC_RP.** `OIDC` configures Hydrogen as an OpenID
Connect *provider*. `OIDC_RP` configures Hydrogen as a *relying
party* that talks to external IdPs and can mint Hydrogen JWTs.

**PAYLOAD_KEY.** `Server.PayloadKey`, typically
`${env.PAYLOAD_KEY}`. Decrypts payload archives. Sensitive.

**PROCESS_SENSITIVE.** Loader macro for secrets (`Pass`,
`API.JWTSecret`, SMTP passwords, payload key, and similar).
Values are masked in dumps.

## Q–Z

**QueryRef.** A pre-defined query template referenced by id, not
raw SQL from the client. Parameters are typed JSON groups.

**Query watchdog.** Client-side timeout and cancel around
`database_engine_execute`. Bounds:
`WatchdogMinSeconds` (default 5), `WatchdogMaxSeconds` (default
3600). Init log:
`Database query watchdog initialized (min=%ds, max=%ds, default=%ds, heartbeat=%ds)`.

**Resources / Mirage.** Reserved trees. `src/mirage/` and
`src/resources/` are empty. Resources still has config and launch
validation.

**SchemaTool / SchemaHelper.** Lua tooling that generates
migrations and diagrams. Engine names include `yugabytedb`.

**StmtCache.** Per-connection prepared-statement cache size
(default 1000).

**TransactionTimeout.** Seconds allowed for BEGIN/COMMIT/ROLLBACK
(default 10; `<= 0` resets to 10).

**Watchdog ALERT (missing cancel).** Logged once at startup if
`dlsym` cannot find the engine’s cancel function (`PQcancel`,
`mysql_kill`, `sqlite3_interrupt`, `SQLCancel`, and similar).

**YSQL.** YugabyteDB’s PostgreSQL-compatible query layer, reached
through Hydrogen’s libpq engine.

## Related documentation

- [FAQ](/docs/H/core/reference/faq.md)
- [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
- [Databases index](/docs/H/DATABASES.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
