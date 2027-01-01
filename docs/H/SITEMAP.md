# SITEMAP.md

This file serves as a sitemap for all Markdown (.md) files in the repository, organized by folder.

## Folder: /

- [README.md](/README.md): Philement monorepo overview
- [AGENTS.md](/AGENTS.md): Repo guide for automated agents
- [CONTRIBUTING.md](/CONTRIBUTING.md): How to contribute (humans and agents)

## Folder: /docs/

- [README.md](/docs/README.md): Master index across elements
- [PLANNING.md](/docs/PLANNING.md): How a phased plan is written and how one phase is worked

## Folder: /docs/H/

- [README.md](/docs/H/README.md): Main Hydrogen project README - eseentially the Table of Contents for the project
- [LICENSE.md](/docs/H/LICENSE.md): Standard MIT License
- [LICENSE.md](/elements/001-hydrogen/hydrogen/LICENSE.md): Standard MIT License (duplicate)
- [INSTRUCTIONS.md](/docs/H/INSTRUCTIONS.md): "Recipe For Success" targetting AI models (or humans!) that are working on the project
- [LUA_GUIDE.md](/docs/H/LUA_GUIDE.md): Intro to Lua and writing scripts against the Hydrogen `H` host API
- [LUA_FEATURES.md](/docs/H/LUA_FEATURES.md): Pure Lua language features and standard library recipes
- [MAIL_GUIDE.md](/docs/H/MAIL_GUIDE.md): Mail Relay, templates, rewrites, and Lua mail handling
- [tools/SCHEMATOOL.md](/docs/H/tools/SCHEMATOOL.md): SchemaTool migration drift auditor (operator guide)
- [tools/SCHEMAHELPER.md](/docs/H/tools/SCHEMAHELPER.md): SchemaHelper interactive SchemaTool front-end (operator guide)
- [RELEASES.md](/RELEASES.md): Version history index and instructions
- [EXAMPLES.md](/docs/H/EXAMPLES.md): Practical end-to-end examples for common Hydrogen tasks
- [DEPLOYMENT.md](/docs/H/DEPLOYMENT.md): Standalone VPS and Kubernetes/DOKS deployment strategies, health checks, with and without databases
- [SECRETS.md](/docs/H/SECRETS.md): Outlines how secrets are managed in the project
- [GETTING_STARTED.md](/docs/H/GETTING_STARTED.md): What Hydrogen is, and how to build, run, and test
- [SETUP.md](/docs/H/SETUP.md): Describes how to setup the dev environment
- [SITEMAP.md](/docs/H/SITEMAP.md): An index to all the Markdown files in the proejct
- [STRUCTURE.md](/docs/H/STRUCTURE.md): An index to all of the files in the project
- [TODO.md](/docs/H/TODO.md): Prioritized incomplete plans and actionable backlog
- [DATABASES.md](/docs/H/DATABASES.md): Multi-engine SQL notes and design constraints
- [database_firebird.md](/docs/He/DATABASES/database_firebird.md): Firebird 4 Helium macros (empty schema, native Base64, Brotli and JSON_VALUE UDRs)
- [database_mssql.md](/docs/He/DATABASES/database_mssql.md): SQL Server Helium macros (dot-prefixed schema, T-SQL Base64 and SHA-256, COMPRESS unset)

## Folder: /docs/H/database

- [PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md): Typed JSON query parameter types
- [PARAMETER_BINDING.md](/docs/H/database/PARAMETER_BINDING.md): Per-engine parameter binding
- [README.md](/docs/H/database/README.md): Index of per-engine database guides
- [postgresql.md](/docs/H/database/postgresql.md): PostgreSQL engine guide (libpq)
- [sqlite.md](/docs/H/database/sqlite.md): SQLite engine guide
- [mysql.md](/docs/H/database/mysql.md): MySQL engine guide (distinct from MariaDB)
- [db2.md](/docs/H/database/db2.md): IBM DB2 (LUW) engine guide
- [mariadb.md](/docs/H/database/mariadb.md): MariaDB engine guide (distinct from MySQL)
- [firebird.md](/docs/H/database/firebird.md): Firebird engine guide
- [yugabytedb.md](/docs/H/database/yugabytedb.md): YugabyteDB engine guide (libpq/registry relationship)
- [mssql.md](/docs/H/database/mssql.md): Microsoft SQL Server engine guide

## Folder: /elements/001-hydrogen/hydrogen/cmake

- [README.md](/elements/001-hydrogen/hydrogen/cmake/README.md): Description of the CMake build system

## Folder: /docs/H/core

