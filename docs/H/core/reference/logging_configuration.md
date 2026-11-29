# Logging Configuration

The `Logging` section controls four destinations (console, file,
database, notify), the default level for each, and optional
per-subsystem overrides. Effective defaults after
`load_logging_config()` come from `src/globals.h`, not from the
earlier `initialize_config_defaults_logging()` values.

## Destinations and compiled defaults

`load_logging_config()` `memset`s the logging struct, then
applies:

| Destination | Enabled default | Default level | `globals.h` macros |
| --- | --- | --- | --- |
| Console | `true` | TRACE (0) | `DEFAULT_CONSOLE_ENABLED`, `DEFAULT_CONSOLE_LEVEL` |
| File | `true` | DEBUG (1) | `DEFAULT_FILE_ENABLED`, `DEFAULT_FILE_LEVEL` |
| Database | `false` | STATE (2) | `DEFAULT_DATABASE_ENABLED`, `DEFAULT_DATABASE_LEVEL` |
| Notify | `false` | ERROR (4) | `DEFAULT_NOTIFY_ENABLED`, `DEFAULT_NOTIFY_LEVEL` |

`initialize_config_defaults_logging()` still sets console to
`LOG_LEVEL_STATE`, file to `LOG_LEVEL_DEBUG`, and database/notify
to `LOG_LEVEL_ERROR`. Those assignments are overwritten when the
loader runs. Do not treat the defaults function as the effective
policy. That discrepancy is documented here, not “fixed” in code.

Numeric levels (from `globals.h`): 0 TRACE, 1 DEBUG, 2 STATE,
3 ALERT, 4 ERROR, 5 FATAL, 6 QUIET.

## Keys

Loaded in `config_logging.c`.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Logging.Levels` | array | the compiled priority labels | Optional custom level names; implicit ordering is 0…N. |
| `Logging.Console.Enabled` | boolean | `true` | |
| `Logging.Console.DefaultLevel` | level name or number | TRACE | Explicit value wins over `HYDROGEN_LOG_LEVEL`. |
| `Logging.Console.Subsystems` | object | Startup/Shutdown inherit the destination default | Per-subsystem overrides. |
| `Logging.File.Enabled` | boolean | `true` | File path is `Server.LogFile` (default `/var/log/hydrogen/hydrogen.log`), not a Logging key. |
| `Logging.File.DefaultLevel` | level | DEBUG | |
| `Logging.File.Subsystems` | object | as above | |
| `Logging.Database.Enabled` | boolean | `false` | Does not send mail; this is a log destination. |
| `Logging.Database.DefaultLevel` | level | STATE | |
| `Logging.Notify.Enabled` | boolean | `false` | Also a log destination, not Mail Relay. |
| `Logging.Notify.DefaultLevel` | level | ERROR | |

### `HYDROGEN_LOG_LEVEL`

When this environment variable is set and non-empty, it becomes
the default for any destination or subsystem the JSON does not
set explicitly. Built-in Startup and Shutdown entries inherit
`dest->default_level`. An explicit `DefaultLevel` or
`Subsystems.*` entry still wins.

## Worked example

```json
{
  "Server": {
    "LogFile": "/var/log/hydrogen/hydrogen.log"
  },
  "Logging": {
    "Console": {
      "Enabled": true,
      "DefaultLevel": "STATE"
    },
    "File": {
      "Enabled": true,
      "DefaultLevel": "DEBUG",
      "Subsystems": {
        "Database": "TRACE",
        "API": "DEBUG"
      }
    },
    "Database": {
      "Enabled": false,
      "DefaultLevel": "ERROR"
    },
    "Notify": {
      "Enabled": false,
      "DefaultLevel": "ERROR"
    }
  }
}
```

This example raises the console above the compiled TRACE default
so everyday runs stay readable, and leaves file DEBUG in place.

## Interactions

- **Server.LogFile.** File destination path.
- **Notify / Mail Relay.** `Logging.Notify` is not the Notify
  scaffold and does not send mail.
- **Launch.** Early logs may use `startup_log_level` before
  `app_config` is published. After publish, destination defaults
  apply.
- **Database watchdog.** Watchdog `ALERT`s only appear if the
  destination level allows ALERT or lower (more verbose).

## Pitfalls

- Expecting console STATE from `initialize_config_defaults_logging()`
  and getting TRACE instead.
- Enabling `Logging.Database` without a log database connection
  that can accept the writes.
- Logging secrets: config dumps mask `PROCESS_SENSITIVE` fields;
  do not add your own `log_this` of a connection string.

## Related documentation

- [Service / server](/docs/H/core/reference/service.md)
- [Notifications](/docs/H/core/reference/notifications.md)
- [FAQ](/docs/H/core/reference/faq.md) · [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
