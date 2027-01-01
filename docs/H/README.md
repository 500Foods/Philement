# Hydrogen

## Overview

Hydrogen is a high-performance, multithreaded C server. It is meant to be a compact local appliance host, not a cloud account or a sidecar for every concern. 3D printing is one intended use; the same process is usable for other scriptable appliances.

It already includes:

- Web server and a REST API
- WebSocket server for real-time messaging
- In-process Lua scripting against a sandboxed host API
- MCP (Model Context Protocol) endpoint
- NATS client for cross-instance cache invalidation, WebSocket relay, and presence
- Multi-engine database client — eight engines: PostgreSQL, YugabyteDB, MySQL, MariaDB, SQLite, DB2, Firebird, and Microsoft SQL Server. MySQL is not MariaDB. PostgreSQL is not YugabyteDB
- mDNS client and server
- Thread-safe JSON queues
- Print queue, mail relay, and an OIDC provider

Extensibility is mostly Lua or data in the database layer. Changing the C host is a normal, tested patch when a primitive is actually missing.

Its modular architecture and emphasis on performance make it an elemental core for Philement and for broader applications.

## Intended Audience & Requirements

Hydrogen is currently designed for technical users who:

- Are comfortable working with Linux-based systems
- Have experience with command-line interfaces and system configuration
- Understand basic networking concepts and server administration
- Are familiar with development tools and building software from source

**Platform Support:**

- Primary Platform: Linux-based systems - Fedora and Ubuntu to start with.

## Table of Contents

### Getting Started

- [**Getting Started**](/docs/H/GETTING_STARTED.md) - What Hydrogen is, and how to build, run, and test
- [**Quick Start Guide**](/docs/H/core/guides/quick-start.md) - Clone, build with CMake, run, and curl `/api/system/health`
- [**Build Environment**](/docs/H/SETUP.md) - Build and runtime requirements, environment setup
- [**Secrets Management**](/docs/H/SECRETS.md) - Environment variables and security configuration
- [**Testing Suite**](/elements/001-hydrogen/hydrogen/tests/README.md) - Unity unit tests and blackbox tests
- [**Project Structure**](/docs/H/STRUCTURE.md) - Complete file organization and architecture overview
- [**Contributing**](/CONTRIBUTING.md) - How to contribute, for people and agents
- [**Curiosities**](/docs/H/CURIOSITIES.md) - Conventions and Curiosities worth noting before proceeding
- [**Lua Guide**](/docs/H/LUA_GUIDE.md) - Intro to Lua and writing Hydrogen host-API scripts
- [**Lua Features**](/docs/H/LUA_FEATURES.md) - Pure Lua language features and standard library recipes
- [**Mail Guide**](/docs/H/MAIL_GUIDE.md) - Mail Relay, templates, rewrites, and Lua mail handling
- [**Examples**](/docs/H/EXAMPLES.md) - Practical end-to-end examples for common Hydrogen tasks
- [**SchemaTool**](/docs/H/tools/SCHEMATOOL.md) - Migration drift auditor (Lua migrations vs live `queries`)
- [**SchemaHelper**](/docs/H/tools/SCHEMAHELPER.md) - Interactive SchemaTool front-end (review queue + packets); plan (complete 2026-10-07): [`SCHEMA_V2_PLAN_COMPLETE.md`](/docs/H/plans/complete/SCHEMA_V2_PLAN_COMPLETE.md); v2 archive: [`SCHEMAHELPER_V2_COMPLETE.md`](/docs/H/plans/complete/SCHEMAHELPER_V2_COMPLETE.md)
- [**Databases**](/docs/H/DATABASES.md) - Eight engines: PostgreSQL, YugabyteDB, MySQL, MariaDB, SQLite, DB2, Firebird, and MSSQL (MySQL ≠ MariaDB; PostgreSQL ≠ YugabyteDB)
- [**Deployment Guide**](/docs/H/DEPLOYMENT.md) - Standalone VPS and Kubernetes/DOKS deployment, health checks, with and without databases
- [**Release Notes**](/RELEASES.md) - Detailed version history and changes
- [**Markdown Site Map**](/docs/H/SITEMAP.md) - Index to all Markdown files in this repository
- [**Project TODO**](/docs/H/TODO.md) - Prioritized incomplete plans (actionable backlog)
- [**Phased plans**](/docs/PLANNING.md) - One phase per conversation, and the close-out written before a phase is marked complete