- [README.md](/docs/H/core/README.md)
- [ARCHITECTURE.md](/docs/H/core/ARCHITECTURE.md): High-level architecture overview
- [API_OVERVIEW.md](/docs/H/core/API_OVERVIEW.md): Unified API endpoint reference
- [CHAT_SYSTEM.md](/docs/H/core/CHAT_SYSTEM.md): Chat streaming architecture
- [DATABASE_ABSTRACTION.md](/docs/H/core/DATABASE_ABSTRACTION.md): Multi-engine database support
- [ai_integration.md](/docs/H/core/ai_integration.md)
- [api.md](/docs/H/core/subsystems/api/api.md)
- [coding_guidelines.md](/docs/H/core/coding_guidelines.md)
- [configuration.md](/docs/H/core/configuration.md)
- [data_structures.md](/docs/H/core/data_structures.md)
- [database.md](/docs/H/core/subsystems/database/database.md): Database subsystem overview and documentation index
- [developer_onboarding.md](/docs/H/core/developer_onboarding.md)
- [mdns_server.md](/docs/H/core/subsystems/mdnsserver/mdnsserver.md)
- [mdnsclient.md](/docs/H/core/subsystems/mdnsclient/mdnsclient.md)
- [mdnsclient/README.md](/docs/H/core/subsystems/mdnsclient/README.md)
- [oidc_integration.md](/docs/H/core/subsystems/oidc/oidc.md)
- [print_queue.md](/docs/H/core/subsystems/print/print.md)
- [service.md](/docs/H/core/service.md)
- [shutdown_architecture.md](/docs/H/core/shutdown_architecture.md)
- [system_info.md](/docs/H/core/system_info.md)
- [testing.md](/docs/H/core/testing.md)
- [thread_monitoring.md](/docs/H/core/subsystems/threads/threads.md)
- [web_socket.md](/docs/H/core/subsystems/websocket/websocket.md)
- [metrics/README.md](/docs/H/metrics/README.md) - Build metrics documentation

### Folder: /docs/H/core/subsystems/websocket

- [websocket.md](/docs/H/core/subsystems/websocket/websocket.md): WebSocket status interface
- [websocket_chat.md](/docs/H/core/subsystems/websocket/websocket_chat.md): Streaming chat API via WebSocket

### Folder: /docs/H/core/subsystems/conduit

- [README.md](/docs/H/core/subsystems/conduit/README.md): Conduit subsystem overview
- [conduit_api.md](/docs/H/core/subsystems/conduit/conduit_api.md): REST API for database query execution by reference

### Folder: /docs/H/core/subsystems

- [README.md](/docs/H/core/subsystems/README.md): Table of Contents for all Hydrogen subsystems documentation
- [scripting/README.md](/docs/H/core/subsystems/scripting/README.md): Scripting subsystem overview
- [scripting/lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md): Lua host API reference
- [mcp/mcp.md](/docs/H/core/subsystems/mcp/mcp.md): MCP subsystem architecture
- [nats/nats.md](/docs/H/core/subsystems/nats/nats.md): NATS client, cache invalidation, relay, and presence
- [LUA_GUIDE.md](/docs/H/LUA_GUIDE.md): Intro to Lua and practical Hydrogen scripting guide
- [LUA_FEATURES.md](/docs/H/LUA_FEATURES.md): Pure Lua language features and standard library recipes

### Folder: /docs/api/system

- [system_health.md](/docs/H/api/system/system_health.md)
- [system_info.md](/docs/H/api/system/system_info.md)
- [system_version.md](/docs/H/api/system/system_version.md)

### Folder: /docs/api/auth

- [oidc_rp.md](/docs/H/api/auth/oidc_rp.md): OIDC Relying Party endpoints (`/api/auth/oidc/start`, `/callback`, `/handoff`)

### Folder: /docs/api/blob

- [blob_operator.md](/docs/H/api/blob/blob_operator.md): Blob store setup, key, unlock file, and backup split
- [blob_endpoints.md](/docs/H/api/blob/blob_endpoints.md): Probe, put, get, info, and reconcile

### Folder: /docs/api/oidc

- [oidc_endpoints.md](/docs/H/api/oidc/oidc_endpoints.md): OIDC Identity Provider endpoints (`/.well-known`, `/oauth/*`)
- [oidc_oauth21.md](/docs/H/api/oidc/oidc_oauth21.md): OAuth 2.1 keys for stores, the post-login hook, IdP tokens, back-channel logout, and the provisioning brake
- [OIDC_IDP_OPERATOR.md](/docs/H/api/oidc/OIDC_IDP_OPERATOR.md): IdP operator runbook (enable, keys, kill switch, IdP vs RP)

### Folder: /docs/api/mcp

- [mcp_endpoints.md](/docs/H/api/mcp/mcp_endpoints.md): MCP Streamable HTTP listen, PRM, JWT `/api/mcp/status`

### Folder: /docs/api/nats

- [nats_endpoints.md](/docs/H/api/nats/nats_endpoints.md): JWT `GET /api/nats/status` and `GET /api/nats/instances`

### Folder: /docs/api/reporting

- [reporting_endpoints.md](/docs/H/api/reporting/reporting_endpoints.md): Reporting service `image_scale` endpoint (MagickWand, XO format)

### Folder: /docs/api/conduit

