-- Migration: acuranzo_1533.lua
-- Orchestrator tick and prune logs move from info to debug
--
-- Does not replace the orchestrator body. Rewrites only the two
-- per-tick H.log.info calls (tick, pruned) to H.log.debug, so each
-- database keeps its own body: the 1401 receipt scan on lithium and
-- observe, the 1364 body on the philement restore copy, and the
-- 1364 body with EnsureCanvasUser disabled on argent. TICK_MS stays
-- 1000. Warnings, errors, start, shutdown, and job lines stay as
-- they are. Reverse puts both calls back to H.log.info.
-- 2026-12-17 Garnet draft.
--
-- luacheck: no max line length
-- luacheck: no unused args
--
-- CHANGELOG
-- 1.0.0 - 2026-12-17 - Orchestrator tick and pruned log lines at debug

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "scripts"
cfg.MIGRATION = "1533"
cfg.GROUP_NAME = "Orchestrators"
cfg.SCRIPT_NAME = "Orchestrator"

-- ----------------------------------------------------------------------------
-- Forward: tick and pruned log lines at debug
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
            UPDATE ${SCHEMA}scripts
            SET code = REPLACE(
                REPLACE(code,
                    'H.log.info("Orchestrator: tick ',
                    'H.log.debug("Orchestrator: tick '),
                'H.log.info("Orchestrator: pruned ',
                'H.log.debug("Orchestrator: pruned ')
            WHERE group_name = '${GROUP_NAME}'
              AND script_name = '${SCRIPT_NAME}';

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_APPLIED_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_FORWARD_MIGRATION};
        ]=]
                                                                            AS code,
        'Orchestrator tick and pruned log lines at debug'                   AS name,
        [=[
            # Forward Migration ${MIGRATION}: quiet orchestrator tick

            The orchestrator keeps its 1 second loop. The per-tick
            "Orchestrator: tick" line and the "Orchestrator: pruned"
            line move from info to debug, which is below STATE, so
            they no longer reach VictoriaLogs. Each database keeps
            its own orchestrator body.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
-- ----------------------------------------------------------------------------
-- Reverse: tick and pruned log lines back at info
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
            UPDATE ${SCHEMA}scripts
            SET code = REPLACE(
                REPLACE(code,
                    'H.log.debug("Orchestrator: tick ',
                    'H.log.info("Orchestrator: tick '),
                'H.log.debug("Orchestrator: pruned ',
                'H.log.info("Orchestrator: pruned ')
            WHERE group_name = '${GROUP_NAME}'
              AND script_name = '${SCRIPT_NAME}';

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_FORWARD_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_APPLIED_MIGRATION};
        ]=]
                                                                            AS code,
        'Restore orchestrator tick and pruned log lines at info'            AS name,
        [=[
            # Reverse Migration ${MIGRATION}: restore info tick lines

            Puts the per-tick "Orchestrator: tick" and
            "Orchestrator: pruned" lines back to info. The rest of
            each orchestrator body is unchanged.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})

return queries end