### For Agents

- [**Repo agent guide**](/AGENTS.md) - Philement layout, commands, and conventions
- [**Hydrogen agent guide**](/elements/001-hydrogen/AGENTS.md) - Hydrogen session map and convention card
- [**AI Instructions**](/docs/H/INSTRUCTIONS.md) - Development contract (wins if guides disagree)
- [**AI Prompts**](/docs/H/PROMPTS.md) - Development prompts

### Generated Content

- [**Release Notes**](/releases/README.md) - Release notes
- [**Build Metrics**](/docs/H/metrics/README.md) - Daily build metrics and quality tracking
- [**Planning**](/docs/H/plans/README.md) - Planning documents, TO-DO lists, that kind of thing

### Core Documentation

- [**Documentation Hub**](/docs/H/core/README.md) - Start here for comprehensive overview
- [**Architecture Overview**](/docs/H/core/ARCHITECTURE.md) - High-level architectural patterns
- [**API Overview**](/docs/H/core/API_OVERVIEW.md) - All endpoints in one place
- [**Chat System**](/docs/H/core/CHAT_SYSTEM.md) - AI chat streaming architecture
- [**Database Abstraction**](/docs/H/core/DATABASE_ABSTRACTION.md) - Multi-engine database layer
- [**Subsystems Documentation**](/docs/H/core/subsystems/README.md) - Overview of all Hydrogen subsystems
- [**Scripting / Lua API**](/docs/H/core/subsystems/scripting/README.md) - In-server Lua scripting subsystem
- [**MCP Server**](/docs/H/core/subsystems/mcp/mcp.md) - Model Context Protocol (Streamable HTTP + Lua tools)
- [**NATS**](/docs/H/core/subsystems/nats/nats.md) - Cross-instance cache invalidation, WebSocket relay, and presence
- [**Lua Guide**](/docs/H/LUA_GUIDE.md) - Human-oriented intro to Lua and the `H` host API
- [**Lua Features**](/docs/H/LUA_FEATURES.md) - Pure Lua language features (strings, tables, numbers, dates)
- [**Mail Guide**](/docs/H/MAIL_GUIDE.md) - Mail Relay pipeline, rewrites, events, and Lua `H.mail`
- [**Developer Onboarding**](/docs/H/core/developer_onboarding.md) - Visual architecture overview and code navigation
- [**AI Integration**](/docs/H/core/ai_integration.md) - AI capabilities and implementations

### Modules (aka plugins or extensions)