- [cap_query.md](/docs/H/api/conduit/cap_query.md): Cap-protected conduit query endpoint
- [script.md](/docs/H/api/conduit/script.md): JWT client Lua script invoke (`POST/GET /api/conduit/script`)
- [webhook.md](/docs/H/api/conduit/webhook.md): Generic signed webhook (`POST /api/conduit/webhook/{hook}`)

### Folder: /docs/deployment

- [docker.md](/docs/H/core/deployment/docker.md)

### Folder: /docs/development

- [ai_development.md](/docs/H/core/development/ai_development.md)
- [coding_guidelines.md](/docs/H/core/development/coding_guidelines.md)

### Folder: /docs/guides

- [print-queue.md](/docs/H/core/guides/print-queue.md)
- [quick-start.md](/docs/H/core/guides/quick-start.md)

### Folder: /docs/guides/use-cases

- [home-workshop.md](/docs/H/core/guides/use-cases/home-workshop.md)
- [print-farm.md](/docs/H/core/guides/use-cases/print-farm.md)

### Folder: /docs/H/plans

- [README.md](/docs/H/plans/README.md): Plans folder index
- [AUTH_FINALE.md](/docs/H/plans/AUTH_FINALE.md): Auth finale (active P0 plan — OIDC, Keycloak, register, MFA, IdP leftovers)
- [TEST_UPGRADES.md](/docs/H/plans/TEST_UPGRADES.md): Blackbox coverage campaign. Test 74, Test 42 back-channel logout, Test 42 account proxy, and Test 42 refresh are done. Next is the Test 42 post-login hook
- [NOTIFICATIONS_PLAN.md](/docs/H/plans/NOTIFICATIONS_PLAN.md): Web Push / Subscribers subsystem plan (Phase 0 draft)
- [FIREBIRD.md](/docs/H/plans/FIREBIRD.md): Firebird engine; retire CockroachDB slot; Firebase teardown
- [SCHEMA_V2_PLAN_COMPLETE.md](/docs/H/plans/complete/SCHEMA_V2_PLAN_COMPLETE.md): SchemaTool / SchemaHelper v2 — eight engines, test and demo wrappers, structural apply, migration-owned default rows (complete 2026-10-07)
- [FIREBASE.md](/docs/H/plans/FIREBASE.md): Stub — Firestore plan superseded
- [MAILRELAY_PLAN.md](/docs/H/plans/complete/MAILRELAY_PLAN_COMPLETE.md): Mail Relay subsystem implementation plan
- [PERSIST_PLAN_COMPLETE.md](/docs/H/plans/complete/PERSIST_PLAN_COMPLETE.md): Mail Relay Persist MySQL/MariaDB fetch SIGSEGV — closed 2026-09-04 (TODO 12d)
- [MIRAGE_PLAN.md](/docs/H/plans/MIRAGE_PLAN.md): Mirage distributed proxy architecture (deferred)
- [ARGENT_PLAN.md](/docs/H/plans/ARGENT_PLAN.md): Bookkeeping pack on the Acuranzo database (`argent_2xxx`). Phase 0 not approved. Tests 32–40 apply it with Acuranzo.
- [UNITY_ASAN_PLAN.md](/docs/H/plans/UNITY_ASAN_PLAN.md): Separate ASAN Unity test variant plan
- [TERMINAL_FIX_PLAN_COMPLETE.md](/docs/H/plans/complete/TERMINAL_FIX_PLAN_COMPLETE.md): End-to-end terminal fix (JWT IP, payload, WebSocket key, iframe postMessage)

### Folder: /docs/H/plans/complete

- [README.md](/docs/H/plans/complete/README.md): Index of completed plans

Completed plans (historical). See also [/docs/H/TODO.md](/docs/H/TODO.md) for active work.

