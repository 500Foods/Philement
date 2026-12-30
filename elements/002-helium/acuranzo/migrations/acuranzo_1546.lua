-- Migration: acuranzo_1546.lua
-- Creates the oidc_rp_idp_tokens table

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-30 - Shared OIDC IdP token store

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "oidc_rp_idp_tokens"
cfg.MIGRATION = "1546"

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
                jwt_hash            ${VARCHAR_100}      NOT NULL,
                account_id          ${INTEGER}          NOT NULL,
                provider            ${VARCHAR_100}      NOT NULL,
                idp_sub             ${VARCHAR_500}      NOT NULL,
                idp_sid             ${VARCHAR_500},
                payload_enc         ${TEXT_BIG},
                access_exp_unix     ${INTEGER_BIG}      NOT NULL,
                refresh_exp_unix    ${INTEGER_BIG}      NOT NULL,
                token_version       ${INTEGER_BIG}      NOT NULL,
                refresh_owner       ${VARCHAR_100},
                refresh_until_unix  ${INTEGER_BIG},
                updated_unix        ${INTEGER_BIG}      NOT NULL,
                ${PRIMARY}(jwt_hash)
            );

            ${SUBQUERY_DELIMITER}

            CREATE INDEX idx_oidc_rp_idp_tok_acct
                ON ${SCHEMA}${TABLE}(account_id);

            ${SUBQUERY_DELIMITER}

            CREATE INDEX idx_oidc_rp_idp_tok_sid
                ON ${SCHEMA}${TABLE}(provider, idp_sid);

            ${SUBQUERY_DELIMITER}

            CREATE INDEX idx_oidc_rp_idp_tok_exp
                ON ${SCHEMA}${TABLE}(refresh_exp_unix, access_exp_unix);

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

            One row per Hydrogen JWT that holds sealed IdP tokens.
            `jwt_hash` is the lowercase hex SHA-256 of the Hydrogen
            JWT and matches QueryRef #018. The column is ${VARCHAR_100}.

            `idp_sub` and `idp_sid` are ${VARCHAR_500}. The plan named
            VARCHAR_255, and that macro does not exist. ${VARCHAR_500}
            is the next existing macro longer than 255 characters.
            `idp_sid`, `payload_enc`, `refresh_owner`, and
            `refresh_until_unix` are nullable. `payload_enc` is the
            base64 HOD1 envelope and is not cast: CAST AS ${TEXT} is
            too short. Timestamps are Unix seconds in ${INTEGER_BIG}.

            Index names stay under Firebird's 31-character limit.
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
            separate migrations. Reverse those first.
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

            Sealed IdP access and refresh tokens, keyed by the
            Hydrogen JWT hash.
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
                            {"name": "jwt_hash", "datatype": "${VARCHAR_100}", "nullable": false, "primary_key": true, "unique": false},
                            {"name": "account_id", "datatype": "${INTEGER}", "nullable": false, "primary_key": false, "unique": false},
                            {"name": "provider", "datatype": "${VARCHAR_100}", "nullable": false, "primary_key": false, "unique": false},
                            {"name": "idp_sub", "datatype": "${VARCHAR_500}", "nullable": false, "primary_key": false, "unique": false},
                            {"name": "idp_sid", "datatype": "${VARCHAR_500}", "nullable": true, "primary_key": false, "unique": false},
                            {"name": "payload_enc", "datatype": "${TEXT_BIG}", "nullable": true, "primary_key": false, "unique": false},
                            {"name": "access_exp_unix", "datatype": "${INTEGER_BIG}", "nullable": false, "primary_key": false, "unique": false},
                            {"name": "refresh_exp_unix", "datatype": "${INTEGER_BIG}", "nullable": false, "primary_key": false, "unique": false},
                            {"name": "token_version", "datatype": "${INTEGER_BIG}", "nullable": false, "primary_key": false, "unique": false},
                            {"name": "refresh_owner", "datatype": "${VARCHAR_100}", "nullable": true, "primary_key": false, "unique": false},
                            {"name": "refresh_until_unix", "datatype": "${INTEGER_BIG}", "nullable": true, "primary_key": false, "unique": false},
                            {"name": "updated_unix", "datatype": "${INTEGER_BIG}", "nullable": false, "primary_key": false, "unique": false}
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
