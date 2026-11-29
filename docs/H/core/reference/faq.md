# Frequently Asked Questions

Answers a newcomer actually needs after a first read of the
architecture pages. Every behavior here is grounded in source or
in a documented limitation. If something is unverified, it is
labeled as such.

## Configuration and secrets

### How do environment substitutions work?

`hydrogen.json` may contain strings of the form `${env.NAME}`. The
config loaders resolve them when the JSON is loaded. The C code
generally does not `getenv("NAME")` for those fields; it sees the
substituted value. Document and set the *names* your JSON
references. Never commit values for secrets.

A missing or empty substitution often shows up later as
`No-Go: Invalid database type` or an empty `Engine`/`Type`, not as
a dedicated “unresolved env” error.

### Why do two JWT secret names appear in the docs?

`API.JWTSecret` defaults to `${env.JWT_SECRET}`
(`initialize_config_defaults_api()` in `config_defaults.c`).
[SECRETS.md](/docs/H/SECRETS.md) also documents
`HYDROGEN_DEMO_JWT_KEY`. Those are different names. The demo key
is used only if your JSON (or another component) references it.
Setting `HYDROGEN_DEMO_JWT_KEY` alone does not populate
`API.JWTSecret` unless the JSON points at that name.

### Should I use `Engine` or `Type` for a database?

Prefer `Engine`. The loader accepts either
(`config_databases.c`). The config dump still labels the field
`Type:` even when you set `Engine`.

### Does Hydrogen send email when I enable Notify?

No. Notify is a config and launch *scaffold*. Mail that actually
goes out is the [Mail Relay](/docs/H/core/reference/notifications.md)
subsystem. Enabling `Notify.Enabled` does not send mail.

## Databases

### How many engines are supported?

Eight, as named in tests and SchemaTool: `postgresql`, `sqlite`,
`mysql`, `db2`, `mariadb`, `firebird`, `yugabytedb`, `mssql`.
MySQL and MariaDB are distinct. PostgreSQL and YugabyteDB are
distinct in tests; they share the libpq C path. Start at the
[Databases index](/docs/H/DATABASES.md) and the
[per-engine guides](/docs/H/database/README.md).

### Why does a YugabyteDB connection fail with `Database engine not available`?

The C function `database_get_engine_interface()` does not accept
the string `yugabytedb`. It accepts `postgresql` or `postgres`
for the libpq interface. Test configs set `Engine` from
`${env.YUGABYTE_DB_TYPE}`. The substituted value must be
`postgresql` or `postgres`. See
[yugabytedb.md](/docs/H/database/yugabytedb.md).

### Why does launch say `No-Go: SQLite database file "…" not found`?

For `Engine` `sqlite`, launch requires the `Database` path to
already exist (`access(…, F_OK)` in `launch_database.c`). Hydrogen
does not create the file during that check.

### What is `HYDROGEN_ENGINES`?

A comma-separated test filter (`tests/lib/engine_utils.sh`).
Unset or empty means every engine. It does not change which
engines the C registry can start. Aliases: `postgres` →
`postgresql`, `yugabyte` → `yugabytedb`.

### Is there a `DefaultWorkers` key?

No. Worker counts come from `Databases.Connections[].Queues`.
Older examples that used `DefaultWorkers` or `Workers` were stale.
See [database_configuration.md](/docs/H/core/reference/database_configuration.md).

## Logging, health, and metrics

### I set logging defaults in JSON but the console is still TRACE. Why?

`initialize_config_defaults_logging()` sets console
`LOG_LEVEL_STATE` and file `LOG_LEVEL_DEBUG`, but
`load_logging_config()` `memset`s the logging struct and applies
the compiled defaults from `src/globals.h`: console TRACE (0),
file DEBUG (1), database STATE (2, destination disabled), notify
ERROR (4, destination disabled). An explicit
`Logging.*.DefaultLevel` in JSON wins. `HYDROGEN_LOG_LEVEL`, when
set, becomes the default for any destination or subsystem the
config does not set explicitly.

### Is `/api/system/health` a readiness check?

No. `/api/system/health` is an unauthenticated liveness endpoint.
Readiness is `/api/system/readiness`. Do not put liveness behind a
JWT or use it as a “everything is migrated” probe.

### Does `/api/system/prometheus` return JSON?

No. The handler in `src/api/system/prometheus/prometheus.c` sets
`Content-Type: text/plain; charset=utf-8` and emits Prometheus
text. The file comments and swagger annotation describe Prometheus
text, not JSON.
text. The file comments and swagger annotation describe Prometheus
text, not JSON.
text. The file comments and swagger annotation describe Prometheus
text, not JSON.

## Subsystems that surprise people

### What is Beryllium in this project?

The G-code analyser under `src/print/`, configured by the `Print`
section. It is not element 004 and not the chemical element. See
[beryllium.md](/docs/H/core/reference/beryllium.md).

### Are `src/mirage/` and `src/resources/` missing code?

Those directories are reserved and empty. Resources still has a
config and launch validation path. Mirage does not implement a
runtime subsystem in those trees. See the subsystem READMEs.

### Terminal and Swagger start on a fresh config. Is that a bug?

No. Terminal defaults to enabled (`initialize_config_defaults_terminal`).
Swagger also defaults to enabled in `config_defaults.c`. Disable
them explicitly if you do not want them.

### What shell does the Terminal use?

The default `Terminal.ShellCommand` is `/bin/zsh`. Change it if
the host has no zsh.

## Related documentation

- [Glossary](/docs/H/core/reference/glossary.md)
- [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
- [Databases index](/docs/H/DATABASES.md)
- [SECRETS.md](/docs/H/SECRETS.md)