- [AUTH_PLAN_ACURANZO_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_ACURANZO_COMPLETE.md)
- [AUTH_PLAN_API_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_API_COMPLETE.md)
- [AUTH_PLAN_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_COMPLETE.md)
- [AUTH_PLAN_DIAGRAMS_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_DIAGRAMS_COMPLETE.md)
- [AUTH_PLAN_ERRORS_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_ERRORS_COMPLETE.md)
- [AUTH_PLAN_IMPLEMENTATION_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_IMPLEMENTATION_COMPLETE.md)
- [AUTH_PLAN_INTEGRATION_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_INTEGRATION_COMPLETE.md)
- [AUTH_PLAN_OPERATIONS_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_OPERATIONS_COMPLETE.md)
- [AUTH_PLAN_PERFORMANCE_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_PERFORMANCE_COMPLETE.md)
- [AUTH_PLAN_PROGRESS_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_PROGRESS_COMPLETE.md)
- [AUTH_PLAN_REVIEW_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_REVIEW_COMPLETE.md)
- [AUTH_PLAN_SECURITY_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_SECURITY_COMPLETE.md)
- [AUTH_PLAN_TESTS_COMPLETE.md](/docs/H/plans/complete/AUTH_PLAN_TESTS_COMPLETE.md)
- [BLOB_PLAN_COMPLETE.md](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md): Blob archive (Phases 0–9, closed 2026-12-15)
- [CAP_PLAN_QUERY-COMPLETE.md](/docs/H/plans/complete/CAP_PLAN_QUERY-COMPLETE.md)
- [CHAT_FINALE_BEACHHEAD_COMPLETE.md](/docs/H/plans/complete/CHAT_FINALE_BEACHHEAD_COMPLETE.md)
- [CHAT_FINALE_COMPLETE.md](/docs/H/plans/complete/CHAT_FINALE_COMPLETE.md)
- [CHAT_PLAN_ORIGINAL_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_ORIGINAL_COMPLETE.md)
- [CHAT_PLAN_PHASE_13_SUPERSEDED.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_13_SUPERSEDED.md)
- [CHAT_PLAN_SUMMARY_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_SUMMARY_COMPLETE.md)
- [CHAT_PLAN_PHASE_10_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_10_COMPLETE.md)
- [CHAT_PLAN_PHASE_11_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_11_COMPLETE.md)
- [CHAT_PLAN_PHASE_12_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_12_COMPLETE.md)
- [CHAT_PLAN_PHASE_1_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_1_COMPLETE.md)
- [CHAT_PLAN_PHASE_2_5_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_2_5_COMPLETE.md)
- [CHAT_PLAN_PHASE_2_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_2_COMPLETE.md)
- [CHAT_PLAN_PHASE_3_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_3_COMPLETE.md)
- [CHAT_PLAN_PHASE_4_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_4_COMPLETE.md)
- [CHAT_PLAN_PHASE_5_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_5_COMPLETE.md)
- [CHAT_PLAN_PHASE_6_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_6_COMPLETE.md)
- [CHAT_PLAN_PHASE_7_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_7_COMPLETE.md)
- [CHAT_PLAN_PHASE_8_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_8_COMPLETE.md)
- [CHAT_PLAN_PHASE_9_COMPLETE.md](/docs/H/plans/complete/CHAT_PLAN_PHASE_9_COMPLETE.md)
- [CONDUIT_COMPLETE.md](/docs/H/plans/complete/CONDUIT_COMPLETE.md)
- [IMAGE_PLAN_COMPLETE.md](/docs/H/plans/complete/IMAGE_PLAN_COMPLETE.md): Reporting image_scale (Phases 0–7)
- [KEYCLOAK_PLAN_COMPLETE.md](/docs/H/plans/complete/KEYCLOAK_PLAN_COMPLETE.md): Keycloak SSO / OIDC RP ops (superseded by AUTH_FINALE)
- [CONDUIT_DIAGRAMS_COMPLETE.md](/docs/H/plans/complete/CONDUIT_DIAGRAMS_COMPLETE.md)
- [CONDUIT_FIX_COMPLETE.md](/docs/H/plans/complete/CONDUIT_FIX_COMPLETE.md)
- [DATABASE_PLAN_COMPLETE.md](/docs/H/plans/complete/DATABASE_PLAN_COMPLETE.md)
- [FIREBASE_SUPERSEDED.md](/docs/H/plans/complete/FIREBASE_SUPERSEDED.md): Firestore fifth-engine attempt (superseded by FIREBIRD)
- [DATABASE_UPDATE_PLAN_COMPLETE.md](/docs/H/plans/complete/DATABASE_UPDATE_PLAN_COMPLETE.md)
- [FORTIES_COMPLETE.md](/docs/H/plans/complete/FORTIES_COMPLETE.md): Tests 40–47 suite-load robustness
- [LOG_FANOUT_PLAN_COMPLETE.md](/docs/H/plans/complete/LOG_FANOUT_PLAN_COMPLETE.md)
- [LUA_PLAN_COMPLETE.md](/docs/H/plans/complete/LUA_PLAN_COMPLETE.md)
- [LUA_55_PLAN_COMPLETE.md](/docs/H/plans/complete/LUA_55_PLAN_COMPLETE.md): Upgrade embedded Lua 5.4 → 5.5
- [LUA_CLIENT_COMPLETE.md](/docs/H/plans/complete/LUA_CLIENT_COMPLETE.md)
- [MCP_COMPLETE.md](/docs/H/plans/complete/MCP_COMPLETE.md)
- [LIMITS_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/LIMITS_HARDENING_PLAN_COMPLETE.md): MCP limiter, query timeout warnings, blob cell lease (Phases 1–4, closed 2026-12-31)
- [MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md](/docs/H/plans/complete/MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md): MCP and WebServer connection limits and epoll (closed 2026-12-31)
- [NATS_PLAN_COMPLETE.md](/docs/H/plans/complete/NATS_PLAN_COMPLETE.md): NATS client (Phases 0–12, complete 2026-10-06)
- [MAILRELAY_BLACKBOX_PLAN_COMPLETE.md](/docs/H/plans/complete/MAILRELAY_BLACKBOX_PLAN_COMPLETE.md)
- [MDNS_UPGRADE_COMPLETE.md](/docs/H/plans/complete/MDNS_UPGRADE_COMPLETE.md): mDNS RFC server + real client (Phases 0–8)
- [MSSQL_COMPLETE.md](/docs/H/plans/complete/MSSQL_COMPLETE.md): MS SQL Server engine (Lookup 030 key 5). Phases 0-9 complete 2026-10-07
- [MIGRATIONS_COMPLETE.md](/docs/H/plans/complete/MIGRATIONS_COMPLETE.md)
- [OIDC-PLAN_COMPLETE.md](/docs/H/plans/complete/OIDC-PLAN_COMPLETE.md): OIDC RP implementation phase log (superseded by AUTH_FINALE)
- [OIDC_IDP_COMPLETE.md](/docs/H/plans/complete/OIDC_IDP_COMPLETE.md): Hydrogen as OIDC IdP Phases 0–16 (superseded by AUTH_FINALE)
- [OIDC_E2E_LOG_COMPLETE.md](/docs/H/plans/complete/OIDC_E2E_LOG_COMPLETE.md): Real-Keycloak E2E pre-flight (superseded by AUTH_FINALE Phase 11)
- [SCHEMAHELPER_COMPLETE.md](/docs/H/plans/complete/SCHEMAHELPER_COMPLETE.md): SchemaHelper v1 TUI (archived 2026-09-08)
- [SCHEMAHELPER_V2_COMPLETE.md](/docs/H/plans/complete/SCHEMAHELPER_V2_COMPLETE.md): SchemaHelper v2 Target/Instance/progress (archived 2026-09-09)
- [SCHEMATOOL_PLAN_COMPLETE.md](/docs/H/plans/complete/SCHEMATOOL_PLAN_COMPLETE.md): SchemaTool migration drift auditor (CLI 1.7.1)
- [STATIC_COMPLETE.md](/docs/H/plans/complete/STATIC_COMPLETE.md)
- [TERMINAL_PLAN_COMPLETE.md](/docs/H/plans/complete/TERMINAL_PLAN_COMPLETE.md)
- [TEST_40_DEBUG_PLAN_COMPLETE.md](/docs/H/plans/complete/TEST_40_DEBUG_PLAN_COMPLETE.md)
- [TODO_COMPLETE.md](/docs/H/plans/complete/TODO_COMPLETE.md)
- [VICTORIALOGGING_COMPLETE.md](/docs/H/plans/complete/VICTORIALOGGING_COMPLETE.md)

