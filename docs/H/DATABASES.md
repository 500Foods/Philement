# Databases

This project makes heavy use of SQL-style databases. It is in effect a SQL-gateway, providing a REST API and WebSocket interface to typically browser client apps against hosted databases.

But, while SQL is used extensively, it is important to note that there is ZERO SQL embedded in the actual C app directly. This is a deliberate design choice based mostly on the fact that SQL itself isn't as portable as we'd like to think it is, and because we expect folks to point this at databases where we have zero advanced notice about their configuration. Different schemas, conventions, and so on. And, we'd like to be as DB-agnostic as we can.

Hydrogen currently supports **eight** database engines. In configuration, the loader prefers `Engine` and falls back to `Type` ([`config_databases.c`](/elements/001-hydrogen/hydrogen/src/config/config_databases.c)). The names used in tests and SchemaTool are listed below. Operator guides for connection keys, client libraries, type quirks, prepared statements, transactions, Helium migrations, testing, and troubleshooting live next to the binding docs:

| Engine value | Product | Operator guide |
| --- | --- | --- |
| `postgresql` | PostgreSQL (`postgres` is also accepted by the C engine registry) | [postgresql.md](/docs/H/database/postgresql.md) |
| `sqlite` | SQLite | [sqlite.md](/docs/H/database/sqlite.md) |
| `mysql` | MySQL — a distinct engine from MariaDB | [mysql.md](/docs/H/database/mysql.md) |
| `db2` | IBM DB2 (LUW) | [db2.md](/docs/H/database/db2.md) |
| `mariadb` | MariaDB — a distinct engine from MySQL | [mariadb.md](/docs/H/database/mariadb.md) |
| `firebird` | Firebird | [firebird.md](/docs/H/database/firebird.md) |
| `yugabytedb` | YugabyteDB — a distinct test/SchemaTool engine from PostgreSQL; see the guide for the libpq/registry relationship | [yugabytedb.md](/docs/H/database/yugabytedb.md) |
| `mssql` | Microsoft SQL Server | [mssql.md](/docs/H/database/mssql.md) |

We've assumed current versions of these, though that distinction doesn't matter all that much as we, or the integrators, have full control over what is sent to the engine, so any issues can be resolved at run-time rather than at build time.

There are of course variations in what these database engines are each capable of. In the sections that follow, the issues that have been encountered are listed. None of these have been showstoppers, but these may be the kinds of things that will help when looking to add additional database engines, and also help explain some of the design choices made so far. The per-engine guides above are the place to start for configuration and operations.

The folder index is [database/README.md](/docs/H/database/README.md). Architecture and runtime behavior (Lead DQM, watchdog, QueryRef transactions) are in the [database subsystem page](/docs/H/core/subsystems/database/database.md). JSON keys are in the [Database Configuration Guide](/docs/H/core/reference/database_configuration.md).

## Shared configuration keys

These keys live on the top-level `Databases` object or on each element of `Databases.Connections`. Defaults come from `load_database_config()` in `config_databases.c` unless noted. `${env.NAME}` substitution is resolved at JSON load; the C loaders do not read those environment names directly.

### Top-level `Databases`

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `ConnectionCount` | integer | `MAX_DATABASES` (10, `src/globals.h`) if the key is omitted and `Connections` is present | If the `Databases` object or `Connections` is missing, the connection count is 0 and load still succeeds. The `connections` array is sized by this constant. |
| `BootstrapTimeoutSeconds` | integer | `30` | Timeout for the post-connect bootstrap query that loads the query table cache. |
| `BootstrapRetries` | integer | `3` | Retries for bootstrap. |
| `WatchdogMinSeconds` | integer | `5` | Lower clamp for the client-side query watchdog. |
| `WatchdogMaxSeconds` | integer | `3600` | Upper clamp for the watchdog. |
| `MaxConnectionsPerDatabase` | integer | `32` | Cap on connections for a single database. |
| `Connections` | array of objects | none | Parsed connections. There is no `DefaultWorkers` key in the loader; worker counts come from `Queues` (or the default queue table below). Older docs that mentioned `DefaultWorkers` were stale. |

