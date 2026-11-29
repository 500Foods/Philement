# Resources

## What actually ships

`Resources` is a **configuration and launch-validation** concern, not a large standalone subsystem with its own implementation tree. `src/resources/` is an empty reserved directory (no C sources). Do not delete that directory.

What does exist:

- The `Resources` section of `hydrogen.json`, loaded by [`config_resources.c`](/elements/001-hydrogen/hydrogen/src/config/config_resources.c)
- Compiled defaults in [`initialize_config_defaults_resources()`](/elements/001-hydrogen/hydrogen/src/config/config_defaults.c) (for example `MaxMemoryMB` 1024, `MaxThreads` 64, `CheckIntervalMS` 60000, `EnforceLimits` true)
- Launch readiness checks in [`launch_resources.c`](/elements/001-hydrogen/hydrogen/src/launch/launch_resources.c) that validate memory, queue, thread, file, and monitoring settings before the process continues
- Matching landing hooks in `src/landing/landing_resources.c`

There is no separate resources daemon or `src/resources/*.c` coordinator. Limits and intervals are documented in [System resources configuration](/docs/H/core/reference/resources_configuration.md).

## Related documentation

- [System resources configuration](/docs/H/core/reference/resources_configuration.md)
- [Performance](/docs/H/core/reference/performance.md)
- [Thread monitoring](/docs/H/core/reference/thread_monitoring.md)
- [Subsystem index](/docs/H/core/subsystems/README.md)