### Folder: /docs/reference

- [faq.md](/docs/H/core/reference/faq.md)
- [glossary.md](/docs/H/core/reference/glossary.md)             │
- [troubleshooting.md](/docs/H/core/reference/troubleshooting.md)
- [api.md](/docs/H/core/reference/api.md)
- [configuration.md](/docs/H/core/reference/configuration.md)
- [data_structures.md](/docs/H/core/reference/data_structures.md)
- [database_architecture.md](/docs/H/core/reference/database_architecture.md)
- [database_configuration.md](/docs/H/core/reference/database_configuration.md)
- [lead_dqm.md](/docs/H/core/reference/lead_dqm.md): Developer guide for Lead Database Queue Manager implementation and operation
- [launch_system_architecture.md](/docs/H/core/reference/launch_system_architecture.md)
- [logging_configuration.md](/docs/H/core/reference/logging_configuration.md)
- [mdns_client_architecture.md](/docs/H/core/reference/mdns_client_architecture.md)
- [mdns_configuration.md](/docs/H/core/reference/mdns_configuration.md)
- [network_architecture.md](/docs/H/core/reference/network_architecture.md)
- [oidc_architecture.md](/docs/H/core/reference/oidc_architecture.md)
- [print_queue_architecture.md](/docs/H/core/reference/print_queue_architecture.md)
- [print_subsystem.md](/docs/H/core/reference/print_subsystem.md)
- [printqueue_configuration.md](/docs/H/core/reference/printqueue_configuration.md)
- [resources_configuration.md](/docs/H/core/reference/resources_configuration.md)
- [smtp_configuration.md](/docs/H/core/reference/smtp_configuration.md)
- [smtp_relay_architecture.md](/docs/H/core/reference/smtp_relay_architecture.md)
- [subsystem_registry_architecture.md](/docs/H/core/reference/subsystem_registry_architecture.md)
- [swagger_architecture.md](/docs/H/core/reference/swagger_architecture.md)
- [swagger_configuration.md](/docs/H/core/reference/swagger_configuration.md)
- [system_architecture.md](/docs/H/core/reference/system_architecture.md)
- [system_info.md](/docs/H/core/reference/system_info.md)
- [terminal_architecture.md](/docs/H/core/reference/terminal_architecture.md)
- [web_socket.md](/docs/H/core/reference/web_socket.md)
- [webserver_configuration.md](/docs/H/core/reference/webserver_configuration.md)
- [webserver_subsystem.md](/docs/H/core/reference/webserver_subsystem.md)
- [websocket_architecture.md](/docs/H/core/reference/websocket_architecture.md)
- [websocket_configuration.md](/docs/H/core/reference/websocket_configuration.md)
- [websocket_subsystem.md](/docs/H/core/reference/websocket_subsystem.md)

