-- Migration: acuranzo_1540.lua
-- QueryRef #188 - Ensure Cell Lock

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-29 - Insert a free cell-lock row when absent

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "queries"
cfg.MIGRATION = "1540"
cfg.QUERY_REF = "188"
cfg.QUERY_NAME = "Ensure Cell Lock"

-- MySQL rejects CAST AS int. signed is a 64-bit integer. MariaDB accepts
-- the same target.
if engine == "mysql" or engine == "mariadb" then
    cfg.CAST_CELL = "signed"
else
    cfg.CAST_CELL = cfg.INTEGER
end

-- Insert cell_id with owner and expires_unix NULL when the row is absent.
-- A conflict leaves the existing owner. A duplicate is success for the
-- caller: affected_rows positive means this call created the row, zero
-- means it was already there. DB2 and Firebird can raise a unique
-- violation under a race. That means the row exists.
-- YugabyteDB uses the postgresql dialect.
local function ensure_statement()
    local merge_body = [[
USING (
    SELECT
        CAST(:CELL_ID AS ${CAST_CELL}) AS cell_id
    ${DUMMY_TABLE}
) src
ON l.cell_id = src.cell_id
WHEN NOT MATCHED THEN
    INSERT (
        cell_id,
        owner,
        expires_unix
    )
    VALUES (
        src.cell_id,
        NULL,
        NULL
    )]]

    if engine == "postgresql" or engine == "sqlite" then
        return [[
INSERT INTO ${SCHEMA}blob_cell_locks (
    cell_id,
    owner,
    expires_unix
)
SELECT
    CAST(:CELL_ID AS ${CAST_CELL}),
    NULL,
    NULL
ON CONFLICT (cell_id) DO NOTHING]]
    elseif engine == "mysql" or engine == "mariadb" then
        return [[
INSERT IGNORE INTO ${SCHEMA}blob_cell_locks (
    cell_id,
    owner,
    expires_unix
)
SELECT
    CAST(:CELL_ID AS ${CAST_CELL}),
    NULL,
    NULL]]
    elseif engine == "mssql" then
        return "MERGE ${SCHEMA}blob_cell_locks WITH (HOLDLOCK) AS l\n" .. merge_body .. ";"
    elseif engine == "db2" then
        return "MERGE INTO ${SCHEMA}blob_cell_locks AS l\n" .. merge_body
    elseif engine == "firebird" then
        return "MERGE INTO ${SCHEMA}blob_cell_locks l\n" .. merge_body
    end
    error("blob_cell_locks ensure has no SQL for engine " .. tostring(engine))
end

local ensure_sql = ensure_statement()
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
]====] .. ensure_sql .. [====[
                ]==]                                                                AS code,
                '${QUERY_NAME}'                                                     AS name,
                [==[
                    # QueryRef #${QUERY_REF} - ${QUERY_NAME}

                    Inserts one blob_cell_locks row for `cell_id` when it
                    is absent. `owner` and `expires_unix` are NULL. A
                    duplicate primary key leaves the existing owner and
                    expiry. There is no UPDATE.

                    The caller treats both outcomes as success. A positive
                    affected_rows means this call created the row. Zero
                    means the row was already there. DB2 and Firebird can
                    raise a unique violation when two callers race. That
                    violation means the row exists. Retry the acquire.

                    Each parameter name is used once.

                    - CELL_ID (integer): positive 32-bit cell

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

            Internal insert of a free cell-lock row. A conflict leaves
            the existing lease.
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

            Removes the internal SQL row only. blob_cell_locks stays.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
return queries end
