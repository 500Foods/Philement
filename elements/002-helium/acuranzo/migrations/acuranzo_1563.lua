-- Migration: acuranzo_1563.lua
-- QueryRef #207 - Record Logout JTI

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-30 - Insert-if-absent for a back-channel logout jti

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "queries"
cfg.MIGRATION = "1563"
cfg.QUERY_REF = "207"
cfg.QUERY_NAME = "Record Logout JTI"

local function db_now()
    if engine == "postgresql" then
        return "CAST(EXTRACT(EPOCH FROM CURRENT_TIMESTAMP) AS BIGINT)"
    elseif engine == "sqlite" then
        return "CAST(strftime('%s','now') AS INTEGER)"
    elseif engine == "mysql" or engine == "mariadb" then
        return "UNIX_TIMESTAMP()"
    elseif engine == "mssql" then
        return "CAST(DATEDIFF_BIG(SECOND, '1970-01-01', SYSUTCDATETIME()) AS BIGINT)"
    elseif engine == "db2" then
        return "BIGINT(DAYS(CURRENT TIMESTAMP - CURRENT TIMEZONE) - DAYS('1970-01-01')) * 86400 + MIDNIGHT_SECONDS(CURRENT TIMESTAMP - CURRENT TIMEZONE)"
    elseif engine == "firebird" then
        return "DATEDIFF(SECOND, TIMESTAMP '1970-01-01 00:00:00', CURRENT_TIMESTAMP)"
    end
    return "CAST(EXTRACT(EPOCH FROM CURRENT_TIMESTAMP) AS BIGINT)"
end

-- MySQL rejects CAST AS int and CAST AS varchar(n). char(n) does not pad.
-- MariaDB accepts the MySQL targets, so both engines share them.
-- YugabyteDB uses the postgresql dialect before this function runs.
if engine == "mysql" or engine == "mariadb" then
    cfg.CAST_HASH = "char(100)"
    cfg.CAST_TTL = "signed"
else
    cfg.CAST_HASH = cfg.VARCHAR_100
    cfg.CAST_TTL = cfg.INTEGER
end
cfg.DB_NOW = db_now()

-- Insert-if-absent on (provider, jti_hash). A duplicate must not move
-- expires_unix. A new row reports a positive affected count. A duplicate
-- reports zero. expires_unix is database time plus TTL_SECONDS.
-- DB2 and Firebird can both miss under a race; the primary key then raises.
-- The caller treats that unique violation as a replay.
local function record_statement()
    local merge_body = [[
USING (
    SELECT
        CAST(:PROVIDER AS ${CAST_HASH}) AS provider,
        CAST(:JTI_HASH AS ${CAST_HASH}) AS jti_hash,
        (${DB_NOW}) + CAST(:TTL_SECONDS AS ${CAST_TTL}) AS expires_unix
    ${DUMMY_TABLE}
) src
ON b.provider = src.provider
    AND b.jti_hash = src.jti_hash
WHEN NOT MATCHED THEN
    INSERT (provider, jti_hash, expires_unix)
    VALUES (src.provider, src.jti_hash, src.expires_unix)]]

    if engine == "postgresql" or engine == "sqlite" then
        return [[
INSERT INTO ${SCHEMA}oidc_rp_logout_jtis (provider, jti_hash, expires_unix)
SELECT
    CAST(:PROVIDER AS ${CAST_HASH}),
    CAST(:JTI_HASH AS ${CAST_HASH}),
    (${DB_NOW}) + CAST(:TTL_SECONDS AS ${CAST_TTL})
ON CONFLICT (provider, jti_hash) DO NOTHING]]
    elseif engine == "mysql" or engine == "mariadb" then
        return [[
INSERT IGNORE INTO ${SCHEMA}oidc_rp_logout_jtis (provider, jti_hash, expires_unix)
SELECT
    CAST(:PROVIDER AS ${CAST_HASH}),
    CAST(:JTI_HASH AS ${CAST_HASH}),
    (${DB_NOW}) + CAST(:TTL_SECONDS AS ${CAST_TTL})]]
    elseif engine == "mssql" then
        return "MERGE ${SCHEMA}oidc_rp_logout_jtis WITH (HOLDLOCK) AS b\n" .. merge_body .. ";"
    elseif engine == "db2" then
        return "MERGE INTO ${SCHEMA}oidc_rp_logout_jtis AS b\n" .. merge_body
    elseif engine == "firebird" then
        return "MERGE INTO ${SCHEMA}oidc_rp_logout_jtis b\n" .. merge_body
    end
    error("oidc_rp_logout_jtis record has no SQL for engine " .. tostring(engine))