### Folder: /docs/reference/launch

- [payload_subsystem.md](/docs/H/core/reference/launch/payload_subsystem.md)
- [threads_subsystem.md](/docs/H/core/reference/launch/threads_subsystem.md)
- [webserver_subsystem.md](/docs/H/core/reference/launch/webserver_subsystem.md)

## Folder: /elements/001-hydrogen/hydrogen/examples

- [README.md](/elements/001-hydrogen/hydrogen/examples/README.md)

## Folder: /extras

- [README.md](/elements/001-hydrogen/hydrogen/extras/README.md): Build scripts and diagnostic tools
- [firebird/README.md](/elements/001-hydrogen/hydrogen/extras/firebird/README.md): Firebird 4.0 install/start (SuperServer + embedded, hydrogen_test/demo.fdb)
- [schematool/README.md](/elements/001-hydrogen/hydrogen/extras/schematool/README.md): SchemaTool quick start (migration drift auditor)

## Folder: /docs/H/tools

- [SCHEMATOOL.md](/docs/H/tools/SCHEMATOOL.md): SchemaTool operator guide
- [SCHEMAHELPER.md](/docs/H/tools/SCHEMAHELPER.md): SchemaHelper operator guide

## Folder: /installer

- [README.md](/elements/001-hydrogen/hydrogen/installer/README.md): Hydrogen installer system documentation

## Folder: /images

- [README.md](/elements/001-hydrogen/hydrogen/images/README.md): Documentation for generated SVG visualization files
- [CLOC_CODE.svg](/elements/001-hydrogen/hydrogen/images/CLOC_CODE.svg): Output of cloc reformatted and rendered as SVG
- [CLOC_STAT.svg](/elements/001-hydrogen/hydrogen/images/CLOC_STAT.svg): Extended statistics based on cloc and rendered as SVG
- [COMPLETE.svg](/elements/001-hydrogen/hydrogen/images/COMPLETE.svg): Latest Test Suite Results table rendered as SVG
- [COVERAGE.svg](/elements/001-hydrogen/hydrogen/images/COVERAGE.svg): Latest Test Suite Coverage table rendered as SVG

## Folder: /payloads

- [README.md](/elements/001-hydrogen/hydrogen/payloads/README.md)

## Folder: /src/api

- [README.md](/elements/001-hydrogen/hydrogen/src/api/README.md)

## Folder: /tests

- [TESTING.md](/docs/H/tests/TESTING.md) - How to use and update the Test Suite
- [README.md](/elements/001-hydrogen/hydrogen/tests/README.md) - How to use and update the Test Suite (duplicate)
- [TESTING_UNITY.md](/docs/H/tests/TESTING_UNITY.md) - How to create new Unity Unit Test Framework tests
- [UNITY.md](/elements/001-hydrogen/hydrogen/tests/UNITY.md) - How to create new Unity Unit Test Framework tests (duplicate)
- [Unity](/elements/001-hydrogen/hydrogen/tests/unity/README.md) - Brief description of Unity

### Folder: /docs/H/tests

