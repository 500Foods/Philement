-- Migration: acuranzo_1519.lua
-- Lookup 060 key 0 Profile Sections: Zoom Levels
--
-- Adds the User Interface / Zoom Levels page (index -18) to the
-- Profile Manager navigator. The zoom values themselves stay in the
-- browser. This row only lists the page.
--
-- luacheck: no max line length
-- luacheck: no unused args
--
-- CHANGELOG
-- 1.0.0 - 2026-11-30 - Profile Sections gain Zoom Levels at index -18

return function(engine, design_name, schema_name, cfg)
local queries = {}

cfg.TABLE = "lookups"
cfg.MIGRATION = "1519"
cfg.LOOKUP_ID = "060"
cfg.KEY_IDX = "0"
-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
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
            UPDATE ${SCHEMA}${TABLE}
            SET collection = ${JSON_INGEST_START}[===[
{
    "default": [
        [
            "General",
            "<fa fa-id-card></fa>",
            "Account",
            -1
        ],
        [
            "General",
            "<fa fa-id-badge></fa>",
            "Names",
            -2
        ],
        [
            "General",
            "<fa fa-address-book></fa>",
            "Addresses",
            -3
        ],
        [
            "General",
            "<fa fa-at></fa>",
            "E-Mail",
            -4
        ],
        [
            "General",
            "<fa fa-phone></fa>",
            "Phone",
            -5
        ],
        [
            "Security",
            "<fa fa-key></fa>",
            "Authentication",
            -6
        ],
        [
            "Security",
            "<fa fa-receipt></fa>",
            "Login History",
            -17
        ],
        [
            "Security",
            "<fa fa-user-key></fa>",
            "Tokens",
            -7
        ],
        [
            "Formatting",
            "<fa fa-globe></fa>",
            "Language",
            -8
        ],
        [
            "Formatting",
            "<fa fa-calendar></fa>",
            "Date Formats",
            -9
        ],
        [
            "Formatting",
            "<fa fa-00></fa>",
            "Number Formats",
            -10
        ],
        [
            "Application",
            "<fa fa-atom-simple></fa>",
            "Startup",
            -11
        ],
        [
            "Application",
            "<fa fa-camera></fa>",
            "Photo",
            -12
        ],
        [
            "Application",
            "<fa fa-bell-concierge></fa>",
            "Concierge",
            -13
        ],
        [
            "Application",
            "<fa fa-note-sticky></fa>",
            "Annotations",
            -14
        ],
        [
            "Application",
            "<fa fa-signs-post></fa>",
            "Tours",
            -15
        ],
        [
            "Application",
            "<fa fa-graduation-cap></fa>",
            "Training",
            -16
        ],
        [
            "User Interface",
            "<fa fa-magnifying-glass-plus></fa>",
            "Zoom Levels",
            -18
        ]
    ],
    "en-US": [
        [
            "General",
            "<fa fa-id-card></fa>",
            "Account",
            -1
        ],
        [
            "General",
            "<fa fa-id-badge></fa>",
            "Names",
            -2
        ],
        [
            "General",
            "<fa fa-address-book></fa>",
            "Addresses",
            -3
        ],
        [
            "General",
            "<fa fa-at></fa>",
            "E-Mail",
            -4
        ],
        [
            "General",
            "<fa fa-phone></fa>",
            "Phone",
            -5
        ],
        [
            "Security",
            "<fa fa-key></fa>",
            "Authentication",
            -6
        ],
        [
            "Security",
            "<fa fa-receipt></fa>",
            "Login History",
            -17
        ],
        [
            "Security",
            "<fa fa-user-key></fa>",
            "Tokens",
            -7
        ],
        [
            "Formatting",
            "<fa fa-globe></fa>",
            "Language",
            -8
        ],
        [
            "Formatting",
            "<fa fa-calendar></fa>",
            "Date Formats",
            -9
        ],
        [
            "Formatting",
            "<fa fa-00></fa>",
            "Number Formats",
            -10
        ],
        [
            "Application",
            "<fa fa-atom-simple></fa>",
            "Startup",
            -11
        ],
        [
            "Application",
            "<fa fa-camera></fa>",
            "Photo",
            -12
        ],
        [
            "Application",
            "<fa fa-bell-concierge></fa>",
            "Concierge",
            -13
        ],
        [
            "Application",
            "<fa fa-note-sticky></fa>",
            "Annotations",
            -14
        ],
        [
            "Application",
            "<fa fa-signs-post></fa>",
            "Tours",
            -15
        ],
        [
            "Application",
            "<fa fa-graduation-cap></fa>",
            "Training",
            -16
        ],
        [
            "User Interface",
            "<fa fa-magnifying-glass-plus></fa>",
            "Zoom Levels",
            -18
        ]
    ]
}
]===]${JSON_INGEST_END}
            WHERE lookup_id = ${LOOKUP_ID}
            AND key_idx = ${KEY_IDX};

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_APPLIED_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_FORWARD_MIGRATION};
        ]=]
                                                                            AS code,
        'Add Zoom Levels to Lookup ${LOOKUP_ID} key ${KEY_IDX}'                                                   AS name,
        [=[
            # Forward Migration ${MIGRATION}: Profile Sections Zoom Levels

            Rewrites Lookup ${LOOKUP_ID} key ${KEY_IDX} (Profile Sections).
            Adds ["User Interface", magnifying-glass icon, "Zoom Levels", -18]
            to default and en-US. The page index matches the Lithium
            profile registry. Zoom values are not stored in this lookup.

        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})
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
        ${QTC_SLOW}                                                         AS query_queue_a58,
        ${TIMEOUT}                                                          AS query_timeout,
        [=[
            UPDATE ${SCHEMA}${TABLE}
            SET collection = ${JSON_INGEST_START}[===[
{
    "default": [
        [
            "General",
            "<fa fa-id-card></fa>",
            "Account",
            -1
        ],
        [
            "General",
            "<fa fa-id-badge></fa>",
            "Names",
            -2
        ],
        [
            "General",
            "<fa fa-address-book></fa>",
            "Addresses",
            -3
        ],
        [
            "General",
            "<fa fa-at></fa>",
            "E-Mail",
            -4
        ],
        [
            "General",
            "<fa fa-phone></fa>",
            "Phone",
            -5
        ],
        [
            "Security",
            "<fa fa-key></fa>",
            "Authentication",
            -6
        ],
        [
            "Security",
            "<fa fa-receipt></fa>",
            "Login History",
            -17
        ],
        [
            "Security",
            "<fa fa-user-key></fa>",
            "Tokens",
            -7
        ],
        [
            "Formatting",
            "<fa fa-globe></fa>",
            "Language",
            -8
        ],
        [
            "Formatting",
            "<fa fa-calendar></fa>",
            "Date Formats",
            -9
        ],
        [
            "Formatting",
            "<fa fa-00></fa>",
            "Number Formats",
            -10
        ],
        [
            "Application",
            "<fa fa-atom-simple></fa>",
            "Startup",
            -11
        ],
        [
            "Application",
            "<fa fa-camera></fa>",
            "Photo",
            -12
        ],
        [
            "Application",
            "<fa fa-bell-concierge></fa>",
            "Concierge",
            -13
        ],
        [
            "Application",
            "<fa fa-note-sticky></fa>",
            "Annotations",
            -14
        ],
        [
            "Application",
            "<fa fa-signs-post></fa>",
            "Tours",
            -15
        ],
        [
            "Application",
            "<fa fa-graduation-cap></fa>",
            "Training",
            -16
        ]
    ],
    "en-US": [
        [
            "General",
            "<fa fa-id-card></fa>",
            "Account",
            -1
        ],
        [
            "General",
            "<fa fa-id-badge></fa>",
            "Names",
            -2
        ],
        [
            "General",
            "<fa fa-address-book></fa>",
            "Addresses",
            -3
        ],
        [
            "General",
            "<fa fa-at></fa>",
            "E-Mail",
            -4
        ],
        [
            "General",
            "<fa fa-phone></fa>",
            "Phone",
            -5
        ],
        [
            "Security",
            "<fa fa-key></fa>",
            "Authentication",
            -6
        ],
        [
            "Security",
            "<fa fa-receipt></fa>",
            "Login History",
            -17
        ],
        [
            "Security",
            "<fa fa-user-key></fa>",
            "Tokens",
            -7
        ],
        [
            "Formatting",
            "<fa fa-globe></fa>",
            "Language",
            -8
        ],
        [
            "Formatting",
            "<fa fa-calendar></fa>",
            "Date Formats",
            -9
        ],
        [
            "Formatting",
            "<fa fa-00></fa>",
            "Number Formats",
            -10
        ],
        [
            "Application",
            "<fa fa-atom-simple></fa>",
            "Startup",
            -11
        ],
        [
            "Application",
            "<fa fa-camera></fa>",
            "Photo",
            -12
        ],
        [
            "Application",
            "<fa fa-bell-concierge></fa>",
            "Concierge",
            -13
        ],
        [
            "Application",
            "<fa fa-note-sticky></fa>",
            "Annotations",
            -14
        ],
        [
            "Application",
            "<fa fa-signs-post></fa>",
            "Tours",
            -15
        ],
        [
            "Application",
            "<fa fa-graduation-cap></fa>",
            "Training",
            -16
        ]
    ]
}
]===]${JSON_INGEST_END}
            WHERE lookup_id = ${LOOKUP_ID}
            AND key_idx = ${KEY_IDX};

            ${SUBQUERY_DELIMITER}

            UPDATE ${SCHEMA}${QUERIES}
              SET query_type_a28 = ${TYPE_FORWARD_MIGRATION}
            WHERE query_ref = ${MIGRATION}
              and query_type_a28 = ${TYPE_APPLIED_MIGRATION};
        ]=]
                                                                            AS code,
        'Remove Zoom Levels from Lookup ${LOOKUP_ID} key ${KEY_IDX}'                                               AS name,
        [=[
            # Reverse Migration ${MIGRATION}: Profile Sections

            Restores the acuranzo_1402.lua Profile Sections collection.
            Zoom Levels (index -18) is removed.

        ]=]
                                                                            AS summary,
        '{}'                                                                AS collection,
        ${COMMON_INSERT}
    FROM next_query_id;

]]})

return queries end
