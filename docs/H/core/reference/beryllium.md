# Beryllium (Print / G-code)

In this project, **Beryllium** is the G-code analyser and print
job subsystem implemented under `src/print/`. It is not chemical
beryllium, and it is not Philement element 004. Configuration
lives in the `Print` JSON section (`config_print.c`,
`initialize_config_defaults_print()`).

The subsystem is **disabled by default**. Leave it off unless
you are running print/G-code work.

## Keys

Priority macros from `src/globals.h`: emergency 0, default 1,
maintenance 2, system 3.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Print.Enabled` | boolean | `false` | Master switch. |
| `Print.MaxQueuedJobs` | size | `100` | |
| `Print.MaxConcurrentJobs` | size | `2` | |
| `Print.Priorities.DefaultPriority` | integer | `1` | `DEFAULT_PRIORITY_DEFAULT`. |
| `Print.Priorities.EmergencyPriority` | integer | `0` | |
| `Print.Priorities.MaintenancePriority` | integer | `2` | |
| `Print.Priorities.SystemPriority` | integer | `3` | |
| `Print.Timeouts.ShutdownWaitMs` | size | `30000` | 30 seconds. |
| `Print.Timeouts.JobProcessingTimeoutMs` | size | `3600000` | One hour. |
| `Print.Buffers.JobMessageSize` | size | `16384` | 16 KB. |
| `Print.Buffers.StatusMessageSize` | size | `2048` | 2 KB. |
| `Print.Motion.SmoothMoves` | boolean | `true` | |
| `Print.Motion.MaxSpeed` | float | `1000.0` | |
| `Print.Motion.MaxSpeedXY` | float | `750.0` | |
| `Print.Motion.MaxSpeedZ` | float | `100.0` | |
| `Print.Motion.MaxSpeedTravel` | float | `1500.0` | |
| `Print.Motion.Acceleration` | float | `5000.0` | |
| `Print.Motion.ZAcceleration` | float | `1000.0` | |
| `Print.Motion.EAcceleration` | float | `10000.0` | |
| `Print.Motion.Jerk` | float | `10.0` | |

Units for the motion floats are whatever the analyser/print path
already uses in `src/print/`; this page does not invent a unit
system beyond the JSON numbers in source.

## Worked example

```json
{
  "Print": {
    "Enabled": true,
    "MaxQueuedJobs": 100,
    "MaxConcurrentJobs": 2,
    "Priorities": {
      "DefaultPriority": 1,
      "EmergencyPriority": 0,
      "MaintenancePriority": 2,
      "SystemPriority": 3
    },
    "Timeouts": {
      "ShutdownWaitMs": 30000,
      "JobProcessingTimeoutMs": 3600000
    },
    "Buffers": {
      "JobMessageSize": 16384,
      "StatusMessageSize": 2048
    },
    "Motion": {
      "SmoothMoves": true,
      "MaxSpeed": 1000.0,
      "MaxSpeedXY": 750.0,
      "MaxSpeedZ": 100.0,
      "MaxSpeedTravel": 1500.0,
      "Acceleration": 5000.0,
      "ZAcceleration": 1000.0,
      "EAcceleration": 10000.0,
      "Jerk": 10.0
    }
  }
}
```

## Interactions

- **Shutdown.** `print_queue_shutdown` is one of the process
  flags other subsystems can observe. `ShutdownWaitMs` bounds
  how long Print waits. See
  [state_management.md](/docs/H/core/reference/state_management.md).
- **Threads.** `MaxConcurrentJobs` is a thread/work cap; see
  [thread_monitoring.md](/docs/H/core/reference/thread_monitoring.md).
- **Launch registry.** Print registers like other subsystems
  when enabled.

## Pitfalls

- Assuming “Beryllium” in docs or comments refers to element 004.
- Enabling Print on a host that is only serving API/database
  traffic — you then have job threads and shutdown waits you
  did not intend.
- Setting `JobProcessingTimeoutMs` shorter than a real job.

## Related documentation

- [State management](/docs/H/core/reference/state_management.md)
- [Performance](/docs/H/core/reference/performance.md)
- [Launch registry](/docs/H/core/reference/launch/registry_subsystem.md)
- [FAQ](/docs/H/core/reference/faq.md)