- [cloc.md](/docs/H/tests/cloc.md): CLOC (Count Lines of Code) library documentation for code analysis and line counting functionality
- [coverage.md](/docs/H/tests/coverage.md): Comprehensive coverage analysis system documentation including coverage.sh, coverage-common.sh, coverage-unity.sh, coverage-blackbox.sh, and coverage_table.sh
- [coverage-common.md](/docs/H/tests/coverage-common.md): Shared coverage utilities, batch processing, and ignore pattern management
- [coverage-combined.md](/docs/H/tests/coverage-combined.md): Combined coverage calculation and uncovered file identification
- [coverage_table.md](/docs/H/tests/coverage_table.md): Professional ANSI table formatting for coverage metrics display
- [cloc_tables.md](/docs/H/tests/cloc_tables.md): CLOC table generation for metrics reporting without test framework overhead
- [migrations.md](/docs/H/tests/migrations.md): Multi-engine SQL generation and database abstraction for migration testing
- [get_migration_wrapper.md](/docs/H/tests/get_migration_wrapper.md): Command-line interface for database migration SQL generation
- [profile_test_suite.md](/docs/H/tests/profile_test_suite.md): Strace-based performance profiling and system call analysis for test scripts
- [env_utils.md](/docs/H/tests/env_utils.md): Environment utility functions documentation
- [file_utils.md](/docs/H/tests/file_utils.md): File utility functions documentation
- [framework.md](/docs/H/tests/framework.md): Testing framework overview and architecture
- [github-sitemap.md](/docs/H/tests/github-sitemap.md): GitHub repository sitemap
- [LIBRARIES.md](/docs/H/tests/LIBRARIES.md): Table of Contents for modular library scripts in the 'lib/' directory
- [lifecycle.md](/docs/H/tests/lifecycle.md): Test lifecycle management documentation
- [log_output.md](/docs/H/tests/log_output.md): Log output formatting and analysis
- [network_utils.md](/docs/H/tests/network_utils.md): Network utility functions documentation
- [test_00_all.md](/docs/H/tests/test_00_all.md): Test orchestration and execution framework
- [test_01_compilation.md](/docs/H/tests/test_01_compilation.md): Compilation and build verification tests
- [test_02_secrets.md](/docs/H/tests/test_02_secrets.md): Checks validity of key environment variables
- [test_02_shell.md](/docs/H/tests/test_03_shell.md): Checks existence of key environment variables
- [test_04_check_links.md](/docs/H/tests/test_04_check_links.md): Link validation tests
- [test_10_unity.md](/docs/H/tests/test_10_unity.md): Unity testing framework integration
- [test_11_leaks_like_a_sieve.md](/docs/H/tests/test_11_leaks_like_a_sieve.md): Memory leak detection tests
- [test_12_env_variables.md](/docs/H/tests/test_12_env_variables.md): Environment variable validation
- [test_13_crash_handler.md](/docs/H/tests/test_13_crash_handler.md): Crash handling and recovery tests
- [test_14_library_dependencies.md](/docs/H/tests/test_14_library_dependencies.md): Library dependency verification
- [test_15_json_error_handling.md](/docs/H/tests/test_15_json_error_handling.md): JSON error handling tests
- [test_16_shutdown.md](/docs/H/tests/test_16_shutdown.md): Shutdown sequence testing
- [test_17_startup_shutdown.md](/docs/H/tests/test_17_startup_shutdown.md): Startup and shutdown lifecycle tests
- [test_18_signals.md](/docs/H/tests/test_18_signals.md): Signal handling tests
- [test_19_socket_rebind.md](/docs/H/tests/test_19_socket_rebind.md): Socket rebinding tests
- [test_20_api_prefix.md](/docs/H/tests/test_20_api_prefix.md): API prefix configuration tests
- [test_21_system_endpoints.md](/docs/H/tests/test_21_system_endpoints.md): System endpoint functionality tests
- [test_22_swagger.md](/docs/H/tests/test_22_swagger.md): Swagger documentation tests
- [test_23_websockets.md](/docs/H/tests/test_23_websockets.md): WebSocket server functionality and integration tests
- [test_24_uploads.md](/docs/H/tests/test_24_uploads.md): File upload functionality tests
- [test_48_mdns.md](/docs/H/tests/test_48_mdns.md): mDNS server and client functionality and integration tests
- [test_26_terminal.md](/docs/H/tests/test_26_terminal.md): Terminal functionality, payload serving, and WebSocket connections
- [test_27_reporting_image_scale.md](/docs/H/tests/test_27_reporting_image_scale.md): Reporting image_scale endpoint (ImageMagick)
- [test_30_database.md](/docs/H/tests/test_30_database.md): All Engines Parallel Operational Test
- [test_31_migrations.md](/docs/H/tests/test_31_migrations.md): Database migration validation
- [test_32_postgresql_migrations.md](/docs/H/tests/test_32_postgresql_migrations.md): PostgreSQL migration performance test
- [test_33_mysql_migrations.md](/docs/H/tests/test_33_mysql_migrations.md): MySQL migration performance test
- [test_34_sqlite_migrations.md](/docs/H/tests/test_34_sqlite_migrations.md): SQLite migration performance test
- [test_35_db2_migrations.md](/docs/H/tests/test_35_db2_migrations.md): DB2 migration performance test
- [test_36_mariadb_migrations.md](/docs/H/tests/test_36_mariadb_migrations.md): MariaDB migration performance test
- [test_37_firebird_migrations.md](/docs/H/tests/test_37_firebird_migrations.md): Firebird migration performance test
- [test_38_yugabytedb_migrations.md](/docs/H/tests/test_38_yugabytedb_migrations.md): YugabyteDB migration performance test
- [test_39_mssql_migrations.md](/docs/H/tests/test_39_mssql_migrations.md): MSSQL migration performance test
- [test_40_auth.md](/docs/H/tests/test_40_auth.md): Authentication endpoints testing (JWT tokens across multiple database engines)
- [test_41_exercise_asan.md](/docs/H/tests/test_41_exercise_asan.md): Memory exercise ASAN (500 concurrent auths, 6 DBs + LSAN; YugabyteDB disabled)
- [test_44_exercise_native.md](/docs/H/tests/test_44_exercise_native.md): Memory exercise native RSS (5000 concurrent auths, 6 DBs; suite-parallel with test 41)
- [test_42_oidc_rp.md](/docs/H/tests/test_42_oidc_rp.md): OIDC Relying Party - end-to-end authentication flow testing
- [test_45_oidc_idp.md](/docs/H/tests/test_45_oidc_idp.md): OIDC Identity Provider - discovery, authorize/login, PKCE token, userinfo, refresh
- [test_43_scripting.md](/docs/H/tests/test_43_scripting.md): Scripting subsystem end-to-end testing
- [test_46_conduit_script.md](/docs/H/tests/test_46_conduit_script.md): Conduit script invoke blackbox (JWT + Api.Echo)
- [test_63_conduit_webhook.md](/docs/H/tests/test_63_conduit_webhook.md): Conduit webhook ingress blackbox (HMAC sha256/sha256-timestamp, alias, ports 1563x)
- [test_47_mcp.md](/docs/H/tests/test_47_mcp.md): MCP Streamable HTTP blackbox (JWT + Mcp.Echo)
- [test_73_argent_mcp.md](/docs/H/tests/test_73_argent_mcp.md): Argent MCP tools on eight engines (ports 1573x / 1574x)
- [test_62_nats.md](/docs/H/tests/test_62_nats.md): NATS client blackbox (local nats-server, ports 5620–5629; JWT status/instances endpoints)
- [test_50_conduit_query.md](/docs/H/tests/test_50_conduit_query.md): Single public query endpoint testing
- [test_51_conduit_queries.md](/docs/H/tests/test_51_conduit_queries.md): Conduit multiple queries endpoint testing
- [test_52_conduit_auth_query.md](/docs/H/tests/test_52_conduit_auth_query.md): Authenticated single query endpoint
- [test_53_conduit_auth_queries.md](/docs/H/tests/test_53_conduit_auth_queries.md): Authenticated batch query endpoint
- [test_54_conduit_alt_query.md](/docs/H/tests/test_54_conduit_alt_query.md): Cross-database single query with override
- [test_64_queryref_transactions.md](/docs/H/tests/test_64_queryref_transactions.md): Runtime QueryRef transaction blocks (QueryRefs 156–158, port 5640)
- [test_55_conduit_alt_queries.md](/docs/H/tests/test_55_conduit_alt_queries.md): Cross-database batch query with override
- [test_56_cap_query.md](/docs/H/tests/test_56_cap_query.md): Conduit cap_query negative paths and protected INSERT fallback (port 5560)
- [test_57_mailrelay_outbound.md](/docs/H/tests/test_57_mailrelay_outbound.md): Mail Relay outbound delivery testing
- [test_58_mailrelay_api.md](/docs/H/tests/test_58_mailrelay_api.md): Mail Relay authenticated API end-to-end testing
- [test_59_auth_chat.md](/docs/H/tests/test_59_auth_chat.md): Authenticated chat REST and WebSocket against a local mock LLM (ports 15900–15902)
- [test_61_mailrelay_inbound.md](/docs/H/tests/test_61_mailrelay_inbound.md): Mail Relay inbound SMTP listener (sink 5580, inbound 5581)
- [test_60_performance.md](/docs/H/tests/test_60_performance.md): Performance benchmarking across databases
- OIDC RP Library Documentation:
  - [oidc_rp_helpers.md](/docs/H/tests/oidc_rp_helpers.md)
  - [oidc_rp_helpers_callback.md](/docs/H/tests/oidc_rp_helpers_callback.md)
  - [oidc_rp_helpers_link.md](/docs/H/tests/oidc_rp_helpers_link.md)
  - [oidc_rp_helpers_provision.md](/docs/H/tests/oidc_rp_helpers_provision.md)
  - [oidc_rp_helpers_default.md](/docs/H/tests/oidc_rp_helpers_default.md)
  - [oidc_rp_helpers_roles.md](/docs/H/tests/oidc_rp_helpers_roles.md)
