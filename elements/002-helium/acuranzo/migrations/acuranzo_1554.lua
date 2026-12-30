-- Migration: acuranzo_1554.lua
-- QueryRef #198 - Upsert IdP Tokens

-- luacheck: no max line length
-- luacheck: no unused args

-- CHANGELOG
-- 1.0.0 - 2026-12-30 - Upsert IdP Tokens

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "queries"
cfg.MIGRATION = "1554"
cfg.QUERY_REF = "198"
cfg.QUERY_NAME = "Upsert IdP Tokens"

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
-- idp_sub and idp_sid use VARCHAR_500. There is no VARCHAR_255 macro.
if engine == "mysql" or engine == "mariadb" then
    cfg.CAST_HASH = "char(100)"
    cfg.CAST_SUB = "char(500)"
    cfg.CAST_INT = "signed"
    cfg.CAST_BIG = "signed"
else
    cfg.CAST_HASH = cfg.VARCHAR_100
    cfg.CAST_SUB = cfg.VARCHAR_500
    cfg.CAST_INT = cfg.INTEGER
    cfg.CAST_BIG = cfg.INTEGER_BIG
end
cfg.DB_NOW = db_now()

local function statement_sql()
    if engine == "postgresql" then
        return [[
            INSERT INTO ${SCHEMA}oidc_rp_idp_tokens (
                jwt_hash, account_id, provider, idp_sub, idp_sid,
                payload_enc, access_exp_unix, refresh_exp_unix,
                token_version, refresh_owner, refresh_until_unix, updated_unix
            ) VALUES (
                CAST(:JWT_HASH AS ${CAST_HASH}),
                CAST(:ACCOUNT_ID AS ${CAST_INT}),
                CAST(:PROVIDER AS ${CAST_HASH}),
                CAST(:IDP_SUB AS ${CAST_SUB}),
                NULLIF(CAST(:IDP_SID AS ${CAST_SUB}), ''),
                :PAYLOAD_ENC,
                CAST(:ACCESS_EXP_UNIX AS ${CAST_BIG}),
                CAST(:REFRESH_EXP_UNIX AS ${CAST_BIG}),
                1,
                NULL,
                NULL,
                (${DB_NOW})
            )
            ON CONFLICT (jwt_hash) DO UPDATE SET
                account_id = EXCLUDED.account_id,
                provider = EXCLUDED.provider,
                idp_sub = EXCLUDED.idp_sub,
                idp_sid = EXCLUDED.idp_sid,
                payload_enc = EXCLUDED.payload_enc,
                access_exp_unix = EXCLUDED.access_exp_unix,
                refresh_exp_unix = EXCLUDED.refresh_exp_unix,
                token_version = 1,
                refresh_owner = NULL,
                refresh_until_unix = NULL,
                updated_unix = EXCLUDED.updated_unix
]]
    elseif engine == "sqlite" then
        return [[
            INSERT INTO ${SCHEMA}oidc_rp_idp_tokens (
                jwt_hash, account_id, provider, idp_sub, idp_sid,
                payload_enc, access_exp_unix, refresh_exp_unix,
                token_version, refresh_owner, refresh_until_unix, updated_unix
            ) VALUES (
                CAST(:JWT_HASH AS ${CAST_HASH}),
                CAST(:ACCOUNT_ID AS ${CAST_INT}),
                CAST(:PROVIDER AS ${CAST_HASH}),
                CAST(:IDP_SUB AS ${CAST_SUB}),
                NULLIF(CAST(:IDP_SID AS ${CAST_SUB}), ''),
                :PAYLOAD_ENC,
                CAST(:ACCESS_EXP_UNIX AS ${CAST_BIG}),
                CAST(:REFRESH_EXP_UNIX AS ${CAST_BIG}),
                1,
                NULL,
                NULL,
                (${DB_NOW})
            )
            ON CONFLICT (jwt_hash) DO UPDATE SET
                account_id = EXCLUDED.account_id,
                provider = EXCLUDED.provider,
                idp_sub = EXCLUDED.idp_sub,
                idp_sid = EXCLUDED.idp_sid,
                payload_enc = EXCLUDED.payload_enc,
                access_exp_unix = EXCLUDED.access_exp_unix,
                refresh_exp_unix = EXCLUDED.refresh_exp_unix,
                token_version = 1,
                refresh_owner = NULL,
                refresh_until_unix = NULL,
                updated_unix = EXCLUDED.updated_unix
]]
    elseif engine == "mysql" or engine == "mariadb" then
        return [[
            INSERT INTO ${SCHEMA}oidc_rp_idp_tokens (
                jwt_hash, account_id, provider, idp_sub, idp_sid,
                payload_enc, access_exp_unix, refresh_exp_unix,
                token_version, refresh_owner, refresh_until_unix, updated_unix
            ) VALUES (
                CAST(:JWT_HASH AS ${CAST_HASH}),
                CAST(:ACCOUNT_ID AS ${CAST_INT}),
                CAST(:PROVIDER AS ${CAST_HASH}),
                CAST(:IDP_SUB AS ${CAST_SUB}),
                NULLIF(CAST(:IDP_SID AS ${CAST_SUB}), ''),
                :PAYLOAD_ENC,
                CAST(:ACCESS_EXP_UNIX AS ${CAST_BIG}),
                CAST(:REFRESH_EXP_UNIX AS ${CAST_BIG}),
                1,
                NULL,
                NULL,
                (${DB_NOW})
            )
            ON DUPLICATE KEY UPDATE
                account_id = VALUES(account_id),
                provider = VALUES(provider),
                idp_sub = VALUES(idp_sub),
                idp_sid = VALUES(idp_sid),
                payload_enc = VALUES(payload_enc),
                access_exp_unix = VALUES(access_exp_unix),
                refresh_exp_unix = VALUES(refresh_exp_unix),
                token_version = 1,
                refresh_owner = NULL,
                refresh_until_unix = NULL,
                updated_unix = VALUES(updated_unix)
]]
    elseif engine == "mssql" then
        return [[
            MERGE INTO ${SCHEMA}oidc_rp_idp_tokens WITH (HOLDLOCK) AS t
            USING (

                    SELECT
                        CAST(:JWT_HASH AS ${CAST_HASH}) AS jwt_hash,
                        CAST(:ACCOUNT_ID AS ${CAST_INT}) AS account_id,
                        CAST(:PROVIDER AS ${CAST_HASH}) AS provider,
                        CAST(:IDP_SUB AS ${CAST_SUB}) AS idp_sub,
                        NULLIF(CAST(:IDP_SID AS ${CAST_SUB}), '') AS idp_sid,
                        :PAYLOAD_ENC AS payload_enc,
                        CAST(:ACCESS_EXP_UNIX AS ${CAST_BIG}) AS access_exp_unix,
                        CAST(:REFRESH_EXP_UNIX AS ${CAST_BIG}) AS refresh_exp_unix,
                        (${DB_NOW}) AS updated_unix
            ) src
            ON t.jwt_hash = src.jwt_hash
            WHEN MATCHED THEN
                UPDATE SET
                    account_id = src.account_id,
                    provider = src.provider,
                    idp_sub = src.idp_sub,
                    idp_sid = src.idp_sid,
                    payload_enc = src.payload_enc,
                    access_exp_unix = src.access_exp_unix,
                    refresh_exp_unix = src.refresh_exp_unix,
                    token_version = 1,
                    refresh_owner = NULL,
                    refresh_until_unix = NULL,
                    updated_unix = src.updated_unix
            WHEN NOT MATCHED THEN
                INSERT (
                    jwt_hash, account_id, provider, idp_sub, idp_sid,
                payload_enc, access_exp_unix, refresh_exp_unix,
                token_version, refresh_owner, refresh_until_unix, updated_unix
                ) VALUES (
                    src.jwt_hash, src.account_id, src.provider, src.idp_sub, src.idp_sid,
                    src.payload_enc, src.access_exp_unix, src.refresh_exp_unix,
                    1, NULL, NULL, src.updated_unix
                )
]]
    elseif engine == "db2" then
        return [[
            MERGE INTO ${SCHEMA}oidc_rp_idp_tokens AS t
            USING (

                    SELECT
                        CAST(:JWT_HASH AS ${CAST_HASH}) AS jwt_hash,
                        CAST(:ACCOUNT_ID AS ${CAST_INT}) AS account_id,
                        CAST(:PROVIDER AS ${CAST_HASH}) AS provider,
                        CAST(:IDP_SUB AS ${CAST_SUB}) AS idp_sub,
                        NULLIF(CAST(:IDP_SID AS ${CAST_SUB}), '') AS idp_sid,
                        :PAYLOAD_ENC AS payload_enc,
                        CAST(:ACCESS_EXP_UNIX AS ${CAST_BIG}) AS access_exp_unix,
                        CAST(:REFRESH_EXP_UNIX AS ${CAST_BIG}) AS refresh_exp_unix,
                        (${DB_NOW}) AS updated_unix
                    ${DUMMY_TABLE}
            ) src
            ON t.jwt_hash = src.jwt_hash
            WHEN MATCHED THEN
                UPDATE SET
                    account_id = src.account_id,
                    provider = src.provider,
                    idp_sub = src.idp_sub,
                    idp_sid = src.idp_sid,
                    payload_enc = src.payload_enc,
                    access_exp_unix = src.access_exp_unix,
                    refresh_exp_unix = src.refresh_exp_unix,
                    token_version = 1,
                    refresh_owner = NULL,
                    refresh_until_unix = NULL,
                    updated_unix = src.updated_unix
            WHEN NOT MATCHED THEN
                INSERT (
                    jwt_hash, account_id, provider, idp_sub, idp_sid,
                payload_enc, access_exp_unix, refresh_exp_unix,
                token_version, refresh_owner, refresh_until_unix, updated_unix
                ) VALUES (
                    src.jwt_hash, src.account_id, src.provider, src.idp_sub, src.idp_sid,
                    src.payload_enc, src.access_exp_unix, src.refresh_exp_unix,
                    1, NULL, NULL, src.updated_unix
                )
]]
    elseif engine == "firebird" then
        return [[
            MERGE INTO ${SCHEMA}oidc_rp_idp_tokens t
            USING (

                    SELECT
                        CAST(:JWT_HASH AS ${CAST_HASH}) AS jwt_hash,
                        CAST(:ACCOUNT_ID AS ${CAST_INT}) AS account_id,
                        CAST(:PROVIDER AS ${CAST_HASH}) AS provider,
                        CAST(:IDP_SUB AS ${CAST_SUB}) AS idp_sub,
                        NULLIF(CAST(:IDP_SID AS ${CAST_SUB}), '') AS idp_sid,
                        :PAYLOAD_ENC AS payload_enc,
                        CAST(:ACCESS_EXP_UNIX AS ${CAST_BIG}) AS access_exp_unix,
                        CAST(:REFRESH_EXP_UNIX AS ${CAST_BIG}) AS refresh_exp_unix,
                        (${DB_NOW}) AS updated_unix
                    ${DUMMY_TABLE}
            ) src
            ON t.jwt_hash = src.jwt_hash
            WHEN MATCHED THEN
                UPDATE SET
                    account_id = src.account_id,
                    provider = src.provider,
                    idp_sub = src.idp_sub,
                    idp_sid = src.idp_sid,
                    payload_enc = src.payload_enc,
                    access_exp_unix = src.access_exp_unix,
                    refresh_exp_unix = src.refresh_exp_unix,
                    token_version = 1,
                    refresh_owner = NULL,
                    refresh_until_unix = NULL,
                    updated_unix = src.updated_unix
            WHEN NOT MATCHED THEN
                INSERT (
                    jwt_hash, account_id, provider, idp_sub, idp_sid,
                payload_enc, access_exp_unix, refresh_exp_unix,
                token_version, refresh_owner, refresh_until_unix, updated_unix
                ) VALUES (
                    src.jwt_hash, src.account_id, src.provider, src.idp_sub, src.idp_sid,
                    src.payload_enc, src.access_exp_unix, src.refresh_exp_unix,
                    1, NULL, NULL, src.updated_unix
                )
]]
    end
    error("oidc_rp_idp_tokens has no SQL for engine " .. tostring(engine))
end

local statement = statement_sql()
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

                    Insert or replace one sealed token row. A conflict on jwt_hash resets token_version to 1 and clears the refresh lease. PAYLOAD_ENC is not cast. An empty IDP_SID is stored as NULL. Each parameter name is bound once. updated_unix is database time.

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

            Internal upsert of one OIDC IdP token row.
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

            Removes the internal SQL row only. The store table stays.
        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
return queries end
