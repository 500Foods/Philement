-- Migration: acuranzo_1537.lua
-- QueryRef #185 - Register Cell Blob

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-29 - Insert-if-absent for one cell blob

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "queries"
cfg.MIGRATION = "1537"
cfg.QUERY_REF = "185"
cfg.QUERY_NAME = "Register Cell Blob"

-- MySQL rejects CAST AS int and CAST AS varchar(n). char(n) does not pad.
-- MariaDB accepts the MySQL targets, so both engines share them.
-- STORE, ID, and CONTENT_TYPE follow the blob register casts. Do not TRIM
-- those three. The caller compares them as stored by that register.
if engine == "mysql" or engine == "mariadb" then
    cfg.CAST_INTEGER = "signed"
    cfg.CAST_ID = "char(100)"
    cfg.CAST_TYPE = "char(500)"
else
    cfg.CAST_INTEGER = cfg.INTEGER
    cfg.CAST_ID = cfg.VARCHAR_100
    cfg.CAST_TYPE = cfg.VARCHAR_500
end

-- Insert-if-absent on (store, cell_id, id). A duplicate must not update
-- content_type or created_at. A new row reports a positive affected count.
-- A duplicate reports zero. created_at is ${NOW} inside the insert.
-- YugabyteDB uses the postgresql dialect.
-- DB2 and Firebird can both miss under a race; the primary key then raises.
-- The caller treats that unique violation as created false.
local function register_statement()
    local merge_body = [[
USING (
    SELECT
        CAST(:STORE AS ${CAST_ID}) AS store,
        CAST(:CELL_ID AS ${CAST_INTEGER}) AS cell_id,
        CAST(:ID AS ${CAST_ID}) AS id,
        CAST(:BYTE_LEN AS ${CAST_INTEGER}) AS byte_len,
        CAST(:CONTENT_TYPE AS ${CAST_TYPE}) AS content_type
    ${DUMMY_TABLE}
) src
ON b.store = src.store
    AND b.cell_id = src.cell_id
    AND b.id = src.id
WHEN NOT MATCHED THEN
    INSERT (
        store,
        cell_id,
        id,
        byte_len,
        content_type,
        ${COMMON_FIELDS}
    )
    VALUES (
        src.store,
        src.cell_id,
        src.id,
        src.byte_len,
        src.content_type,
        ${COMMON_VALUES}
    )]]

    if engine == "postgresql" or engine == "sqlite" then
        return [[
INSERT INTO ${SCHEMA}blob_cell_objects (
    store,
    cell_id,
    id,
    byte_len,
    content_type,
    ${COMMON_FIELDS}
)
SELECT
    CAST(:STORE AS ${CAST_ID}),
    CAST(:CELL_ID AS ${CAST_INTEGER}),
    CAST(:ID AS ${CAST_ID}),
    CAST(:BYTE_LEN AS ${CAST_INTEGER}),
    CAST(:CONTENT_TYPE AS ${CAST_TYPE}),
    ${COMMON_VALUES}
ON CONFLICT (store, cell_id, id) DO NOTHING]]
    elseif engine == "mysql" or engine == "mariadb" then
        return [[
INSERT IGNORE INTO ${SCHEMA}blob_cell_objects (
    store,
    cell_id,
    id,
    byte_len,
    content_type,
    ${COMMON_FIELDS}
)
SELECT
    CAST(:STORE AS ${CAST_ID}),
    CAST(:CELL_ID AS ${CAST_INTEGER}),
    CAST(:ID AS ${CAST_ID}),
    CAST(:BYTE_LEN AS ${CAST_INTEGER}),
    CAST(:CONTENT_TYPE AS ${CAST_TYPE}),
    ${COMMON_VALUES}]]
    elseif engine == "mssql" then
        return "MERGE ${SCHEMA}blob_cell_objects WITH (HOLDLOCK) AS b\n" .. merge_body .. ";"
    elseif engine == "db2" then
        return "MERGE INTO ${SCHEMA}blob_cell_objects AS b\n" .. merge_body
    elseif engine == "firebird" then
        return "MERGE INTO ${SCHEMA}blob_cell_objects b\n" .. merge_body
    end
    error("blob_cell_objects register has no SQL for engine " .. tostring(engine))
end

local register_sql = register_statement()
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
                ${QTC_SLOW}                                                         AS query_queue_a58,
                ${TIMEOUT}                                                          AS query_timeout,
                [==[
]====] .. register_sql .. [====[
                ]==]                                                                AS code,
                '${QUERY_NAME}'                                                     AS name,
                [==[
                    # QueryRef #${QUERY_REF} - ${QUERY_NAME}

                    Inserts one blob_cell_objects row when (store, cell_id,
                    id) is absent. A duplicate primary key leaves the
                    existing row, including content_type and created_at.
                    There is no UPDATE.

                    The caller reads affected_rows. A new row is a positive
                    count (`created` true). A duplicate is zero (`created`
                    false). This query does not return a created flag.

                    PostgreSQL and SQLite use ON CONFLICT DO NOTHING.
                    YugabyteDB uses the postgresql dialect. MySQL and
                    MariaDB use INSERT IGNORE, which also swallows errors
                    that are not duplicate keys. MSSQL uses MERGE with
                    HOLDLOCK. DB2 and Firebird use MERGE. Those two can
                    both miss when two callers race, and the primary key
                    then raises. Treat that unique violation as created
                    false. The other caller inserted the row.

                    Each parameter name is used once. created_at is the
                    server clock at insert, not a parameter. Bind a string
                    for STORE, ID, and CONTENT_TYPE. Those columns are
                    NOT NULL. Do not TRIM them. The legacy blob register
                    stores the same casts.

                    - STORE (string): store name, 1–32 characters
                    - CELL_ID (integer): positive 32-bit cell
                    - ID (string): sha256: plus 64 lowercase hex
                    - BYTE_LEN (integer): plaintext size
                    - CONTENT_TYPE (string): sniffed type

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

            Internal insert-if-absent for one cell blob. The statement
            differs by engine because no one insert-if-absent form is
            portable, and a conflict must not change the existing row.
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

            Removes the internal SQL row only. blob_cell_objects stays.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
return queries end