- [conduit_utils.md](/docs/H/tests/conduit_utils.md): Conduit endpoint testing utilities
- [test_70_installer.md](/docs/H/tests/test_70_installer.md): Standalone installer building test
- [test_71_database_diagrams.md](/docs/H/tests/test_71_database_diagrams.md): Standalone installer building test
- [test_89_coverage.md](/docs/H/tests/test_89_coverage.md): Build system coverage information
- [test_90_markdownlint.md](/docs/H/tests/test_90_markdownlint.md): Markdown linting tests
- [test_91_cppcheck.md](/docs/H/tests/test_91_cppcheck.md): C/C++ static analysis tests
- [test_92_shellcheck.md](/docs/H/tests/test_92_shellcheck.md): Shell script linting tests
- [test_93_jsonlint.md](/docs/H/tests/test_93_jsonlint.md): JSON validation tests
- [test_94_eslint.md](/docs/H/tests/test_94_eslint.md): JavaScript linting tests
- [test_95_stylelint.md](/docs/H/tests/test_95_stylelint.md): CSS linting tests
- [test_96_htmlhint.md](/docs/H/tests/test_96_htmlhint.md): HTML validation tests
- [test_97_xmlstarlet.md](/docs/H/tests/test_97_xmlstarlet.md): XML/SVG validation tests
- [test_98_luacheck.md](/docs/H/tests/test_98_luacheck.md): Lua validation tests
- [test_99_code_size.md](/docs/H/tests/test_99_code_size.md): Code size analysis and metrics
