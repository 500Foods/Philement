# Launch Registry Subsystem

At startup Hydrogen does not “just bind a port.” A launch
registry walks subsystems in a defined order, validates their
configuration, and records **Go** or **No-Go** messages. Those
messages are the first diagnostic you should read after a failed
start.

This page is about that registry, not about a general-purpose
service discovery product, and not about the database *engine*
registry (`database_engine_registry.c`).

## What it is for

Launch code lives under `src/launch/`. Database validation is a
typical example (`launch_database.c`):

- Invalid or missing keys become `No-Go: …` lines via
  `add_launch_message()`.
- A valid connection becomes
  `Go: Database %s configuration valid (Prepared Statement Cache: %d)`.
- SQLite additionally checks that the database *file exists*.
- After validation, enabled connections are started with
  `database_add_database(conn->name, conn->type, NULL)`. If the
  engine string is not in `database_get_engine_interface()`,
  runtime logs `Database engine not available`.

Other subsystems (web server, API, Terminal, OIDC, Mail Relay,
Print, Notify, Resources, and so on) have their own
`launch_*.c` files that participate in the same Go/No-Go style
of reporting. Notify’s launch path is a *scaffold*; it does not
send mail.

## Configuration

The registry itself has no dedicated JSON section. You configure
the subsystems it launches (`Server`, `WebServer`, `API`,
`Databases`, `Terminal`, …). `Server.StartupDelay` (default 5
seconds) is the main start-timing key on `Server`.

## Worked example

A failed database start looks like this in spirit (the first two
are launch messages; the last two are runtime logs):

```text
  No-Go:   Invalid database type for Acuranzo
  No-Go:   Missing required fields "Host", "Port" for postgresql connection Acuranzo
Database engine not available
yugabytedb
```

A healthy SQLite line:

```text
  Go:      SQLite database file "tests/artifacts/database/sqlite/hydrotst.sqlite" found
  Go:      Database Hydrotst configuration valid (Prepared Statement Cache: 1000)
```

## Interactions

- **Every subsystem in this reference set** is started or skipped
  through this path.
- **Databases.** Engine guides and
  [troubleshooting.md](/docs/H/core/reference/troubleshooting.md)
  list the database Go/No-Go strings.
- **State management.** After a successful launch, runtime flags
  such as `server_running` take over.
- **Resources / Mirage.** Resources still has launch validation
  even though `src/resources/` is empty. Mirage is reserved and
  empty.

## Pitfalls

- Fixing JSON after reading only a later `Failed to load libpq
  library` and missing an earlier `No-Go` about `Engine`.
- Treating Notify launch success as “mail works.”
- Confusing this registry with `database_engine_registry.c`.

## Related documentation

- [Service](/docs/H/core/reference/service.md)
- [State management](/docs/H/core/reference/state_management.md)
- [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Notifications](/docs/H/core/reference/notifications.md)
