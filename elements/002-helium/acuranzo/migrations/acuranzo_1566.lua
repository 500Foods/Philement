-- Migration: acuranzo_1566.lua
-- QueryRef #209 - Claim Blob Upload

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-30 - Insert-if-absent for a signed blob upload jti

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "queries"
cfg.MIGRATION = "1566"
cfg.QUERY_REF = "209"
cfg.QUERY_NAME = "Claim Blob Upload"

-- MySQL rejects CAST AS int and CAST AS varchar(n). char(n) does not pad.
-- CAST AS signed is a 64-bit integer, which covers the token expiry.
-- MariaDB accepts the MySQL targets, so both engines share them.
-- YugabyteDB uses the postgresql dialect before this function runs.
if engine == "mysql" or engine == "mariadb" then
    cfg.CAST_JTI = "char(100)"
    cfg.CAST_STORE = "char(100)"
    cfg.CAST_EXP = "signed"
else
    cfg.CAST_JTI = cfg.VARCHAR_100
    cfg.CAST_STORE = cfg.VARCHAR_100
    cfg.CAST_EXP = cfg.INTEGER_BIG
end

-- Insert-if-absent on (store_name, jti). A duplicate must not move
-- expires_unix. A new row reports a positive affected count. A duplicate
-- reports zero. expires_unix is the token's absolute expiry, not a TTL
-- added to database time. DB2 and Firebird can both miss under a race;
-- the primary key then raises. The caller treats that unique violation
-- as already claimed. Each parameter name is used once.
local function claim_statement()
    local merge_body = [[
USING (
    SELECT
        CAST(:JTI AS ${CAST_JTI}) AS jti,
        CAST(:STORE AS ${CAST_STORE}) AS store_name,
        CAST(:EXPIRES_UNIX AS ${CAST_EXP}) AS expires_unix
    ${DUMMY_TABLE}
) src
ON b.store_name = src.store_name
    AND b.jti = src.jti
WHEN NOT MATCHED THEN
    INSERT (jti, store_name, expires_unix)
    VALUES (src.jti, src.store_name, src.expires_unix)]]

    if engine == "postgresql" or engine == "sqlite" then
        return [[
INSERT INTO ${SCHEMA}blob_upload_claims (jti, store_name, expires_unix)
SELECT
    CAST(:JTI AS ${CAST_JTI}),
    CAST(:STORE AS ${CAST_STORE}),
    CAST(:EXPIRES_UNIX AS ${CAST_EXP})
ON CONFLICT (store_name, jti) DO NOTHING]]
    elseif engine == "mysql" or engine == "mariadb" then
        return [[
INSERT IGNORE INTO ${SCHEMA}blob_upload_claims (jti, store_name, expires_unix)
SELECT
    CAST(:JTI AS ${CAST_JTI}),
    CAST(:STORE AS ${CAST_STORE}),
    CAST(:EXPIRES_UNIX AS ${CAST_EXP})]]
    elseif engine == "mssql" then
        return "MERGE ${SCHEMA}blob_upload_claims WITH (HOLDLOCK) AS b\n" .. merge_body .. ";"
    elseif engine == "db2" then
        return "MERGE INTO ${SCHEMA}blob_upload_claims AS b\n" .. merge_body
    elseif engine == "firebird" then
        return "MERGE INTO ${SCHEMA}blob_upload_claims b\n" .. merge_body
    end
    error("blob_upload_claims claim has no SQL for engine " .. tostring(engine))
end

local statement = claim_statement()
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

                    Insert one signed-upload claim when (store_name, jti) is absent. A duplicate primary key leaves the existing row. There is no UPDATE.

                    The caller reads affected_rows. A new row is a positive count. A duplicate is zero. A query error is not a duplicate.

                    PostgreSQL and SQLite use ON CONFLICT DO NOTHING. YugabyteDB uses the postgresql dialect. MySQL and MariaDB use INSERT IGNORE. MSSQL uses MERGE with HOLDLOCK. DB2 and Firebird use MERGE. Those two can both miss when two callers race, and the primary key then raises. Treat that unique violation as already claimed.

                    Each parameter name is used once. Bind strings for JTI and STORE and an integer for EXPIRES_UNIX. EXPIRES_UNIX is the token expiry in Unix seconds. It is not database time plus a TTL.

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

            Internal insert-if-absent for a signed blob upload jti.
            Apply the blob_upload_claims table before this query.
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
            Reverse this query before dropping blob_upload_claims.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
return queries end