### Per-connection keys

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Name` | string | none | 1–64 characters. Launch: `No-Go: Invalid database name for connection %d`. |
| `Enabled` | boolean | false if omitted | Disabled connections are not started. |
| `Engine` | string | none | Preferred. Must match a C registry name after substitution (`postgresql`/`postgres`, `sqlite`, `mysql`, `mariadb`, `db2`, `firebird`, `mssql`). `yugabytedb` is **not** a registry name — see [yugabytedb.md](/docs/H/database/yugabytedb.md). Launch: `No-Go: Invalid database type` if empty or longer than 32 characters. |
| `Type` | string | none | Legacy alias; the loader accepts `Engine` or `Type`. Prefer `Engine`. |
| `Database` | string | none | Database name, or a file/attach path for SQLite and Firebird. Required for every enabled connection. |
| `Host`, `Port`, `User`, `Pass` | string (`Pass` is `PROCESS_SENSITIVE`) | none | Required for every enabled non-SQLite connection. Launch lists the missing keys: `No-Go: Missing required fields "Host", "Port", …`. |
| `Bootstrap` | string | none | Bootstrap SQL (QTC load). |
| `Schema` | string | none | Application schema. MSSQL also appends `SCHEMA=` on the ODBC string. |
| `AutoMigration` | boolean | false if omitted | Run Helium migrations at startup. |
| `TestMigration` | boolean | false if omitted | Test-mode migration flag. |
| `Migrations` | string | none | `PAYLOAD:name` or a filesystem path. Tests use `PAYLOAD:acuranzo+courses+argent`. |
| `StmtCache` | integer | `1000` | Prepared-statement cache size. |
| `TransactionTimeout` | integer (seconds) | `10` | Values `<= 0` are reset to 10. |
| `MaxQueriesPerRequest` | integer | `20` (`MAX_QUERIES_PER_REQUEST`) | Valid range 1–100. Out of range logs a WARNING and uses 20. The loader comment matches `MAX_QUERIES_PER_REQUEST` (20). |
| `Chat` | boolean | false if omitted | Chat service flag for this database. |
| `Parameters` | object | none | Extra substitution parameters. |
| `Queues` | object | defaults below | `Slow` / `Medium` / `Fast` / `Cache`, each with `start`, `min`, `max`, `up`, `down`, `inactivity`. |

Default queue scaling (applied when a connection omits `Queues`):

| Queue | start | min | max | up | down | inactivity (seconds) |
| --- | --- | --- | --- | --- | --- | --- |
| Slow | 0 | 1 | 4 | 10 | 2 | 300 |
| Medium | 0 | 1 | 8 | 15 | 3 | 240 |
| Fast | 0 | 2 | 16 | 20 | 5 | 180 |
| Cache | 0 | 1 | 4 | 5 | 1 | 600 |

## Testing and `HYDROGEN_ENGINES`

`HYDROGEN_ENGINES` is a comma-separated list of engine names that tests run against (`tests/lib/engine_utils.sh`). Case and surrounding whitespace are ignored. Unset or empty means every engine is enabled. Canonical names:

`postgresql`, `sqlite`, `mysql`, `db2`, `mariadb`, `firebird`, `yugabytedb`, `mssql`

Aliases: `postgres` → `postgresql`, `yugabyte` → `yugabytedb`. Unknown tokens log
`HYDROGEN_ENGINES has unknown engine(s), ignored: …`. A single-engine
migration test whose engine is not in a non-empty list ends early with
`… is not in HYDROGEN_ENGINES (…) - test skipped`.

This variable filters tests. It does not change which engines the C
registry can start.

| Test | Engine | Page |
| --- | --- | --- |
| 31 | all (sqruff / shared migration tooling) | [test_31_migrations.md](/docs/H/tests/test_31_migrations.md) |
| 32 | postgresql | [test_32_postgresql_migrations.md](/docs/H/tests/test_32_postgresql_migrations.md) |
| 33 | mysql | [test_33_mysql_migrations.md](/docs/H/tests/test_33_mysql_migrations.md) |
| 34 | sqlite | [test_34_sqlite_migrations.md](/docs/H/tests/test_34_sqlite_migrations.md) |
| 35 | db2 | [test_35_db2_migrations.md](/docs/H/tests/test_35_db2_migrations.md) |
| 36 | mariadb | [test_36_mariadb_migrations.md](/docs/H/tests/test_36_mariadb_migrations.md) |
| 37 | firebird | [test_37_firebird_migrations.md](/docs/H/tests/test_37_firebird_migrations.md) |
| 38 | yugabytedb | [test_38_yugabytedb_migrations.md](/docs/H/tests/test_38_yugabytedb_migrations.md) |
| 39 | mssql | [test_39_mssql_migrations.md](/docs/H/tests/test_39_mssql_migrations.md) |
| 30 | operational, all configured engines | [test_30_database.md](/docs/H/tests/test_30_database.md) |

Later suites (Conduit, QueryRef transactions, Mail Relay API, and others) also honor `HYDROGEN_ENGINES`.

## Main considerations

- **QUEUE SYSTEM.** The system employs a Database Queue Manager (DQM) architecture where each database connection has a Lead queue that orchestrates query processing and spawns child worker queues for different priorities (slow/medium/fast/cache), ensuring efficient resource utilization and performance isolation.

- **QUERY ID SYSTEM.** Rather than sending raw SQL queries, the API uses a query ID system where clients reference pre-defined query templates by numeric ID with parameters. This provides schema independence, security through query whitelisting, and enables cross-database compatibility without exposing internal SQL structures.

- **TYPED PARAMETERS.** Runtime binds use typed JSON groups (`INTEGER`, `STRING`, …) and named `:markers` in SQL, converted to `$N` or `?` per engine. Details: [PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md), [PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md).

- **MIGRATION SYSTEM.** Database schema evolution is handled through Lua scripts that generate engine-specific SQL migrations. The system uses a two-phase LOAD/APPLY process: LOAD extracts migration metadata into the database, while APPLY executes the actual schema changes with transaction safety and rollback capabilities.

- **SQL DIALECT VARIATIONS.** While basic SQL is largely compatible, engines differ in advanced features like window functions, common table expressions (CTEs), recursive queries, and specific built-in functions. Our migration system uses a macro system to adjust queries for similar features across engines, such as "CURRENT TIMESTAMP" (DB2) vs. "current_timestamp()" (PostgreSQL, MySQL, MariaDB, and SQLite).

- **JSON.** We store a lot of stuff in JSON objects within the database. This makes it a lot easier to add generic information to the database without needing a lot of extra columns or rows for things ahead of time, particularly for data that is not normally queried directly. Not all databases support JSON the same way, and they all have different levels of robustness in terms of how JSON is presented and how willing they are to accept it. So we've opted to largely go with user-defined functions so we can pass in pretty-printed JSON written the way we want, and leave it to those functions to make it work with the specific engines.

- **BASE64.** When building our migration scripts, we wanted to embed content directly into the queries, including JSON directly, single quotes, double quotes, and so on. Lua supports this easily by having a unique way of addressing multi-line strings using `[[ ]]`, `[=[ ]=]`, `[==[ ]==]`, and so on, allowing arbitrary nesting. This is great in that we can mix and match quotes all we like and Lua happily works with it. However, between Lua and our database tables are several layers of scripts and conversions and so on that have to happen. To get this all to work transparently, these multi-line strings are converted into Base64-encoded strings, sometimes nested within one another. Then, when the database records are created, the database itself decodes the strings just at the moment they are inserted, guaranteeing that what we put into Lua comes out in the database unchanged. Works great! But a bit tricky to get it all working seamlessly across all engines.

- **BROTLI.** Unfortunately, it turns out that DB2 has a hard limit on how big a string can be when the DB2 parser first analyzes an SQL statement - 32 KB. There are no such restrictions when passing parameters to DB2. So not the biggest problem. But it turns out that the migrations contain themes - large CSS blocks (ironically around 30 KB) and larger still when encoded as Base64. To get around this limit, and to be a tiny bit more efficient in terms of storage, the Lua multi-line strings that are greater than 1,000 characters are now first compressed with `brotli --best` and then encoded as Base64. This necessitated changes all the way downstream from there, specifically including the test scripts ([Test 31: Migrations](/docs/H/tests/test_31_migrations.md) and [Test 71: Database Diagrams](/docs/H/tests/test_71_database_diagrams.md) in particular), as well as in each database engine where these compressed+encoded strings needed to be decoded+decompressed before they could be inserted into the database. As a result we now have brotli-decompress UDFs for PostgreSQL, MySQL, SQLite, and DB2, and a Firebird UDR. SQL Server's CLR assembly is not deployed, so its COMPRESS macros stay unset. Handy.

- **SEQUENCE.** Many databases (maybe even all of them by now) have this idea of auto-generating primary keys by using a sequence or increment function of some kind, and plenty of folks like to use those. We've opted to not use them but instead generate an INTEGER + 1 value as we populate our tables. This can be problematic in some cases, particularly in distributed databases or when there are many such inserts happening concurrently, but these aren't currently things we have to deal with. There's nothing preventing the use of these mechanisms at all, just a design choice not to, based mostly on how they didn't exist when the earliest iterations of this work were first completed (yes, that was a long, long time ago).

## SQL Validation and Testing

To ensure migration scripts work correctly across all supported database engines, we use sqruff for SQL syntax validation. This tool checks migrations for engine-specific SQL dialect compliance and catches potential issues before deployment. Each engine has its own sqruff configuration file (`.sqruff_postgresql`, `.sqruff_mysql`, etc.) that defines appropriate rules and exceptions.

[Test 31: Migrations](/docs/H/tests/test_31_migrations.md) runs sqruff validation on migration scripts. The individual engine migration tests perform the full LOAD/APPLY/REVERSE cycle: [Test 32: PostgreSQL](/docs/H/tests/test_32_postgresql_migrations.md), [Test 33: MySQL](/docs/H/tests/test_33_mysql_migrations.md), [Test 34: SQLite](/docs/H/tests/test_34_sqlite_migrations.md), [Test 35: DB2](/docs/H/tests/test_35_db2_migrations.md), [Test 36: MariaDB](/docs/H/tests/test_36_mariadb_migrations.md), [Test 37: Firebird](/docs/H/tests/test_37_firebird_migrations.md), [Test 38: YugabyteDB](/docs/H/tests/test_38_yugabytedb_migrations.md), and [Test 39: SQL Server](/docs/H/tests/test_39_mssql_migrations.md).

For more details on Lua scripting, sqruff usage, and the migration system, see [CURIOSITIES.md](/docs/H/CURIOSITIES.md).

## PostgreSQL

Full guide: [postgresql.md](/docs/H/database/postgresql.md).

- **ENGINE VALUE.** `postgresql` (the registry also accepts `postgres`).
- **JSON.** PG doesn't like passing in NULL as a JSON value but instead requires `{}` which is unique to PG it seems.
- **JSON.** As with MySQL, MariaDB, and DB2, sending pretty-printed JSON with newlines and so on doesn't work particularly well, so a special JSON_INGEST function is provided to strip out newlines and basically take the JSON as we've laid it out in the Lua migration scripts and work with it.
- **BASE64.** Nothing special here as there are Base64 encode/decode functions available and the output can easily be converted to strings as needed.
- **BROTLI.** Custom [BROTLI UDF](/elements/001-hydrogen/hydrogen/extras/brotli_udf_postgresql/README.md) for decoding brotli data.

## MySQL

Full guide: [mysql.md](/docs/H/database/mysql.md).

MySQL is a **distinct engine** from MariaDB. In configuration use `Engine` (or `Type`) `mysql`. The C registry registers `mysql_get_interface()` separately from `mariadb_get_interface()` (`DB_ENGINE_MYSQL` vs `DB_ENGINE_MARIADB` in [`database_types.h`](/elements/001-hydrogen/hydrogen/src/database/database_types.h)).

- **CLIENT LIBRARIES.** MySQL and MariaDB historically share a great deal of client API surface, and some tooling still looks similar. They are not the same product. Incompatibilities can appear when a query or UDF was exercised only on one of them.
- **JSON.** As with PostgreSQL and DB2, sending pretty-printed JSON with newlines and so on doesn't work particularly well, so a special JSON_INGEST function is provided to strip out newlines and basically take the JSON as we've laid it out in the Lua migration scripts and work with it.
- **BASE64.** Nothing special here as there are Base64 encode/decode functions available and the output can easily be converted to strings as needed.
- **BROTLI.** Custom [BROTLI UDF](/elements/001-hydrogen/hydrogen/extras/brotli_udf_mysql/README.md) for decoding brotli data.
- **INSERT.** MySQL has limitations with INSERT statements that include subqueries referencing the same table being inserted into. Other engines handle this scenario more gracefully, which sometimes requires restructuring our migration SQL for MySQL compatibility.

## MariaDB

Full guide: [mariadb.md](/docs/H/database/mariadb.md).

MariaDB is a **distinct engine** from MySQL. In configuration use `Engine` (or `Type`) `mariadb`. Do not point a `mysql` connection at a MariaDB server (or the reverse) and assume they are interchangeable.

- **DEV USAGE.** MariaDB is what is used for a lot of day-to-day development. That does not make it a MySQL alias. Behaviour can still differ across MariaDB versions, and MySQL-only testing will miss MariaDB issues (and the other way around).
- **JSON.** As with PostgreSQL, MySQL, and DB2, pretty-printed JSON with newlines is handled through JSON_INGEST in the migration path.
- **BASE64.** Encode/decode functions are available, as with MySQL.
- **BROTLI.** There is a [BROTLI UDF under the MySQL extras tree](/elements/001-hydrogen/hydrogen/extras/brotli_udf_mysql/README.md). There is not a separate `extras/brotli_udf_mariadb` directory.

## SQLite

Full guide: [sqlite.md](/docs/H/database/sqlite.md).

- **ENGINE VALUE.** `sqlite`.
- **JSON.** No direct support for JSON datatypes is provided, so we're basically just storing it as text. The JSON parser used by SQLite for extracting data is able to use JSON as we've stored it - far more robust than the other engines in this regard.
- **BASE64.** There are no built-in Base64 encode/decode functions, but they are easily made available through sqlean - a set of SQLite extensions that has these tucked into its crypto library. So that's an additional dependency specifically for SQLite.
- **BROTLI.** Custom [BROTLI UDF](/elements/001-hydrogen/hydrogen/extras/brotli_udf_sqlite/README.md) for decoding brotli data.

## IBM DB2 (LUW)

Full guide: [db2.md](/docs/H/database/db2.md).

- **ENGINE VALUE.** `db2`.
- **TEXT.** While other engines all have generic "text" or "JSON" datatypes that have no set limits, DB2 tends to want hard limits specified. So we're typically using CLOB(1M) for these kinds of things, which is plenty large for most JSON needs and even everything else, but something to be aware of particularly if working with long documents with embedded images, as we're often doing. It can of course be increased to much larger, but this is typically the default unless specifically overridden somewhere.
- **TEXT.** As mentioned earlier, DB2 has a curious restriction where static strings in SQL statements are limited to 32 KB. This has implications for our migrations, where the CSS in themes, and potentially some JSON, could extend beyond 32 KB. This is particularly the case when factoring in the 33.333% overhead of Base64 encoding. A 25 KB file would thus be more than 32 KB. This limitation does not apply to parameter passing, so during normal operation, larger strings can be processed via parameters without issue. In the case of migrations, there are not currently any parameters, nor are there any mechanisms to support parameters easily. And even if there were, we'd still have to somehow get the parameter value into the database, where we'd face the exact same issue. So for now, we're limited to using Brotli+Base64 compression+encoding which, when applied to the typical CSS or JSON we're using, should allow for uncompressed+unencoded files in the range of 150 KB - 200 KB. Which is likely far larger than any individual CSS or JSON file in our project, at least at the migration stage.
- **JSON.** As with PostgreSQL, MySQL, and MariaDB, sending pretty-printed JSON with newlines and so on doesn't work particularly well, so a special JSON_INGEST function is provided to strip out newlines and basically take the JSON as we've laid it out in the Lua migration scripts and work with it.
- **BASE64.** Less fun here. There are some versions of DB2 (z-Series, for example) that have Base64 features natively. LUW doesn't seem to be one of those. So we've written a C-based UDF for Base64 decode to provide support for this, found in the [extras/base64decode_udf_db2](/elements/001-hydrogen/hydrogen/extras/base64decode_udf_db2/README.md) folder. This should be treated as a dependency as the migration scripts rely upon it heavily. Some effort went into this to ensure that it works with our CLOB(1M) size, so not restricted to a 32KB VARCHAR that UDFs might typically default to. This should work on all DB2 variants > 9.7 or so, but has only been officially tested on 11 and 12 so far. Be sure to look over the README carefully if building this for other databases.
- **BROTLI.** Custom [BROTLI UDF](/elements/001-hydrogen/hydrogen/extras/brotli_udf_db2/README.md) for decoding brotli data.
- **PERFORMANCE.** Technically, DB2 should be soundly beating the crap out of everyone else in this party in benchmarks. However, for our migrations, DB2 tends to run at about half the speed of the others. Some time was spent trying to figure out why this is. The culprit seems to be DB2's strong desire to ensure changes are written out to disk before continuing. The others all have caches they write to, not durable storage, so they kind of cheat a little bit. Beyond migrations, we should see DB2 perk up a bit when that isn't the major part of the equation. Don't think of this as a bad thing - DB2 is designed first and foremost to be ultra-reliable. Which it certainly is. Whereas SQLite, in comparison, doesn't even have a database manager and writes everything to a single file. These things are not the same.

## Firebird

Full guide: [firebird.md](/docs/H/database/firebird.md).

- **ENGINE VALUE.** `firebird`.
- **NATIVE AND UDR.** Base64 and SHA-256 are built in. Brotli decompression and `JSON_VALUE` are UDRs under `extras/brotli_udf_firebird` and `extras/json_udf_firebird`. JSON is stored as `BLOB SUB_TYPE TEXT` until Firebird 6.
- **CLI ATTACH AND LOCALE.** Scripts attach `isql-fb` over TCP (`localhost/3050:/path/file.fdb`), never embedded, while SuperServer holds the file. Embedded mode keeps a separate lock table, so its writes are not coherent with the server. Run `isql-fb` under `LC_ALL=C.UTF-8`. Under `LANG=C` it strips non-ASCII bytes from its input, and `Café` is stored as `Caf`.
- **SQL SHAPE.** Multi-row `INSERT … VALUES (…), (…)` is rewritten to `UNION ALL` from `RDB$DATABASE`. `LIMIT` is rewritten to `FETCH FIRST … ROWS ONLY` on the execute path. A singleton `INSERT … RETURNING` uses `isc_dsql_execute2`.
- **WHERE IT SITS.** Firebird replaced the CockroachDB operator slot. Cockroach was a PostgreSQL alias and is not a current engine. Firestore was an earlier attempt at a fifth engine and is historical only. Macros: [database_firebird.md](/docs/He/DATABASES/database_firebird.md).

## YugabyteDB

Full guide: [yugabytedb.md](/docs/H/database/yugabytedb.md). Read that page before setting `Engine`.

YugabyteDB is a **distinct engine** from PostgreSQL in tests and SchemaTool. The name is `yugabytedb` (see [Test 38](/docs/H/tests/test_38_yugabytedb_migrations.md), [Test 40](/docs/H/tests/test_40_auth.md), and [SCHEMATOOL.md](/docs/H/tools/SCHEMATOOL.md)). Placeholders are `$1`, `$2`, … as with PostgreSQL ([PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md)).

It speaks the PostgreSQL wire protocol. Hydrogen's query implementation for that protocol lives under [`src/database/postgresql/`](/elements/001-hydrogen/hydrogen/src/database/postgresql/), and `query.c` includes trailing-whitespace trimming specifically noted as YugabyteDB compatibility.

The C `DatabaseEngine` enum has no separate Yugabyte slot. `database_get_engine_interface()` accepts `postgresql` or `postgres` only for this path — not `yugabytedb`. Test configs set `Engine` from `${env.YUGABYTE_DB_TYPE}`. The substituted value must be `postgresql` or `postgres`, or launch logs `Database engine not available`. This page does not print that environment value.

JSON_INGEST and the PostgreSQL Brotli UDF path are the relevant migration helpers when the connection uses the libpq stack. See the PostgreSQL section above.

## SQL Server

Full guide: [mssql.md](/docs/H/database/mssql.md).

- **ENGINE VALUE.** `mssql`.
- **CONTAINER.** SQL Server 2022 runs as the official Linux image under Podman (`philement-mssql`, TDS port 1433). Developer edition is for development and test. It is not a production license. The client is unixODBC. Test 39 defaults `MSSQL_ODBC_DRIVER` to FreeTDS. Microsoft ODBC Driver 18 is the driver name when that driver is installed. Macros: [database_mssql.md](/docs/He/DATABASES/database_mssql.md). Container scripts: [extras/mssql_server/README.md](/elements/001-hydrogen/hydrogen/extras/mssql_server/README.md).
- **SCHEMA.** `${SCHEMA}` is a dot-prefixed name (`testms.` on Test 39, `demoms.` on the demo matrix) inside database `hydrotst`. Lookup 030 key 5. Dialect id 5.
- **SQL SHAPE.** `RETURNING` is rewritten to `OUTPUT INSERTED.col`. A trailing `WITH` list is moved in front of `INSERT`. `LENGTH(` is rewritten to `LEN(`.
- **JSON AND ENCODING.** JSON is `NVARCHAR(MAX)`. `JSON_VALUE` and `ISJSON` are native. Base64 and SHA-256 are T-SQL functions. Brotli `${COMPRESS_START}` stays unset. The CLR assembly under [extras/brotli_udf_mssql](/elements/001-hydrogen/hydrogen/extras/brotli_udf_mssql/README.md) is not deployed.

## Related documentation

- [database/README.md](/docs/H/database/README.md) — folder index
- [Database subsystem](/docs/H/core/subsystems/database/database.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md)
- [PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md)
- [SECRETS.md](/docs/H/SECRETS.md) — environment variable *names* for documented databases
- [FAQ](/docs/H/core/reference/faq.md) · [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
