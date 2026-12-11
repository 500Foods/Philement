-- Migration: acuranzo_1527.lua
-- Set query_timeout 5000 ms to 30000 and QueryRef 157 to 60000
--
-- queries.query_timeout is milliseconds. Hydrogen converts it to seconds
-- when the query cache loads. Existing rows still store the old default
-- of 5000, which would become 5 seconds. This rewrites those rows to
-- 30000 (30 seconds) and gives QueryRef 157, the transaction fixture,
-- 60000 (60 seconds) so a slow Yugabyte CREATE INDEX can finish.
-- The UPDATE statements use integer literals. The bookkeeping row still
-- takes the current default. A later default change must not rewrite the
-- stored UPDATE text.
-- acuranzo_1387.lua is left as it was applied.
--
-- luacheck: no max line length
-- luacheck: no unused args
--
-- CHANGELOG
-- 1.0.0 - 2026-12-11 - Raise stored query timeouts from 5000 ms to 30000, QueryRef 157 to 60000

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "queries"
cfg.MIGRATION = "1527"

-- ----------------------------------------------------------------------------
-- Forward: rewrite stored millisecond budgets
-- ----------------------------------------------------------------------------
table.insert(queries,{sql=[[

    INSERT INTO ${SCHEMA}${QUERIES} (
        ${QUERIES_INSERT}
    )
    WITH next_query_id AS (
        SELECT COALESCE(MAX(query_id), 0) + 1 AS new_query_id
        FROM ${SCHEMA}${QUERIES}
    )
    SELECT
        new_query_id                                                        AS query_id,
        ${MIGRATION}                                                        AS query_ref,
        ${STATUS_ACTIVE}                                                    AS query_status_a27,
        ${TYPE_FORWARD_MIGRATION}                                           AS query_type_a28,
        ${DIALECT}                                                          AS query_dialect_a30,
        ${QTC_SLOW}                                                         AS query_queue_a58,
        ${TIMEOUT}                                                          AS query_timeout,
        [=[
            UPDATE ${SCHEMA}${QUERIES}
               SET query_timeout = 30000
             WHERE query_timeout = 5000;

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
               SET query_timeout = 60000
             WHERE query_ref = 157
               AND query_type_a28 = ${TYPE_SQL};

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_APPLIED_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_FORWARD_MIGRATION};
        ]=]
                                                                            AS code,
        'Raise query timeouts to 30s and QueryRef 157 to 60s'               AS name,
        [=[
            # Forward Migration ${MIGRATION}: query timeouts

            Rows stored as 5000 milliseconds become 30000 so the engine
            budget stays 30 seconds. QueryRef 157 (type SQL) becomes
            60000 milliseconds, which Hydrogen loads as 60 seconds.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})

-- ----------------------------------------------------------------------------
-- Reverse: restore the old 5000 ms default
-- ----------------------------------------------------------------------------
table.insert(queries,{sql=[[

    INSERT INTO ${SCHEMA}${QUERIES} (
        ${QUERIES_INSERT}
    )
    WITH next_query_id AS (
        SELECT COALESCE(MAX(query_id), 0) + 1 AS new_query_id
        FROM ${SCHEMA}${QUERIES}
    )
    SELECT
        new_query_id                                                        AS query_id,
        ${MIGRATION}                                                        AS query_ref,
        ${STATUS_ACTIVE}                                                    AS query_status_a27,
        ${TYPE_REVERSE_MIGRATION}                                           AS query_type_a28,
        ${DIALECT}                                                          AS query_dialect_a30,
        ${QTC_SLOW}                                                         AS query_queue_a58,
        ${TIMEOUT}                                                          AS query_timeout,
        [=[
            UPDATE ${SCHEMA}${QUERIES}
               SET query_timeout = 5000
             WHERE query_ref = 157
               AND query_type_a28 = ${TYPE_SQL}
               AND query_timeout = 60000;

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
               SET query_timeout = 5000
             WHERE query_timeout = 30000;

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_FORWARD_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_APPLIED_MIGRATION};
        ]=]
                                                                            AS code,
        'Restore query timeouts to 5000 ms'                                 AS name,
        [=[
            # Reverse Migration ${MIGRATION}: query timeouts

            QueryRef 157 (type SQL) returns from 60000 milliseconds to
            5000, then every remaining 30000 millisecond row returns to
            5000. The 157 row is restored first so the second update
            does not leave it at 30000.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})

return queries end