end

local statement = record_statement()
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
table.insert(queries,{sql=[====[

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
            INSERT INTO ${SCHEMA}${QUERIES} (
                ${QUERIES_INSERT}
            )
            WITH next_query_id AS (
                SELECT COALESCE(MAX(query_id), 0) + 1 AS new_query_id
                FROM ${SCHEMA}${QUERIES}
            )
            SELECT
                new_query_id                                                        AS query_id,
                ${QUERY_REF}                                                        AS query_ref,
                ${STATUS_ACTIVE}                                                    AS query_status_a27,
                ${TYPE_INTERNAL_SQL}                                                AS query_type_a28,
                ${DIALECT}                                                          AS query_dialect_a30,
                ${QTC_MEDIUM}                                                       AS query_queue_a58,
                ${TIMEOUT}                                                          AS query_timeout,
                [==[
]====] .. statement .. [====[
                ]==]                                                                AS code,
                '${QUERY_NAME}'                                                     AS name,
                [==[
                    # QueryRef #${QUERY_REF} - ${QUERY_NAME}

                    Insert one logout-jti row when (provider, jti_hash) is absent. A duplicate primary key leaves the existing row. There is no UPDATE.

                    The caller reads affected_rows. A new row is a positive count. A duplicate is zero (replay). A query error is not a replay.

                    PostgreSQL and SQLite use ON CONFLICT DO NOTHING. YugabyteDB uses the postgresql dialect. MySQL and MariaDB use INSERT IGNORE. MSSQL uses MERGE with HOLDLOCK. DB2 and Firebird use MERGE. Those two can both miss when two callers race, and the primary key then raises. Treat that unique violation as a replay.

                    Each parameter name is used once. expires_unix is database time plus TTL_SECONDS. Bind strings for PROVIDER and JTI_HASH and an integer for TTL_SECONDS.

                    ## Security Notes

                    - `query_type_a28` is `TYPE_INTERNAL_SQL` (0) so this
                      query is not reachable via the REST API.
                ]==]
                                                                                    AS summary,
                '{}'                                                                AS collection,
                ${COMMON_INSERT}
            FROM next_query_id;

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_APPLIED_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_FORWARD_MIGRATION};
        ]=]
                                                                            AS code,
        'Populate QueryRef #${QUERY_REF} - ${QUERY_NAME}'                   AS name,
        [=[
            # Forward Migration ${MIGRATION}: Populate QueryRef #${QUERY_REF}

            Internal insert-if-absent for a back-channel logout jti hash.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]====]})
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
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
        ${QTC_FAST}                                                         AS query_queue_a58,
        ${TIMEOUT}                                                          AS query_timeout,
        [=[
            DELETE FROM ${SCHEMA}${TABLE}
            WHERE query_ref = ${QUERY_REF}
              AND query_type_a28 = ${TYPE_INTERNAL_SQL};

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_FORWARD_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_APPLIED_MIGRATION};
        ]=]
                                                                            AS code,
        'Remove QueryRef #${QUERY_REF}'                                     AS name,
        [=[
            # Reverse Migration ${MIGRATION}: Remove QueryRef #${QUERY_REF}

            Removes the internal SQL row only. The replay table stays.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
return queries end
