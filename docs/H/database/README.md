# Database documentation

Operator and reference material for Hydrogen's database subsystem.

## Per-engine guides

These pages are the newcomer starting point for a single engine: what
it is for, connection keys, client libraries, environment variable
*names* (never values), type quirks, prepared statements, transactions,
Helium migrations, known limitations, tests 32–39, and
`HYDROGEN_ENGINES`.

| Engine | Guide |
| --- | --- |
| PostgreSQL | [postgresql.md](/docs/H/database/postgresql.md) |
| SQLite | [sqlite.md](/docs/H/database/sqlite.md) |
| MySQL | [mysql.md](/docs/H/database/mysql.md) |
| IBM DB2 (LUW) | [db2.md](/docs/H/database/db2.md) |
| MariaDB | [mariadb.md](/docs/H/database/mariadb.md) |
| Firebird | [firebird.md](/docs/H/database/firebird.md) |
| YugabyteDB | [yugabytedb.md](/docs/H/database/yugabytedb.md) |
| Microsoft SQL Server | [mssql.md](/docs/H/database/mssql.md) |

MySQL and MariaDB are distinct engines. PostgreSQL and YugabyteDB are
distinct in tests and SchemaTool; they share the libpq implementation.
The YugabyteDB guide explains the registry relationship honestly.

## Cross-engine reference

- [DATABASES.md](/docs/H/DATABASES.md) — project-level index, shared
  keys, `HYDROGEN_ENGINES`, design constraints (JSON, Base64, Brotli,
  dialects)
- [PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md) — typed JSON
  query parameter types
- [PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md) —
  per-engine parameter binding (`$1` vs `?`)
- [Database subsystem](/docs/H/core/subsystems/database/database.md) —
  Lead DQM, watchdog, QueryRef transactions
- [Database configuration](/docs/H/core/reference/database_configuration.md) —
  JSON key reference
