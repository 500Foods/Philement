-- Migration: acuranzo_1541.lua
-- QueryRef #189 - Acquire Cell Lock

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-29 - Conditional acquire or extend of one cell lease

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "queries"
cfg.MIGRATION = "1541"
cfg.QUERY_REF = "189"
cfg.QUERY_NAME = "Acquire Cell Lock"

-- MySQL rejects CAST AS int and CAST AS varchar(n). CAST AS signed is a
-- 64-bit integer, which covers unix seconds. CAST AS char(n) can pad.
-- TRIM the owner so a later string compare of the holder matches.
-- MariaDB accepts the MySQL targets, so both engines share them.
if engine == "mysql" or engine == "mariadb" then
    cfg.CAST_CELL = "signed"
    cfg.CAST_OWNER = "char(100)"
    cfg.CAST_UNIX = "signed"
else
    cfg.CAST_CELL = cfg.INTEGER
    cfg.CAST_OWNER = cfg.VARCHAR_100
    cfg.CAST_UNIX = cfg.INTEGER_BIG
end

-- One conditional write. Each parameter name is bound once, in a source
-- SELECT, then the UPDATE or MERGE reads the aliases. A repeated :NAME
-- becomes two placeholders on engines that use ? and one bound value.
-- The row must already exist (QueryRef 188). A missing row updates
-- nothing.
-- affected_rows 1 means the lease is held. 0 means busy.
-- The same statement extends a lease this holder already owns.
-- MySQL and MariaDB report changed rows, not matched rows. A second
-- extend in the same unix second can report 0 even though this holder
-- still owns the lease. Read the row back before treating 0 as busy.
-- YugabyteDB uses the postgresql dialect. ${DUMMY_TABLE} is only on
-- DB2 and Firebird. The other engines accept SELECT without FROM.
local function acquire_statement()
    local source = [[
        SELECT
            CAST(:CELL_ID AS ${CAST_CELL}) AS cell_id,
            TRIM(CAST(:OWNER AS ${CAST_OWNER})) AS owner,
            CAST(:EXPIRES_UNIX AS ${CAST_UNIX}) AS expires_unix,
            CAST(:NOW_UNIX AS ${CAST_UNIX}) AS now_unix]]
    if engine == "db2" or engine == "firebird" then
        source = source .. "\n        ${DUMMY_TABLE}"
    end

    local held = [[
        l.owner IS NULL
        OR l.owner = src.owner
        OR l.expires_unix IS NULL
        OR l.expires_unix <= src.now_unix]]

    if engine == "postgresql" then
        return [[
UPDATE ${SCHEMA}blob_cell_locks AS l
SET
    owner = src.owner,
    expires_unix = src.expires_unix
FROM (
]] .. source .. [[
) AS src
WHERE
    l.cell_id = src.cell_id
    AND (
        ]] .. held .. [[
    )]]
    elseif engine == "sqlite" then
        return [[
UPDATE ${SCHEMA}blob_cell_locks
SET
    owner = src.owner,
    expires_unix = src.expires_unix
FROM (
]] .. source .. [[
) AS src
WHERE
    ${SCHEMA}blob_cell_locks.cell_id = src.cell_id
    AND (
        ${SCHEMA}blob_cell_locks.owner IS NULL
        OR ${SCHEMA}blob_cell_locks.owner = src.owner
        OR ${SCHEMA}blob_cell_locks.expires_unix IS NULL
        OR ${SCHEMA}blob_cell_locks.expires_unix <= src.now_unix
    )]]
    elseif engine == "mysql" or engine == "mariadb" then
        return [[
UPDATE ${SCHEMA}blob_cell_locks AS l
INNER JOIN (
]] .. source .. [[
) AS src
    ON l.cell_id = src.cell_id
SET
    l.owner = src.owner,
    l.expires_unix = src.expires_unix
WHERE
    ]] .. held
    elseif engine == "mssql" then
        return [[
UPDATE l
SET
    l.owner = src.owner,
    l.expires_unix = src.expires_unix
FROM ${SCHEMA}blob_cell_locks AS l
INNER JOIN (
]] .. source .. [[
) AS src
    ON l.cell_id = src.cell_id
WHERE
    ]] .. held .. ";"
    elseif engine == "db2" then
        return [[
MERGE INTO ${SCHEMA}blob_cell_locks AS l
USING (
]] .. source .. [[
) src
ON l.cell_id = src.cell_id
    AND (
        ]] .. held .. [[
    )
WHEN MATCHED THEN
    UPDATE SET
        owner = src.owner,
        expires_unix = src.expires_unix]]
    elseif engine == "firebird" then
        return [[
MERGE INTO ${SCHEMA}blob_cell_locks l
USING (
]] .. source .. [[
) src
ON l.cell_id = src.cell_id
    AND (
        ]] .. held .. [[
    )
WHEN MATCHED THEN
    UPDATE SET
        owner = src.owner,
        expires_unix = src.expires_unix]]
    end
    error("blob_cell_locks acquire has no SQL for engine " .. tostring(engine))
end

local acquire_sql = acquire_statement()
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
]====] .. acquire_sql .. [====[
                ]==]                                                                AS code,
                '${QUERY_NAME}'                                                     AS name,
                [==[
                    # QueryRef #${QUERY_REF} - ${QUERY_NAME}

                    Sets `owner` and `expires_unix` when the row is free,
                    already held by this owner, or expired. The lease
                    length is chosen by the caller. Thirty seconds is the
                    product lease. The same statement extends a lease this
                    holder already owns.

                    Call QueryRef 188 first so the row exists. This
                    statement does not insert. A missing row updates
                    nothing.

                    affected_rows 1 means the lease is held. affected_rows
                    0 means another holder still owns an unexpired lease.
                    A primary-key conflict on the ensure means another
                    replica created the row. Retry this update.

                    MySQL and MariaDB count changed rows. There is no
                    CLIENT_FOUND_ROWS in this server. A second extend in
                    the same unix second writes the same owner and the
                    same expires_unix, so affected_rows can be 0 while
                    this holder still owns the lease. Read QueryRef 191
                    before treating 0 as busy.

                    Each parameter name is used once, inside a source
                    SELECT. TRIM removes CAST padding from OWNER so a
                    later string compare matches the stored uuid.

                    - CELL_ID (integer): positive 32-bit cell
                    - OWNER (string): uuid text of the holder
                    - EXPIRES_UNIX (integer): unix seconds when the lease ends
                    - NOW_UNIX (integer): unix seconds at this attempt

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

            Internal conditional acquire or extend. The statement differs
            by engine. Each bind name appears once.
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
