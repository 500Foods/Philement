-- Migration: acuranzo_1545.lua
-- Creates the oidc_rp_handoffs table

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-30 - Shared OIDC RP handoff store

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "oidc_rp_handoffs"
cfg.MIGRATION = "1545"

local function procedure_sql()
    if engine ~= "mysql" and engine ~= "mariadb" then
        return ""
    end
    return [[
            CREATE PROCEDURE ${SCHEMA}oidc_rp_consume_handoff (
                IN p_hash ${VARCHAR_100},
                IN p_provider ${VARCHAR_100}
            )
            BEGIN
                DECLARE v_payload ${TEXT_BIG};
                DECLARE CONTINUE HANDLER FOR NOT FOUND SET v_payload = NULL;
                START TRANSACTION;
                SELECT payload_enc INTO v_payload
                FROM ${SCHEMA}oidc_rp_handoffs
                WHERE handoff_hash = p_hash
                  AND provider = p_provider
                  AND expires_unix > UNIX_TIMESTAMP()
                LIMIT 1
                FOR UPDATE;
                IF v_payload IS NOT NULL THEN
                    DELETE FROM ${SCHEMA}oidc_rp_handoffs
                    WHERE handoff_hash = p_hash
                      AND provider = p_provider;
                END IF;
                COMMIT;
                SELECT v_payload AS payload_enc;
            END;

            ${SUBQUERY_DELIMITER}

]]
end

local function drop_procedure_sql()
    if engine ~= "mysql" and engine ~= "mariadb" then
        return ""
    end
    return [[
            DROP PROCEDURE IF EXISTS ${SCHEMA}oidc_rp_consume_handoff;

            ${SUBQUERY_DELIMITER}

]]
end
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
            CREATE TABLE ${SCHEMA}${TABLE}
            (
                handoff_hash          ${VARCHAR_100}      NOT NULL,
                provider            ${VARCHAR_100}      NOT NULL,
                payload_enc         ${TEXT_BIG}         NOT NULL,
                expires_unix        ${INTEGER_BIG}      NOT NULL,
                created_unix        ${INTEGER_BIG}      NOT NULL,
                ${PRIMARY}(handoff_hash)
            );

            ${SUBQUERY_DELIMITER}

]====] .. procedure_sql() .. [====[
            CREATE INDEX idx_oidc_rp_handoffs_exp
                ON ${SCHEMA}${TABLE}(expires_unix);

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_APPLIED_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_FORWARD_MIGRATION};
        ]=]
                                                                            AS code,
        'Create ${TABLE} Table'                                             AS name,
        [=[
            # Forward Migration ${MIGRATION}: Create ${TABLE} Table

            One row per OIDC RP handoff. `handoff_hash` is the lowercase
            hex SHA-256 of the raw value (64 characters). The column is
            ${VARCHAR_100} because there is no VARCHAR_64 wide enough
            for a later label and no separate hash type. `provider` is
            the configured provider name, at most 100 characters.

            `payload_enc` is the base64 HOD1 envelope. It is ${TEXT_BIG}
            so a handoff JWT fits. `expires_unix` and `created_unix` are
            Unix seconds in ${INTEGER_BIG}. There are no audit columns.

            The primary key is `handoff_hash`. The index name
            `idx_oidc_rp_handoffs_exp` is under Firebird's 31-character limit.

            MySQL and MariaDB also create `oidc_rp_consume_handoff`. Consume is one
            CALL. The procedure locks the row, deletes it, and returns
            `payload_enc`. A miss returns a row whose payload is NULL.
            Other engines delete in the query file and do not create a
            procedure.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]====]})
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
        ${TYPE_REVERSE_MIGRATION}                                           AS query_type_a28,
        ${DIALECT}                                                          AS query_dialect_a30,
        ${QTC_SLOW}                                                         AS query_queue_a58,
        ${TIMEOUT}                                                          AS query_timeout,
        [=[
]====] .. drop_procedure_sql() .. [====[
            ${DROP_CHECK};

            ${SUBQUERY_DELIMITER}

            DROP TABLE ${SCHEMA}${TABLE};

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_FORWARD_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_APPLIED_MIGRATION};
        ]=]
                                                                            AS code,
        'Drop ${TABLE} Table'                                               AS name,
        [=[
            # Reverse Migration ${MIGRATION}: Drop ${TABLE} Table

            Drops ${TABLE} only. The query files that read it are
            separate migrations. Reverse those first. MySQL and MariaDB
            drop `oidc_rp_consume_handoff` before the table. Other engines have no
            procedure.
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
        ${TYPE_DIAGRAM_MIGRATION}                                           AS query_type_a28,
        ${DIALECT}                                                          AS query_dialect_a30,
        ${QTC_SLOW}                                                         AS query_queue_a58,
        ${TIMEOUT}                                                          AS query_timeout,
        'JSON Table Definition in collection'                               AS code,
        'Diagram Tables: ${SCHEMA}${TABLE}'                                 AS name,
        [=[
            # Diagram Migration ${MIGRATION}

            ## Diagram Tables: ${SCHEMA}${TABLE}

            Shared OIDC RP handoff rows. The plaintext stays inside the
            HOD1 envelope.
        ]=]
                                                                            AS summary,
                                                                            -- DIAGRAM_START
        ${JSON_INGEST_START}
        [=[
            {
                "diagram": [
                    {
                        "object_type": "table",
                        "object_id": "table.${TABLE}",
                        "object_ref": "${MIGRATION}",
                        "table": [
                            {
                                "name": "handoff_hash",
                                "datatype": "${VARCHAR_100}",
                                "nullable": false,
                                "primary_key": true,
                                "unique": false
                            },
                            {
                                "name": "provider",
                                "datatype": "${VARCHAR_100}",
                                "nullable": false,
                                "primary_key": false,
                                "unique": false
                            },
                            {
                                "name": "payload_enc",
                                "datatype": "${TEXT_BIG}",
                                "nullable": false,
                                "primary_key": false,
                                "unique": false
                            },
                            {
                                "name": "expires_unix",
                                "datatype": "${INTEGER_BIG}",
                                "nullable": false,
                                "primary_key": false,
                                "unique": false
                            },
                            {
                                "name": "created_unix",
                                "datatype": "${INTEGER_BIG}",
                                "nullable": false,
                                "primary_key": false,
                                "unique": false
                            }
                        ]
                    }
                ]
            }
        ]=]
        ${JSON_INGEST_END}
                                                                            -- DIAGRAM_END
                                                                            AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
return queries end