- [**GAIUS**](/docs/H/modules/GAIUS.md) - Support for the [GAIUS](https://www.gaiusmodel.com) project.

### Technical References

- [**API Documentation**](/docs/H/core/subsystems/api/api.md) - REST API reference and implementation details
- [**Configuration Guide**](/docs/H/core/configuration.md) - System configuration and settings
- [**Data Structures**](/docs/H/core/data_structures.md) - Core data structures and interfaces
- [**Testing Framework**](/docs/H/core/testing.md) - Testing documentation and procedures

### Architecture & Design

- [**Service Architecture**](/docs/H/core/service.md) - Service management and lifecycle
- [**Shutdown Architecture**](/docs/H/core/shutdown_architecture.md) - Graceful shutdown procedures
- [**Thread Monitoring**](/docs/H/core/subsystems/threads/threads.md) - Thread management and monitoring
- [**WebSocket Implementation**](/docs/H/core/subsystems/websocket/websocket.md) - WebSocket server architecture and keepalive mechanism
- [**WebSocket Chat**](/docs/H/core/subsystems/websocket/websocket_chat.md) - Chat message handling via WebSocket protocol
- [**Mirage Proxy**](/docs/H/core/subsystems/mirage/mirage.md) - WebSocket tunneling for remote device access
- [**mDNS Server**](/docs/H/core/subsystems/mdnsserver/mdnsserver.md) - Service discovery implementation
- [**mDNS Client**](/docs/H/core/subsystems/mdnsclient/mdnsclient.md) - Service browse/resolve client and registry
- [**Print Queue System**](/docs/H/core/subsystems/print/print.md) - 3D printing queue management
- [**OIDC Integration**](/docs/H/core/subsystems/oidc/oidc.md) - OpenID Connect IdP overview
- [**OIDC IdP Endpoints**](/docs/H/api/oidc/oidc_endpoints.md) - Discovery, authorize, token, userinfo, JWKS
- [**OIDC IdP Operator**](/docs/H/api/oidc/OIDC_IDP_OPERATOR.md) - Enable, keys, kill switch, IdP vs RP
- [**OIDC RP Endpoints**](/docs/H/api/auth/oidc_rp.md) - Hydrogen as Keycloak client
- [**MCP Endpoints**](/docs/H/api/mcp/mcp_endpoints.md) - Streamable HTTP listen, PRM, `/api/mcp/status`
- [**NATS Endpoints**](/docs/H/api/nats/nats_endpoints.md) - JWT `GET /api/nats/status` and `GET /api/nats/instances`
- [**Blob stores**](/docs/H/api/blob/blob_operator.md) - Shared archive, key, unlock file, and backup split
- [**Blob endpoints**](/docs/H/api/blob/blob_endpoints.md) - Probe, put, get, info, and reconcile
- [**System Information**](/docs/H/core/system_info.md) - System monitoring and reporting

### Implementation Notes

- [**Database**](/docs/H/plans/complete/DATABASE_PLAN_COMPLETE.md) - Implementation plan for Database subsystem
- [**Migrations**](/docs/H/plans/complete/MIGRATIONS_COMPLETE.md) - Performance improvements to the Migration system
- [**Conduit**](/docs/H/plans/complete/CONDUIT_COMPLETE.md) - Implementation plan for Conduit Service endpoints
- [**Auth Finale**](/docs/H/plans/AUTH_FINALE.md) - Remaining OIDC / Keycloak / auth work (active)
- [**NATS**](/docs/H/plans/complete/NATS_PLAN_COMPLETE.md) - Cross-instance result-cache invalidation (Phases 0–12 complete 2026-10-06)
- [**Blob archive**](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md) - Content-addressed ciphertext store (Phases 0–9 complete 2026-12-15)
- [**Notifications / Subscribers**](/docs/H/plans/NOTIFICATIONS_PLAN.md) - Web Push backend plan (Phase 0 draft; after NATS)
- [**Firebird**](/docs/H/plans/FIREBIRD.md) - Firebird engine; replace CockroachDB slot; Firebase teardown
- [**MSSQL**](/docs/H/plans/complete/MSSQL_COMPLETE.md) - MS SQL Server engine (Lookup 030 key 5). Linux container under Podman. Phases 0-9 complete 2026-10-07
- [**Argent**](/docs/H/plans/ARGENT_PLAN.md) - Bookkeeping pack on the Acuranzo database (`argent_2xxx`). Phases 0–16. Phases 1–3 applied 2026-10-07. Phase 9 closed on the 2029 apply. Phase 10 closed on Test 71 3.2.0 (1490 passed, 0 failed). Phase 11 closed 2026-10-08 on the forward load plus Test 73. The reverse half of tests 32–39 was not run. Phase 12 closed 2026-10-08 on Test 73 1.0.4 `test_73_20261008_145836` (276/276 on all eight engines). Phase 13 closed 2026-10-08. Andrew reported that all Unity tests pass and `mkp` passes. He did not quote a count. Phase 14 closed 2026-10-08 on Test 73 1.0.5 `test_73_20261008_173729` (300/300 on all eight engines, harness 22/22, 314.196s). Phase 15 closed 2026-10-08 on Test 73 1.0.7 diagnostics `test_73_20261008_221958` (321/321 on all eight engines, harness 22 pass, 0 fail, 328.966s). Every engine log shows argent AVAIL = LOAD = APPLY = 2069. Work item 15.4 is checked. The full Test 31 harness was not run. Tests 32–39 were not in this report. Phase 16 opened 2026-10-08 and is waiting on Andrew. No new migration. The agent does not apply.
- [**Auth**](/docs/H/plans/complete/AUTH_PLAN_COMPLETE.md) - Implementation plan for Auth subsystem (historical)
- [**MCP**](/docs/H/plans/complete/MCP_COMPLETE.md) - MCP server subsystem (Phases 0–14)
- [**MHD connection limits**](/docs/H/plans/complete/MHD_CONNECTION_HARDENING_PLAN_COMPLETE.md) - MCP and WebServer connection limits and epoll (closed 2026-12-31)
- [**Limits hardening**](/docs/H/plans/complete/LIMITS_HARDENING_PLAN_COMPLETE.md) - MCP limiter, query timeout warnings, blob cell lease (Phases 1–4, closed 2026-12-31)
- [**Conduit REST API**](/docs/H/core/subsystems/conduit/conduit_api.md) - Database query by reference

### Examples & Implementation

- [**Examples Overview**](/elements/001-hydrogen/hydrogen/examples/README.md) - Code examples and implementations
- [**Build Scripts & Utilities**](/elements/001-hydrogen/hydrogen/extras/README.md) - Build scripts and diagnostic tools
- [**API Implementation**](/elements/001-hydrogen/hydrogen/src/api/README.md) - API implementation details
- [**Payload System**](/elements/001-hydrogen/hydrogen/payloads/README.md) - Payload system with encryption
- [**Testing Suite**](/elements/001-hydrogen/hydrogen/tests/README.md) - Test framework and procedures

## Attributions

### Core Libraries

Hydrogen uses several open-source C libraries for core functionality:

- [**jansson**](https://github.com/akheron/jansson) - JSON parsing and generation library
- [**libmicrohttpd**](https://www.gnu.org/software/libmicrohttpd/) - HTTP server library implementing the HTTP/1.1 protocol
- [**libwebsockets**](https://libwebsockets.org/) - WebSocket server and client library
- [**libbrotli**](https://github.com/google/brotli) - Brotli compression algorithm library
- [**libuuid**](https://sourceforge.net/projects/libuuid/) - UUID generation library
- [**libtar**](https://github.com/tklauser/libtar) - TAR file manipulation library
- [**Lua**](https://www.lua.org/) - Lightweight scripting language
- [**OpenSSL**](https://www.openssl.org/) - Cryptography and SSL/TLS toolkit
- **POSIX Threads** - Standard threading library (pthreads)
- **GNU C Library (glibc)** - Core C library providing essential functions

### Web Interface Libraries

Hydrogen embeds several JavaScript libraries for web-based interfaces and API documentation:

- [**xterm.js**](https://xtermjs.org/) - Terminal emulation library for web-based terminal interfaces
- [**SwaggerUI**](https://swagger.io/tools/swagger-ui/) - Interactive API documentation interface for OpenAPI specifications

### Build Tools

Hydrogen's build system and development tools include:

- [**CMake**](https://cmake.org/) - Cross-platform build system generator
- [**Ninja**](https://ninja-build.org/) - Fast build system with low overhead
- [**GCC**](https://gcc.gnu.org/) - GNU Compiler Collection for C compilation
- [**Unity**](https://www.throwtheswitch.org/unity) - Unit test framework for C
- [**UPX**](https://upx.github.io/) - Ultimate Packer for eXecutables (binary compression)
- [**ccache**](https://ccache.dev/) - Compiler cache for faster rebuilds
- [**Make**](https://www.gnu.org/software/make/) - Traditional build automation tool

### Development & Testing Tools

Hydrogen uses comprehensive development and testing tools for code quality and validation:

- [**sqruff**](https://github.com/quarylabs/sqruff) - SQL linting and formatting tool [Test 31](/docs/H/tests/test_31_migrations.md))
- [**markdownlint**](https://github.com/DavidAnson/markdownlint) - Markdown file linting and style checking ([Test 90](/docs/H/tests/test_90_markdownlint.md))
- [**cppcheck**](https://cppcheck.sourceforge.io/) - Static analysis for C/C++ code ([Test 91](/docs/H/tests/test_91_cppcheck.md))
- [**shellcheck**](https://www.shellcheck.net/) - Static linting for bash scripts ([Test 92](/docs/H/tests/test_92_shellcheck.md))
- [**jsonlint**](https://github.com/zaach/jsonlint) - JSON file validation and formatting ([Test 93](/docs/H/tests/test_93_jsonlint.md))
- [**eslint**](https://eslint.org/) - JavaScript code linting and style checking ([Test 94](/docs/H/tests/test_94_eslint.md))
- [**stylelint**](https://stylelint.io/) - CSS/SCSS linting and style checking ([Test 95](/docs/H/tests/test_95_stylelint.md))
- [**htmlhint**](https://htmlhint.com/) - HTML code linting and validation ([Test 96](/docs/H/tests/test_96_htmlhint.md))
- [**xmlstarlet**](https://xmlstar.sourceforge.net/) - XML/SVG validation and processing ([Test 97](/docs/H/tests/test_97_xmlstarlet.md))
- [**luacheck**](https://github.com/mpeterv/luacheck) - Lua code analysis and linting ([Test 98](/docs/H/tests/test_98_luacheck.md))
- [**cloc**](https://github.com/AlDanial/cloc) - Count Lines of Code analysis tool ([Test 99](/docs/H/tests/test_99_code_size.md))
- [**swagger-cli**](https://github.com/APIDevTools/swagger-cli) - OpenAPI/Swagger validation and processing [Payload](/elements/001-hydrogen/hydrogen/payloads/README.md))

### Database Diagrams

The [database diagram generation tool](/docs/H/tests/get_diagram.md) uses embedded icons and fonts:

- [**Font Awesome Free**](https://fontawesome.com) - Embedded SVG icons for database schema elements (keys, relationships, constraints)
- [**Cairo Font Family**](https://fonts.google.com/specimen/Cairo) - Font family used for rendering text in generated diagrams
- [**D3.js**](https://d3js.org/) (v7.8.5) - Data visualization library for creating interactive charts and graphs
- [**JSDOM**](https://github.com/jsdom/jsdom) - JavaScript implementation of the DOM for Node.js CLI functionality

### Hydrogen Build Metrics Browser

The [Hydrogen Build Metrics Browser](/elements/001-hydrogen/hydrogen/extras/hbm_browser/) uses several open-source JavaScript libraries:

- [**Font Awesome Free**](https://fontawesome.com) - Embedded SVG icons for database schema elements (keys, relationships, constraints)
- [**Cairo Font Family**](https://fonts.google.com/specimen/Cairo) - Font family used for rendering
- [**D3.js**](https://d3js.org/) (v7.8.5) - Data visualization library for creating interactive charts and graphs
- [**Flatpickr**](https://flatpickr.js.org/) (v4.6.13) - Lightweight date picker library
- [**Iro.js**](https://iro.js.org/) (v5) - Color picker widget for the web
- [**JSDOM**](https://github.com/jsdom/jsdom) - JavaScript implementation of the DOM for Node.js CLI functionality

## Latest Test Results

**IMPORTANT:** We use two complementary test approaches.

- **Unity (unit tests)** — Classic C unit tests. These are especially good at exercising the many defensive error paths and tend to be more exhaustive. Target: 75% of instrumented lines.
- **Blackbox tests** — Run the real Hydrogen server binary and measure coverage against the live implementation. These lean toward happy-path and integration scenarios, and also reach some code that is difficult to hit from pure unit tests (even with mocks). Target: 60%, deliberately lower because of the volume of defensive code.
- **Combined** — Lines covered by *either* Unity or Blackbox. Target: 85%. This is higher than either individual number because the two approaches cover different parts of the codebase.

<div style="display: flex; flex-direction: column; align-items: start; gap: 0px;">
  <img src="/elements/001-hydrogen/hydrogen/images/COMPLETE.svg" alt="Complete Test Results" style="margin: -25px 0px 0px -20px;">
  <img src="/elements/001-hydrogen/hydrogen/images/COVERAGE.svg" alt="Coverage Test Results" style="margin: -25px 0px 0px -20px;">
</div>

## Repository Information

<div style="display: flex; background: none !important; border: none !important; flex-direction: column; align-items: start; gap: 0px;">
  <img src="/elements/001-hydrogen/hydrogen/images/CLOC_CODE.svg" alt="CLOC Code Analysis" style="margin: -25px 0px 0px -20px;">
  <img src="/elements/001-hydrogen/hydrogen/images/CLOC_STAT.svg" alt="CLOC Extended Statistics" style="margin: -25px 0px 0px -20px;">
</div>

## Repository History

The [Hydrogen Build Metrics Browser](/elements/001-hydrogen/hydrogen/extras/hbm_browser/README.md) is available through the Swagger/OpenAPI page in a running system, locally (eg: `firefox hbm_browser.html`), or can be used with its command-line variant to produce SVG files directly. The tool provides access to nearly 3,000 build metrics - basically everything in the above tables that can be converted to a number. The chart shown here is generated automatically at the same time as the table data that it uses. Archiving of this data began around September 2025. Additional metrics became available automatically as they were added to the table output.

<div style="display: flex; background: none !important; border: none !important; flex-direction: column; align-items: start; gap: 0px;">
  <img src="/elements/001-hydrogen/hydrogen/images/HISTORY.svg" alt="Hydrogen Build Metrics" style="margin: 20px 0px 0px 0px;">
</div>
