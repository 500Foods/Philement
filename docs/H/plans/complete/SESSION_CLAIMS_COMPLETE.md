<!-- markdownlint-disable MD024 -->

# Hydrogen Session Claims and Authenticated Parameter Enforcement

**Date:** 2026-12-28 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Complete (2026-12-29). Phases 0–8 closed. Phase 1 remains packet handed over: `acuranzo_1534.lua`, QueryRef #184, column `session_claims`. Test databases show `APPLY = 1534`. SchemaTool was not run. Full suite `20261229_153428_299361427_399295` is 8,530 pass, 0 fail, and the process exited 0. The amanapada appendix was not implemented. Blob design superseded on 2026-12-29 by [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md).
**Target:** Hydrogen auth (JWT minting and validation), Conduit authenticated query endpoints, Lua scripting, MCP dispatch, and the Blob API. Adoption by amanapada is an appendix.
**Related:** [`BLOB_AUTH_PLAN.md`](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md), [`OAUTH_21_PLAN.md`](/docs/H/plans/complete/OAUTH_21_PLAN_COMPLETE.md), [`LUA_SUPPORT_COMPLETE.md`](/docs/H/plans/complete/LUA_SUPPORT_COMPLETE.md), [`PARAMETER_TYPES.md`](/docs/H/database/PARAMETER_TYPES.md)

## Problem

Conduit's authenticated endpoints validate the caller's JWT, but the only claim they use for the query is `database`. Every other parameter, including parameters an application treats as "who is calling" or "which tenant", is taken from the request body exactly as the client sent it.

This was measured on amanapada (t-amanapada, 2026-12-28). A signed-in owner of a second test family sent `TREE_ID=1` and read the Simard family graph (Conduit 4600, 349 rows), notes, documents, stories, history, claims, revisions, members, and memorials, and wrote into tree 1 through the update queries. The reverse direction leaked too. `src/api/conduit/auth_query/auth_query.c` routes by `jwt_result->claims->database` and then calls `handle_parameter_processing()` on the client's `params`. The Blob API (`src/api/blob/blob_http.c`) likewise serves any blob to any valid JWT for that database: a Family B token fetched Family A document 5008 (HTTP 200, 656,311 bytes).

The repeatable test is `amanapada/tests/isolation/verify-isolation.mjs` (`npm run test:isolation`). Current result: **44 passed, 51 failed (leaks), 95 total**.

## Goal

Add a regular, project-agnostic Hydrogen feature:

1. At token mint time, optionally run a system query that returns a JSON object of **session claims**, and store that object in the JWT.
2. At every authenticated query entry point, optionally bind configured parameter names to those claims: reject a missing required parameter, and reject a supplied parameter that does not equal the claim.
3. Optionally store and authorize blobs by cell, using a session claim (see [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md)).

Nothing changes for a deployment that does not configure it.

## Non-Goals

- No application concepts in Hydrogen. Hydrogen does not know about trees, families, tenants, or curators. It only knows parameter names and claim paths.
- No behavior change without configuration. Without `ClaimParams`, no new query runs, no new claim is minted, and tokens and responses are what they are today.
- No new authentication bypass, and no change to public endpoints (`conduit/query`, `conduit/queries`, `conduit/cap_query`, `conduit/webhook/{hook}`).
- No multi-valued or array claims in v1.
- No string, boolean, or other claim-parameter types in v1 (see Datatypes).

## Design

### 1. Session claims at mint time

**System query.** Add one system query to the base Acuranzo schema, following the existing convention in `elements/002-helium/acuranzo/migrations/`: one migration file per QueryRef, `cfg.QUERY_REF`, forward insert plus reverse delete. The system queries live in that folder: `acuranzo_1099.lua` is QueryRef #008 (Get Account ID), `acuranzo_1103.lua` is #012 (Check Password), `acuranzo_1108.lua` is #017 (Get User Roles), `acuranzo_1109.lua` is #018 (Validate JWT).

Proposed, and confirmed on disk in Phase 0 (2026-12-29). Re-check again before writing the file:

| Item | Proposed value | Why |
| --- | --- | --- |
| Migration file | `acuranzo_1534.lua` | Last file on disk is `acuranzo_1533.lua` |
| QueryRef | #184 — Get Session Claims | Last system QueryRef on disk is #183 (List Blobs, `acuranzo_1531.lua`) |

The query takes the account id (and runs in the token's database) and returns one row with one JSON object column, for example `session_claims`. The default body shipped in the base schema returns an empty object (`{}`). Applications replace or extend the body in their own migrations if they need application data. Hydrogen treats the result as opaque JSON.

**Application.** **Decision (Andrew, 2026-12-28).** #184 is a normal base Acuranzo query. The migration ships and applies with the rest of the base schema, and it adds a stored query without changing any table. Hydrogen never calls the query unless `ClaimParams` is configured for that database.

If `ClaimParams` is set and the query that is needed is absent or fails, fail closed at mint time (refuse to issue the token, log at `LOG_LEVEL_ERROR`) rather than mint a token without the claims.

**Mint paths.** Every path that creates a Hydrogen session JWT:

| Path | Function | File |
| --- | --- | --- |
| Password login | `generate_jwt()` | `src/api/auth/login/login.c` (call near line 396) |
| PAT grant | `generate_jwt()` | `src/api/auth/tokens/tokens.c` (call near line 507) |
| OIDC RP callback | `generate_jwt_with_oidc()` | `src/api/auth/oidc_rp/oidc_rp_callback.c` (call near line 618) |
| Renewal | `generate_new_jwt()` | `src/api/auth/renew/renew.c` (call near line 134) |

`generate_jwt()` in `src/api/auth/auth_service_jwt.c` is a wrapper around `generate_jwt_with_oidc()`. Both build the payload with `asprintf` in three shapes: OIDC (`id_token`, `idp_provider`), PAT (`pat_id`), and plain login. Renewal rebuilds the payload from the parsed `jwt_claims_t` in the same three shapes.

Plan:

- When `ClaimParams` is configured for the database, `generate_jwt_with_oidc()` calls Get Session Claims for `account->id` and adds the returned object to the payload.
- Renewal: **Decision (Andrew, 2026-12-28).** `generate_new_jwt()` **re-runs** Get Session Claims rather than copying the old object, so a renewed token reflects membership changes. If the query fails, renewal fails.
- Chat-scoped tokens (`aud` = `hydrogen-chat`) are out of scope: they are validated for chat, not used as Conduit query sessions. Confirm during implementation that no chat token can reach a Conduit query endpoint.

**Claim name.** **Decision (Andrew, 2026-12-28).** The claim is **`session`**: `"session": { ... }`. Claim paths under it look like `session.tree_id`. `user_id`, `database`, `roles`, and the other existing top-level claims stay where they are.

**Parsing.** Add `json_t *session;` (owned JSON object, or NULL) to `jwt_claims_t` in `src/api/auth/auth_service.h`. Parse the `session` object in `validate_jwt()` (`src/api/auth/auth_service_jwt.c`, where `database`, `user_id`, and `pat_id` are already read) and release it in `free_jwt_claims()`. A token without `session` leaves the field NULL.

### 2. Configuration

Per database connection, inside `Databases.Connections.<Name>` (the object parsed into `DatabaseConnection` in `src/config/config_databases.h`, which already holds per-connection keys such as `Schema`, `Migrations`, and `Chat`):

```json
"ClaimParams": {
  "ACCOUNT_ID": "user_id",
  "TREE_ID": "session.tree_id"
},
"RequiredAuthParams": ["TREE_ID"],
"SessionClaimsQueryRef": 184
```

- `ClaimParams`: parameter name → claim path. A path is either a top-level claim (`user_id`) or `session.<key>` (one level under the `session` object in v1). No type is declared; v1 claim parameters are integers (see Datatypes).
- `RequiredAuthParams`: parameter names that must be present. Every name listed here must also be a key in `ClaimParams`.
- `SessionClaimsQueryRef`: optional override of the system QueryRef, default 184. Lets an application point at its own query without changing Hydrogen.
- Defaults: all absent. Absent `ClaimParams` means the feature is off for that connection.
- `BlobCell`: optional name of a session claim used for blob storage, for example `"BlobCell": "tree_id"`, resolved as `session.tree_id`. See section 5.
- Validation at config load (`src/config/config_databases.c`): objects and arrays of the right JSON type; claim paths are `user_id` or `session.<identifier>`; every `RequiredAuthParams` entry exists in `ClaimParams`; `ClaimParams` that references `session.*` requires a resolvable session-claims query, otherwise startup error. A `ClaimParams` that maps only top-level claims such as `user_id` does not need the session query.
- Document the keys in `docs/H/core/configuration.md` under `Databases.Connections`, including the naming rule below.

**Parameter naming rule.** **Decision (Andrew, 2026-12-28).** A parameter name mapped in `ClaimParams` must only ever mean the authenticated caller, or the caller's own session context (such as the caller's tree). Every query in that database must use that name with the same meaning. If a query uses a parameter to identify another person or object, rename that parameter before mapping the original name. Hydrogen enforces the mapping by parameter name and cannot tell what a query intends it to mean.

### Datatypes (v1: integers only)

Conduit parameters arrive as typed parameters. Requests group them by type key: `INTEGER`, `STRING`, `BOOLEAN`, `FLOAT`, `TEXT`, `DATE`, `TIME`, `DATETIME`, `TIMESTAMP` (the `type_keys` list in `src/api/conduit/helpers/parameter_processing.c`; enum `ParameterType` and struct `TypedParameter` in `src/database/database_params.h`). Claims are JSON values.

In v1, **claim parameters are integers only**:

- Each mapped parameter must be sent in the `INTEGER` group, so its `TypedParameter.type` is `PARAM_TYPE_INTEGER`.
- The claim value must be a JSON integer.
- The two are compared as integers (`TypedParameter.value.int_value` against the claim's integer).
- There is no per-entry type declaration. The config stays `"TREE_ID": "session.tree_id"`.

Anything else is the **security error** (403), not a coercion and not the "missing" error:

- the parameter is supplied under a different type group (for example `STRING.TREE_ID`);
- the parameter is supplied in more than one type group;
- the claim is not a JSON integer (string, boolean, float, object, array);
- the claim is null, missing, or **0**;
- the parameter is present but JSON null (`TypedParameter.is_null`).

A required parameter that is absent entirely is the **missing required authenticated parameter** error (400). A required parameter that is present but fails any rule above is the security error.

Arrays and multi-valued claims are out of scope for v1.

Future extension only: `STRING` claim parameters, compared as exact strings, with the same fail-closed rules. Not in v1.

### 3. Enforcement in authenticated query entry points

One shared helper, proposed `conduit_enforce_claim_params()` in `src/api/conduit/helpers/` (next to `auth_jwt_helper.c`), called after JWT validation and parameter parsing and before the query is submitted. Inputs: the database connection, the parsed `jwt_claims_t`, the parsed `ParameterList`, and the `query_ref` for logging. Output: OK, missing-required, or claim-mismatch.

**Entry points found in source:**

| Entry point | File | JWT | Enforcement |
| --- | --- | --- | --- |
| `POST conduit/auth_query` | `src/api/conduit/auth_query/auth_query.c` | Yes, database from claims | Yes |
| `POST conduit/auth_queries` | `src/api/conduit/auth_queries/auth_queries.c` | Yes, `validate_jwt_and_extract_database()` | Yes, per item |
| `POST conduit/alt_query` | `src/api/conduit/alt_query/alt_query.c` | Yes, database from request body | Yes, using the `ClaimParams` of the target database |
| `POST conduit/alt_queries` | `src/api/conduit/alt_queries/alt_queries.c` | Yes, database override | Yes, per item, target database |
| `POST conduit/script` | `src/api/conduit/script/script.c` | Yes, `extract_and_validate_jwt()`; claims exposed by `conduit_script_claims_to_hydrogen()` | Expose `session`; queries the script runs are covered by the Lua rule below |
| Lua `H.authquery` / `H.authquery_sync` | `src/scripting/scripting_api_query_submit.c` (`validate_jwt_and_get_db()`) | Yes, token argument | Yes |
| Lua `H.query` / `H.altquery` (and `_sync`) | `src/scripting/scripting_api_query_submit.c` | No token; runs as the script | When the script was invoked with a session (script endpoint or MCP), apply the same check to the script's bound parameters. Scripts with no session, such as the orchestrator, are not checked. |
| MCP dispatch | `src/mcp/mcp_dispatch.c` | Yes, `src/mcp/mcp_auth.c`; builds `params._hydrogen` | Does not run Conduit queries itself; it runs Lua tools. Expose `session` in `_hydrogen`; tool queries are covered by the Lua rule. |
| `POST conduit/auth_chat`, `conduit/auth_chats` | `src/api/wschat/auth_chat/auth_chat.c`, `src/api/wschat/auth_chats/auth_chats.c` | Yes, chat JWT (`aud` = `hydrogen-chat`) | No Conduit query execution found. No enforcement unless implementation finds a query path. |
| WebSocket chat | `src/websocket/websocket_server_chat.c` | Chat JWT in `session->chat_claims` | No query execution found. |
| Blob API `/api/blob/{store}/...` | `src/api/blob/blob_http.c` | Yes | Cell-based access when `BlobCell` is set (section 5) |
| `conduit/status`, system info/jobs, mailrelay, CORS fetch, NATS status, MCP status | various | Yes | Do not execute caller-parameterized Conduit queries. Unaffected. |
| `conduit/query`, `conduit/queries`, `conduit/cap_query`, `conduit/webhook/{hook}` | `src/api/conduit/` | Public or signed | Unaffected |

Lua note: amanapada's MCP `Gate.lua` runs its SQL with `H.altquery_sync`, not `H.authquery`. That is why the Lua rule must cover `H.query` and `H.altquery` inside a session-invoked script, not only `H.authquery`. Otherwise MCP tools would bypass enforcement. The script's session claims come from the `_hydrogen` object Hydrogen injects.

**Errors.**

| Case | HTTP | Body | Log |
| --- | --- | --- | --- |
| A `RequiredAuthParams` name is absent | 400 | `{"error":"Missing required authenticated parameter: TREE_ID","code":"missing_auth_param"}` | `LOG_LEVEL_ALERT` |
| Supplied value does not match, wrong type group, bad/null/missing/0 claim | 403 | `{"error":"Authenticated parameter mismatch","code":"auth_param_mismatch"}` | `LOG_LEVEL_ALERT`, with `query_ref`, account (`user_id`), and parameter name. Never the supplied or claimed value. |

There is no dedicated security log level. `LOG_LEVEL_ALERT` (3, `src/globals.h`) is the existing "pay attention" level and is already used for failed JWT validation.

**Batches.** `conduit/auth_queries` and `conduit/alt_queries` return one result per item and set the overall status with `determine_queries_http_status()` (`src/api/conduit/helpers/queries_response_helpers.c`). **Decision (Andrew, 2026-12-28).** Enforce **before any item executes**. If any item fails, execute none. Return the failure status for the whole request: 403 if any item is a mismatch, otherwise 400. Each item's result carries its own `code`. This avoids partial writes from a batch that contains a tampered item.

**alt endpoints and database override — Decision (Andrew, 2026-12-28).** `alt_query` and `alt_queries` take `database` from the request. Claims are minted for the database named in the token. If the target database differs from the token's `database` claim and the target has `ClaimParams`, reject with the security error, because the token's session claims were computed for another database. If the target has no `ClaimParams`, behavior is unchanged. There is no override path, including for administrators; see [Future: masquerade](#future-masquerade).

### 4. Revocation

- **Logout.** `POST auth/logout` (`src/api/auth/logout/logout.c`) computes the token hash and calls `delete_jwt_from_storage()`, which runs QueryRef #019 (Delete JWT, `acuranzo_1110.lua`) as a soft-expire; the row is kept for Login History. Later validation checks storage through `jwt_token_store_status()` (QueryRef #018) inside `validate_jwt()`, and a missing row yields `JWT_ERROR_REVOKED`. `POST auth/oidc/end-session` (`src/api/auth/oidc_rp/oidc_rp_end_session.c`) also deletes the JWT from storage.
- **Renewal.** `renew.c` deletes the old token from storage and stores the new one.
- **PAT.** A JWT minted from a PAT carries `pat_id`. `access_token_refresh_roles()` in `src/api/auth/tokens/tokens_store.c` re-checks that PAT (QueryRef #180, Get Access Token Session) and fails when it is no longer live, so revoking the PAT (`POST auth/tokens/revoke`) invalidates sessions minted from it.
- **All sessions of one account.** **Decision (Andrew, 2026-12-28).** Document QueryRef #020 (Delete Account JWTs, `acuranzo_1111.lua`) for applications to call from their own SQL whenever an account's claims change. It deletes token rows `WHERE account_id = :ACCOUNTID`. There is no admin revocation endpoint in v1. #020 affects stored JWT sessions; if the application also needs to disable an account's personal access tokens, it must revoke those separately so they cannot mint new sessions.

**Related amanapada work.** Amanapada's logout needs a separate review; Andrew noted on 2026-12-28 that it already needs attention. A separate **membership lifecycle plan** is coming, covering invitations, role changes (Casual → Contributor → Curator), and a new **Cancelled** status that frees the account and any MCP registered to it. Each of these lifecycle changes must revoke the account's tokens through QueryRef #020. That lifecycle is not designed in this plan.

### 5. Blob API

**Decision (Andrew, 2026-12-29 00:05 PCT).** Protect blobs with per-cell folders instead of the previously proposed blob access check query. The optional per-database setting `Databases.Connections.<Name>.BlobCell` names a session claim, for example `"BlobCell": "tree_id"` (`session.tree_id`), with the same integer-only rules. It applies to every blob store and blob type in that database. See [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md).

### Future: masquerade

Out of scope for v1. Noted 2026-12-28 in response to Andrew's question about masquerading.

An administrator requests a masquerade token. Hydrogen mints it with the **target account's** identity and session claims, plus an audit claim naming the administrator (for example, `"masq_by"`: the administrator's `user_id`). The normal `ClaimParams` and `RequiredAuthParams` enforcement then applies unchanged, because the token is already the target account's session. Audit records, including actions and revocation logs, record both the acting account and `masq_by`, so every action remains attributable to the administrator. There is still no path that overrides query parameters. Renewal, expiry, and revocation of masquerade tokens would be designed when this feature is picked up.

## Phases

| Phase | Scope | Effort | Status |
| --- | --- | --- | --- |
| 0 | Confirm numbering and baseline | Easy | Complete 2026-12-29 |
| 1 | Acuranzo system query Get Session Claims | Easy | Packet handed over 2026-12-29 |
| 2 | Config: `ClaimParams`, `RequiredAuthParams`, `SessionClaimsQueryRef` | Easy | Complete 2026-12-29 |
| 3 | Mint and parse `session` claims | Medium | Complete 2026-12-29 |
| 4 | Shared enforcement helper and Conduit endpoints | Medium | Complete 2026-12-29 |
| 5 | Lua, script endpoint, and MCP `_hydrogen` exposure and enforcement | Medium | Complete 2026-12-29 |
| 6 | Revocation documentation | Easy | Complete 2026-12-29 |
| 7 | Handoff to blob cell plan | Easy | Complete 2026-12-29 |
| 8 | Docs, full regression, and amanapada adoption handoff | Easy | Complete 2026-12-29 |

How a phase runs: [`/docs/PLANNING.md`](/docs/PLANNING.md). Each phase waits for approval before source edits.

## Phase 0 — Decisions and Baseline

**Goal.** Record a green baseline.

**Entry gate.** Andrew has reviewed this plan.

**Work items.**

- [x] Re-check the next free Acuranzo migration file and QueryRef.
- [x] Run the baseline suite listed in the exit gate with no changes.

**Done means.** Baseline results are recorded.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_40_auth.sh`, `tests/test_52_conduit_auth_query.sh`, `tests/test_53_conduit_auth_queries.sh`, `tests/test_54_conduit_alt_query.sh`, `tests/test_55_conduit_alt_queries.sh` pass.

**Status.** Complete 2026-12-29. No source, migration, or config change. Next file is `acuranzo_1534.lua`. Next caller-facing QueryRef is #184. Variance: the in-progress suite's parallel Test 53 did not become ready; the isolated rerun passed.

**Accomplished.**

- On disk, the highest Acuranzo file is `acuranzo_1533.lua` (orchestrator log levels, no caller-facing QueryRef). The highest small caller-facing QueryRef is #183, List Blobs, `acuranzo_1531.lua`. `acuranzo_1145.lua` uses QueryRef 1145. #184 is free. Blob Auth still starts at `acuranzo_1535.lua` and QueryRef #185.
- Suite run `20261229_003545` (already in progress, current tree): Test 10 Unity 3.5.0, 1430/1430, 114.696s. Test 40 Auth 1.12.0, 117/117, 41.655s. Test 52 1.2.0, 70/70, 37.436s. Test 54 1.2.0, 27/27, 33.698s. Test 55 1.3.0, 51/51, 34.875s.
- Test 53 in that same parallel group: 3 pass, 1 fail, 422.252s. The server never reached ready. `Demo_SQL` bootstrap stayed on the watchdog from 30s through 420s. Only `Demo_MY` and `Demo_MR` finished Lead init.
- Isolated `tests/test_53_conduit_auth_queries.sh` at 2026-12-29 00:56, run `20261229_005613`: 83/83, 0 fail, 17.790s, version 1.2.0, exit 0. Footer: `build/tests/diagnostics/test_53_20261229_005613_403379969_3795395/test_53_20261229_005613_403379969_3795395_table_data_footer.json`.

**Lessons learned.**

- Group 5 runs Tests 50–59 together. Test 53 boots one server for all eight engines against the shared demo SQLite. Under that load the bootstrap query did not finish, readiness stayed HTTP 503, and the test stopped at "Server did not become ready." Alone, the same binary was ready in well under the timeout.
- `acuranzo_1145.lua` still uses its file number as `cfg.QUERY_REF`. That does not consume the small QueryRef sequence. The next small ref is still #184.

**Handoff.**

- Phase 1 adds Get Session Claims as `acuranzo_1534.lua`, QueryRef #184, modeled on `acuranzo_1108.lua`. Re-check the next free file and QueryRef on disk before writing. Prepare the packet. Do not apply it.
- Blob Auth assumes this plan keeps 1534 and #184, and starts its own files at 1535 and #185.
- The full suite that produced the other five results was still running when Phase 0 closed. Leave it alone. Its parallel Test 53 failure is the SQLite bootstrap contention above. The isolated 83/83 run is the baseline.

## Phase 1 — Acuranzo System Query

**Goal.** Add Get Session Claims using the existing migration convention.

**Entry gate.** Phase 0 complete.

**Work items.**

- [x] Add the migration (proposed `acuranzo_1534.lua`, QueryRef #184) with forward and reverse, modeled on `acuranzo_1108.lua`.
- [x] Default body returns an empty JSON object.
- [x] Ship it as a normal base Acuranzo migration; verify that Hydrogen calls the query only when `ClaimParams` is configured.
- [x] Update the migration table in `elements/002-helium/acuranzo/README.md`.

**Done means.** The query exists where the chosen approach says it should, and reverses cleanly.

**Exit gate.** `tests/test_31_migrations.sh` and the engine migration tests `test_32` through `test_39`, plus `tests/test_98_luacheck.sh`.

**Status.** Packet handed over 2026-12-29. Exit gate green. File `acuranzo_1534.lua`, caller-facing QueryRef #184, column `session_claims`, type `TYPE_INTERNAL_SQL`. Andrew chose the type and the column on 2026-12-29. The eight test databases report `AVAIL = LOAD = APPLY = 1534`. SchemaTool and SchemaHelper were not run. This phase is complete when Andrew reports the apply on the databases he owns.

**Accomplished.**

- `elements/002-helium/acuranzo/migrations/acuranzo_1534.lua` inserts QueryRef #184 and the reverse deletes only that `TYPE_INTERNAL_SQL` row. The body is one row, column `session_claims`, text `{}`. `:ACCOUNTID` appears once. MySQL and MariaDB cast it as `signed`. The other engines cast it as `${INTEGER}`. Firebird uses `FROM RDB$DATABASE` and DB2 uses `FROM SYSIBM.SYSDUMMY1`.
- The Acuranzo migration table has the 1534 row. Totals are 459 files, 2745 statements, 459 diagram cells.
- `src/` has no `ClaimParams`, no `session_claims`, and no call of QueryRef 184. The configured call is Phase 3.
- Payload regenerated. `hydrogen_coverage` was relinked and the new archive embedded (1,379,780 bytes). The archive lists `acuranzo/acuranzo_1534.lua`.
- Test 31, version 1.15.0: 5297 pass, 0 fail, 169.607s. 5296 validations, 8 of them fresh, 0 failed.
- Test 98, version 1.1.1: 2 pass, 0 fail, 9.706s. 747 Lua files.
- Engine tests, each 6 pass and 0 fail: PostgreSQL 1.1.2 in 3.044s, MySQL 1.1.2 in 3.622s, SQLite 1.1.2 in 2.473s, DB2 1.1.2 in 10.164s, MariaDB 1.1.2 in 17.709s, Firebird 1.4.2 in 3.973s, YugabyteDB 1.1.1 in 5.181s, MSSQL 1.0.2 in 4.530s.

**Lessons learned.**

- The auth queries named in the design (#008, #012, #017, #018) are `TYPE_SQL`. Shipping #184 that way would let Conduit pass another `ACCOUNTID` after an application replaces the body. `TYPE_INTERNAL_SQL` matches List Blobs. `execute_auth_query` looks up by QueryRef and does not filter on type.
- `${JSON}` is `jsonb` on PostgreSQL and `CLOB` on DB2. The portable empty object is the text `'{}'`.
- A cycle under 10 seconds makes tests 32–39 run a second time. The footer time is that second run. `mig: 0` counts reverse lines. These configs log `Test Migration disabled` and skip the reverse phase. Apply still reached 1534.
- `embed_payload.sh` appends. Running it on a binary that already has a payload stacks a second copy. Relink the target, then embed once.

**Handoff.**

- Phase 2 waits until Andrew reports the apply. Do not start it in this sitting.
- Blob Auth still starts at `acuranzo_1535.lua` and QueryRef #185. Re-check both before writing.
- Phase 3 reads column `session_claims` and binds `ACCOUNTID` once. There is still no C call site.
- `hydrogen`, `hydrogen_debug`, and `hydrogen_release` still carry the payload from 2026-12-29 00:37. The migration tests used `hydrogen_coverage`.

## Phase 2 — Configuration

**Goal.** Parse and validate the new per-connection keys, defaulting to off.

**Entry gate.** Phase 1 complete.

**Work items.**

- [x] Add fields to `DatabaseConnection` and parsing in `src/config/config_databases.c`.
- [x] Validation rules from Design section 2.
- [x] Unity tests for defaults, valid config, and each validation error.
- [x] Config docs.

**Done means.** Configs without the keys load exactly as before, and invalid combinations fail startup with a clear message.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_17_startup_shutdown.sh`, `tests/test_91_cppcheck.sh`, `tests/test_93_jsonlint.sh`.

**Status.** Complete 2026-12-29. Variance: the entry gate says Phase 1 complete, and Phase 1 is still packet handed over. Andrew continued, and the eight test databases already report `APPLY = 1534`. SchemaTool was not run. No file number or QueryRef was assigned. `BlobCell` is not parsed.

**Accomplished.**

- `DatabaseConnection` holds `claim_params`, `required_auth_params`, and `session_claims_query_ref`. The parser is [`src/config/config_databases_claims.c`](/elements/001-hydrogen/hydrogen/src/config/config_databases_claims.c) (277 lines). Both connection parsers in [`src/config/config_databases.c`](/elements/001-hydrogen/hydrogen/src/config/config_databases.c) (868 lines) call `load_database_claim_config`. Cleanup runs first inside `cleanup_database_connection`. The dump runs for an enabled connection. [`src/config/config_databases.h`](/elements/001-hydrogen/hydrogen/src/config/config_databases.h) is 143 lines.
- Absent keys leave the counts and the ref at 0. An empty `ClaimParams` object fails the load. `RequiredAuthParams` or `SessionClaimsQueryRef` without `ClaimParams` fails the load. The log line is `Database <name>: <detail>` at `LOG_LEVEL_ERROR`, and `load_database_config` returns false. A missing connection name logs `Database (unnamed):`.
- A `session.<identifier>` path with the ref omitted stores 184. A map of only `user_id` stores 0 unless the ref is set. An explicit ref from 1 to 999999 is stored either way. The query row is checked when a token is minted.
- Identifier shape is a letter or `_`, then letters, digits, or `_`, length 1 to 64. The only top-level path is `user_id`. `session.user_id` is a session key and stores 184. Each list holds at most 32 entries. Duplicate required names fail. An empty required array is allowed. Disabled connections are validated in both formats. `BlobCell` on the same object is ignored.
- Rules and the naming rule are in [Databases.Connections](/docs/H/core/configuration.md#databasesconnections). The three keys are in the connection table in [Database Configuration](/docs/H/core/reference/database_configuration.md).
- Unity `config_databases_test_claim_config`: 45 passed, 0 failed. `config_databases_test_load_database_config`: 23 passed, 0 failed.
- `zsh -ic 'mkt'` completed in 6m 50s and exited 0. The dead-function report lists 353 names.
- Test 10, run `test_10_20261229_021409_888000364_228193`, version 3.5.0: 1432 pass, 0 fail, 171.053s. Footer: Unity 13,419 / 13,419 unit tests passed.
- Test 17, run `test_17_20261229_021409_859775273_228182`, version 5.1.0: 12 pass, 0 fail, 1.226s. Footer: Startup/Shutdown cycle: 0.175s / 0.228s. Min and max configs started and stopped. VictoriaLogs accepted 86 POSTs.
- Test 91, version 3.2.0: 2 pass, 0 fail, 181.348s. No issues found in 2,355 files.
- Test 93, version 3.2.0: 158 pass, 0 fail, 13.100s. jsonlint: 192 files, schema: 156 files.
- Link check before this close-out: 373 files, 3248 links, missing column empty.

**Lessons learned.**

- Test 99 treats 1000 lines as oversized. The parser is its own file, so `config_databases.c` stays at 868. The Unity file was 1001 lines until the rejected top-level paths shared one test. It is 984.
- The object parser's `PROCESS_STRING(Engine) || PROCESS_STRING(Type)` returns true when Engine is missing, so Type is never read. The object-format test sets Engine to sqlite. That short-circuit and the `db_index > 4` break stay as they were.
- A trailing error that a session path requires `SessionClaimsQueryRef` was unreachable once an omitted key stores 184. It was removed before cppcheck. An explicit ref of 0, a negative, 1000000, a string, or a JSON real still fails.
- `TransactionTimeout` and `MaxQueriesPerRequest` log and fall back. Claim keys fail the load. That is the startup error this phase asked for.
- The required-array length is checked before membership. Thirty-three copies of a valid name fail as "exceeds 32".
- `mkt` cleans `build/` and does not refresh the payload archive. The trial `hydrogen` it left in the root contains the treasure marker as a compiled string and has no appended archive.

**Handoff.**

- Phase 3 starts in a new conversation. Wait for approval before editing source.
- Read column `session_claims`. Bind `ACCOUNTID` once. Call Get Session Claims only when `ClaimParams` is configured for that database. Fail closed at mint time when the query is missing or fails. Renewal re-runs the query. Leave `BlobCell` unparsed.
- Load-time "resolvable" is a positive integer ref. The default is 184 when any path is `session.*` and `SessionClaimsQueryRef` is omitted. Row existence is mint time.
- Phase 1 stays packet handed over until Andrew reports the apply on the databases he owns.
- The payload archive is still `payloads/payload.tar.br.enc`, 1,379,780 bytes, 2026-12-29 01:28, and it includes `acuranzo_1534.lua`. After this phase's `mkt`, the root `hydrogen` (12,412,087 bytes, 02:07) has no appended payload. `hydrogen_debug`, `hydrogen_release`, and `hydrogen_coverage` are absent from the Hydrogen root. Before Test 40, relink the binary the harness launches and embed that archive once.
- `config_databases.c` is 868 lines, `config_databases_claims.c` is 277, and the claim Unity file is 984. Keep each C file under 1000 lines.
- Blob Auth still starts at `acuranzo_1535.lua` and QueryRef #185. Re-check both on disk before writing.

## Phase 3 — Mint and Parse Session Claims

**Goal.** Put the `session` object into tokens only when configured, and parse it back.

**Entry gate.** Phase 2 complete.

**Work items.**

- [x] Call Get Session Claims from `generate_jwt_with_oidc()` and from `generate_new_jwt()` when configured.
- [x] Add the object with jansson, not string concatenation, so JSON content is encoded safely.
- [x] Add `session` to `jwt_claims_t`, parse it in `validate_jwt()`, free it in `free_jwt_claims()`.
- [x] Fail closed if the query is missing or fails.
- [x] Unity tests: login, PAT grant, OIDC callback shape, renewal, and unconfigured tokens unchanged.

**Done means.** Configured databases mint tokens containing `session`, and unconfigured databases mint tokens identical to today.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_40_auth.sh`, `tests/test_42_oidc_rp.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_91_cppcheck.sh`.

**Status.** Complete 2026-12-29. A connection with `ClaimParams` and a positive `SessionClaimsQueryRef` mints a `session` object. A connection without those keys keeps the existing payload and adds no `session` key. `BlobCell` is not parsed. Phase 1 stays packet handed over. SchemaTool was not run.

**Accomplished.**

- `jwt_claims_t.session` is an owned JSON object, or NULL when the token has none. `validate_jwt()` deep-copies an object. A missing key, or a present value that is not an object, leaves the field NULL and still accepts a valid signature. A failed deep copy fails validation. `free_jwt_claims()` and the Unity mock free the object.
- Mint and parse live in [`src/api/auth/auth_service_jwt_session.c`](/elements/001-hydrogen/hydrogen/src/api/auth/auth_service_jwt_session.c) (202 lines). [`src/api/auth/auth_service_jwt.c`](/elements/001-hydrogen/hydrogen/src/api/auth/auth_service_jwt.c) is 842 lines. Both generators call `jwt_payload_apply_session` after the payload string is built and before base64. `generate_jwt()` wraps `generate_jwt_with_oidc()`, so password login and the PAT grant use that path. The OIDC relying-party callback calls `generate_jwt_with_oidc()` directly. Renewal is `generate_new_jwt()`.
- The query runs only for an enabled connection whose `claim_param_count` is positive and whose `session_claims_query_ref` is positive. The bind is `{"INTEGER": {"ACCOUNTID": <account id>}}` through `execute_auth_query`. The column is `session_claims`, with `SESSION_CLAIMS` as the fallback. One JSON object, including `{}`, is success and is stored with jansson. Anything else refuses the token and logs a fixed reason at `LOG_LEVEL_ERROR`. The log line does not include claim values. Renewal runs the query again and does not copy the old object.
- Unity `auth_service_jwt_test_session_claims`: 27 passed, 0 failed.
- `zsh -ic 'mkt'` completed in 3m 51s and exited 0. The dead-function report lists 353 names.
- Test 10, first full run `test_10_20261229_024915_790052933_386274`, version 3.5.0: 1433 pass, 0 fail, 121.043s. Footer: Unity 13,446 / 13,446 unit tests passed. Follow-up after the null checks, run `test_10_20261229_025255_256969803_449366`: the session file is 27 passed, 0 failed, 1429 cached results passed, and the same footer is Unity 13,446 / 13,446. The harness table on that follow-up is 5 pass in 10.746s because the other executables were cached.
- Test 40, run `test_40_20261229_025255_278035090_449376`, version 1.12.0: 118 pass, 0 fail, 21.441s. Summary: 8/8 database engine configurations passed. Binary: `hydrogen_debug`.
- Test 42, run `test_42_20261229_025255_332148865_449406`, version 2.5.0: 89 pass, 0 fail, 26.378s. Binary: `hydrogen_debug`.
- Test 11, run `test_11_20261229_025255_334943796_449421`, version 4.3.0: 6 pass, 0 fail, 0.803s. No memory leaks detected, including the Scripting subsystem.
- Test 91, version 3.2.0: 2 pass, 0 fail, 16.050s. No issues found in 2,357 files.
- [Databases.Connections](/docs/H/core/configuration.md#databasesconnections) now says a successful row is stored as `session`, a bad result refuses the token, and renewal runs the query again.

**Lessons learned.**

- `auth_service_jwt.c` would have passed 1000 lines. Fetch and attach are their own file. `auth_service_jwt.c` is 842. `auth_service_jwt_session.c` is 202. The Unity file is 711.
- A NULL session object cannot tell "feature off" from "query failed". The helper returns OFF, READY, or FAILED. OFF leaves the payload string as it was. FAILED frees it and refuses the token.
- The appended payload is the archive, then the marker `<<< HERE BE ME TREASURE >>>`, then an 8-byte big-endian size. The loader uses the last marker. `embed_payload.sh` appends, so a second run stacks a copy. `hydrogen` (12,439,039 bytes) and `hydrogen_debug` (13,411,559 bytes) each embed the 1,379,780-byte archive once.
- The harness prefers `hydrogen_coverage`, then `hydrogen_release`, then `hydrogen_debug`, then `./hydrogen`. Once `hydrogen_debug` existed, Tests 40 and 42 used it. Those configs omit `ClaimParams`, so login stays off and does not call QueryRef 184.
- A session token sets `aud` to the application id string. `validate_jwt_claims` checks a non-empty `database` claim. `validate_chat_jwt_claims` requires `aud` `hydrogen-chat` and roles `chat`. No mint path produces both. The Conduit check was left as it is.
- Production `execute_auth_query` still merges connection `Parameters`, so a configured `ACCOUNTID` parameter can override the bind. The Unity seam returns before that merge. No special case was added.
- The first Test 91 run reported seven `nullPointerOutOfMemory` findings on `calloc` and `strdup` in the new Unity file. Each helper now returns NULL before it uses the pointer. The second run is the gate above.

**Handoff.**

- Phase 4 starts in a new conversation. Wait for approval before editing source.
- Enforcement is `conduit_enforce_claim_params()`. Integer rules, 400 for a missing required parameter, 403 for a mismatch. The four endpoints are `auth_query`, `auth_queries`, `alt_query`, and `alt_queries`.
- Leave `session` out of `conduit_script_claims_to_hydrogen` and out of MCP. That exposure is Phase 5.
- Do not parse `BlobCell`. Blob Auth still starts at `acuranzo_1535.lua` and QueryRef #185. Re-check both on disk before writing.
- Phase 1 stays packet handed over until Andrew reports the apply on the databases he owns.
- File sizes: `auth_service_jwt.c` 842, `auth_service_jwt_session.c` 202, `auth_service_jwt.h` 62, `auth_service.h` 244, the session Unity file 711, `mock_auth_service_jwt.c` 178. Keep each C file under 1000 lines.
- The payload archive is still `payloads/payload.tar.br.enc`, 1,379,780 bytes, and it includes `acuranzo_1534.lua`. `hydrogen` and `hydrogen_debug` each embed it once. `hydrogen_coverage` and `hydrogen_release` are absent. Do not embed either binary again.

## Phase 4 — Enforcement Helper and Conduit Endpoints

**Goal.** Enforce claim parameters in `auth_query`, `auth_queries`, `alt_query`, and `alt_queries`.

**Entry gate.** Phase 3 complete.

**Work items.**

- [x] Implement `conduit_enforce_claim_params()` with the integer rules in Datatypes.
- [x] Call it from the four endpoints; batch pre-check as decided.
- [x] 400 and 403 responses and logging without values.
- [x] Unity tests for match, mismatch, missing, wrong type group, duplicate group, null, missing claim, 0 claim, non-integer claim, unconfigured database.

**Done means.** A configured database rejects missing required parameters with 400 and mismatched parameters with 403 on all four endpoints, and an unconfigured database behaves as before.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_52_conduit_auth_query.sh`, `tests/test_53_conduit_auth_queries.sh`, `tests/test_54_conduit_alt_query.sh`, `tests/test_55_conduit_alt_queries.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_41_exercise_asan.sh`, `tests/test_91_cppcheck.sh`.

**Status.** Complete 2026-12-29. A configured connection rejects a missing required parameter with 400 `missing_auth_param` and a mismatched parameter with 403 `auth_param_mismatch` on `auth_query`, `auth_queries`, `alt_query`, and `alt_queries`. An unconfigured connection is unchanged. Tests 52–55 omit `ClaimParams` and stayed green. `session` is still absent from Lua and MCP. Phase 1 stays packet handed over. SchemaTool was not run.

**Accomplished.**

- Enforcement is [`src/api/conduit/helpers/claim_params.c`](/elements/001-hydrogen/hydrogen/src/api/conduit/helpers/claim_params.c) (537 lines) and [`claim_params.h`](/elements/001-hydrogen/hydrogen/src/api/conduit/helpers/claim_params.h) (109 lines). A mapped name must appear once, in the integer group, and equal the claim integer. A claim of 0, a JSON null, a non-integer, a null parameter, or the same name in two type groups is a mismatch. A required name that is absent is missing. An optional mapped name that is absent is allowed. A negative non-zero integer that matches is allowed. If one request has both, the result is a mismatch.
- Single endpoints send `{"error","code"}` with no `success` field. Batches are checked before any item runs. If any item fails, none run. The request status is 403 when any item is a mismatch, otherwise 400. Each failed item carries its own code. An item that passed, while a sibling failed, uses the error `Batch not executed` and has no `code`.
- `alt_query` and `alt_queries` reject a target that has `ClaimParams` when that target is not the token database. The single-query rejection happens before query lookup. `auth_query` and `auth_queries` use the JWT database. The `auth_queries` rate-limit prefix runs only after the claim check allows the batch.
- The three existing JWT validators stay as free-after wrappers. `validate_jwt_and_extract_database_keep`, `validate_jwt_for_auth_keep`, and `validate_jwt_for_auth_alt_keep` hold the claims for the check. Log strings are unchanged.
- Unity `claim_params_test_enforce`: 32 passed, 0 failed.
- `zsh -ic 'mkt'` completed in 3m 18s and exited 0. The dead-function report lists 356 names. `zsh -ic 'mkq'` after the cppcheck scope fix completed in 2m 46s and exited 0.
- Test 10, run `test_10_20261229_032059_699898829_609702`, version 3.5.0: 1434 pass, 0 fail, 120.778s. Footer: Unity 13,478 / 13,478 unit tests passed. `claim_params_test_enforce` is 32 passed, 0 failed.
- Test 52, run `test_52_20261229_032059_742119684_609739`, version 1.2.0: 71 pass, 0 fail, 26.427s.
- Test 53, run `test_53_20261229_032059_763792625_609769`, version 1.2.0: 83 pass, 0 fail, 29.169s.
- Test 54, run `test_54_20261229_032059_780437011_609818`, version 1.2.0: 28 pass, 0 fail, 23.718s. Summary: 8/8.
- Test 55, run `test_55_20261229_032059_812132140_609911`, version 1.3.0: 52 pass, 0 fail, 25.812s. Summary: 9/9.
- Test 11, run `test_11_20261229_032059_863715427_610082`, version 4.3.0: 6 pass, 0 fail, 1.086s. No memory leaks detected, including the Scripting subsystem.
- Test 41, run `test_41_20261229_032059_930377438_610289`, version 4.1.0: 14 pass, 0 fail, 69.469s. LeakSanitizer reported no leaks. Seven databases were ready. YugabyteDB stayed disabled, as that test already does.
- Test 91, version 3.2.0: 2 pass, 0 fail, 7.423s. No issues found in 2,360 files. That is the run after the scope fix. The first run, 17.71s, reported the six findings named below.
- [Databases.Connections](/docs/H/core/configuration.md#databasesconnections) now states the 400 and 403 results.

**Lessons learned.**

- `determine_queries_http_status` treats an error string containing `Auth` as 401 and `Missing` as 400. The mismatch text contains `Auth`. Claim refusals set 400 or 403 themselves and return before that helper. `alt_queries` otherwise sends HTTP 200.
- A batch item that passed while a sibling failed uses the error `Batch not executed` and no `code`. The plan names no code for that item.
- The three validators freed the JWT result before returning, including on success. Keep functions hold the claims. The old names free them afterward, so existing Unity callers keep the same signature and the same log strings.
- The first Test 91 run reported six findings: `variableScope` on `ref`, both `message` buffers, and `any_missing`, plus `intToPointerCast` on `(struct MHD_Connection *)1`. Scopes were tightened. The send tests use the address of a static byte. The second run is the gate above.
- `mkt` removes `hydrogen_debug`. The debug target does not embed the payload. The gate rebuilt it and ran `embed_payload.sh` once. A second embed stacks a copy. `hydrogen` is 12,513,447 bytes. `hydrogen_debug` is 13,478,207 bytes. Each embeds the 1,379,780-byte archive once.
- Tests 52–55 omit `ClaimParams`, so this phase leaves their responses as they were.

**Handoff.**

- Phase 5 starts in a new conversation. Wait for approval before editing source.
- Add `session` in `conduit_script_claims_to_hydrogen()`. Add `session` to `_hydrogen` in `src/mcp/mcp_dispatch.c`. Carry the session claims with the script job so `H.authquery`, `H.query`, and `H.altquery` can enforce. Orchestrator and other non-session scripts are not checked.
- Leave `BlobCell` unparsed. Blob Auth still starts at `acuranzo_1535.lua` and QueryRef #185. Re-check both on disk before writing.
- Phase 1 stays packet handed over until Andrew reports the apply on the databases he owns.
- File sizes: `claim_params.c` 537, `claim_params.h` 109, `auth_query.c` 475, `auth_queries.c` 875, `alt_query.c` 540, `alt_queries.c` 864, the Unity file 754. Keep each C file under 1000 lines.
- The payload archive is still `payloads/payload.tar.br.enc`, 1,379,780 bytes, and it includes `acuranzo_1534.lua`. `hydrogen` and `hydrogen_debug` each embed it once. `hydrogen_coverage` and `hydrogen_release` are absent. Do not embed either binary again.

## Phase 5 — Lua, Script Endpoint, and MCP

**Goal.** Expose `session` to scripts and enforce claim parameters on queries run by session-invoked scripts.

**Entry gate.** Phase 4 complete.

**Work items.**

- [x] Add `session` in `conduit_script_claims_to_hydrogen()`.
- [x] Add `session` to `_hydrogen` in `src/mcp/mcp_dispatch.c`.
- [x] Carry the session claims with the script job so `H.authquery`, `H.query`, and `H.altquery` can enforce.
- [x] Orchestrator and other non-session scripts are not checked.

**Done means.** A script or MCP tool invoked with a session cannot bind a mapped parameter to a value other than the claim, and unconfigured databases are unchanged.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_43_scripting.sh`, `tests/test_46_conduit_script.sh`, `tests/test_47_mcp.sh`, `tests/test_98_luacheck.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_91_cppcheck.sh`.

**Status.** Complete (2026-12-29). A script or MCP tool invoked with a Hydrogen JWT receives `session` when that claim is a JSON object. `H.query` and `H.altquery` enforce `ClaimParams` from the session that invoked the script. `H.authquery` enforces the claims in its token argument. The Orchestrator and webhook jobs are not checked on `H.query` or `H.altquery`. An unconfigured connection is unchanged. No migration.

**Accomplished.**

- `conduit_script_claims_to_hydrogen()` in [`script.c`](/elements/001-hydrogen/hydrogen/src/api/conduit/script/script.c) (856 lines) deep-copies a JSON object `session` into `params._hydrogen`. `id_token` stays omitted. The script endpoint submits through `scripting_submit_session_job_from_db` with the JWT claims. The webhook path stays on the unbound submit.
- [`mcp_dispatch.c`](/elements/001-hydrogen/hydrogen/src/mcp/mcp_dispatch.c) (356 lines) adds `session` to `_hydrogen` when the auth result holds a JSON object. A Hydrogen JWT with a non-empty database, including a PAT with no session object, is bound on the production submit. The dispatch hook stays unbound.
- Trusted claims live in [`scripting_session.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_session.c) (343 lines) and [`scripting_session.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_session.h) (122 lines), keyed by `lua_State`. The worker attaches them on the scoreboard and binds them before the script runs. `H.query`, `H.altquery`, and `H.authquery` call `scripting_claim_decide` before submit and reuse `conduit_enforce_claim_params`. A refusal sets the handle error to `Missing required authenticated parameter: <name>` or `Authenticated parameter mismatch` and does not submit. `H.mcp.call` copies the bind onto the child state. `H.mcp.call` async and `H.scoreboard.submit` submit in session.
- Unity `scripting_api_query_submit_test_claim_enforce`: 14 passed, 0 failed. `script_test_parse_post_json`: 16 passed, 0 failed. `mcp_dispatch_test_submit_protocol`: 17 passed, 0 failed.
- `zsh -ic 'mkt'` completed in 3m 49s and exited 0. The dead-function report lists 359 names. None of the new session symbols are in it. `zsh -ic 'mkq'` after the final const-pointer fix completed in 3m 4s and exited 0, with the same 359 names.
- Test 10, run `test_10_20261229_111315_532130749_2788864`, version 3.5.0: 1435 pass, 0 fail, 108.750s. Footer: Unity 13,492 / 13,492 unit tests passed. Coverage 77.829% (63687/81829 lines, 466/467 files). `scripting_api_query_submit_test_claim_enforce` is 14 passed, 0 failed inside that run.
- Test 43, run `test_43_20261229_111315_621745892_2788877`, version 2.10.0: 55 pass, 0 fail, 22.248s. Summary: 16/16 engine and variant runs.
- Test 46, run `test_46_20261229_111315_622433655_2788897`, version 1.7.0: 21 pass, 0 fail, 12.755s. Summary: 8/8.
- Test 47, run `test_47_20261229_111315_639973656_2788930`, version 1.5.0: 23 pass, 0 fail, 24.024s. Summary: 8/8.
- Test 98, version 1.1.1: 2 pass, 0 fail, 15.505s. No issues found in 747 files. No Lua file changed.
- Test 11, run `test_11_20261229_112536_768344330_2911546`, version 4.3.0: 6 pass, 0 fail, 0.807s. No memory leaks detected, including the Scripting subsystem. That run is the debug binary built after the const-pointer fixes.
- Test 91, version 3.2.0: 2 pass, 0 fail, 10.112s. No issues found in 2,363 files. That is the third run. The first two runs are named in Lessons learned.
- [Lua queries](/docs/H/core/subsystems/scripting/lua_api.md), [Conduit script](/docs/H/api/conduit/script.md), [Databases.Connections](/docs/H/core/configuration.md#databasesconnections), and [MCP `_hydrogen`](/docs/H/core/subsystems/mcp/mcp.md) describe the behavior. Phase 8 remains the full documentation pass.

**Lessons learned.**

- `H_lua_set_job_context` copies the job struct and frees the slot without freeing inner pointers. The trusted session is a table keyed by `lua_State`, cleared in `H_lua_destroy_context` before `lua_close`, and freed from `scripting_workers_destroy`, including the path where the pool pointer is already NULL. The Lua-visible `params._hydrogen.session` is a copy the script can change. Enforcement reads the table.
- `scripting_session.c` is compiled without `USE_MOCK_SYSTEM`. `scripting_claim_decide` returns a status and a borrowed name. The query wrapper formats the handle error and `strdup`s it in its own translation unit.
- The first Test 91 run reported `variableScope` on `session_json` in `worker_pool.c` and `constParameterPointer` on `scripting_session_slot`. The second run, after those two edits, reported `constParameterPointer` on `scripting_session_clear` and `scripting_session_export`. Making those const made the same finding eligible on `scripting_session_copy_state`'s source state, `scripting_claim_decide`, and `scripting_submit_in_session`. Each one only passes the `lua_State` through. The third run is the gate above.
- Lua refusals set the handle error and do not submit. The strings match the HTTP bodies: `Missing required authenticated parameter: <name>` and `Authenticated parameter mismatch`. A copy failure uses `session claims unavailable`. `determine_queries_http_status` is not used on this path.
- A script-endpoint or MCP invocation that carried a JWT database is bound even when `session` is NULL, so `H.altquery` into a different database that has `ClaimParams` fails closed. MCP binds `MCP_AUTH_KIND_HYDROGEN_JWT` only when `database` is non-empty. A PAT binds with `user_id` 0 and a NULL session. Webhook jobs and the Orchestrator stay on the unbound submit. `H.authquery` uses the token argument, including when the Orchestrator calls it.
- `mkt` removes `hydrogen_debug`. The debug target does not embed the payload. The gate rebuilt it and ran `embed_payload.sh` once. A second embed stacks a copy. `hydrogen` is 12,568,175 bytes. `hydrogen_debug` is 13,529,215 bytes. Each embeds the 1,379,780-byte archive once. `hydrogen_coverage` and `hydrogen_release` are absent.
- Tests 43, 46, and 47 omit `ClaimParams`, so this phase leaves their responses as they were. Test 47 still warns about an extra PASS/FAIL line on each config-valid check and exits 0.
- `scoreboard.c` is 980 lines. Do not add to it.

**Handoff.**

- Phase 6 starts in a new conversation. Wait for approval before editing source.
- Document logout, renewal, PAT revocation, and QueryRef #020. Document the cross-reference to the separate amanapada membership lifecycle plan. No admin revocation endpoint in v1. The exit gate is Test 40 and Test 90.
- Leave `BlobCell` unparsed. Blob Auth still starts at `acuranzo_1535.lua` and QueryRef #185. Re-check both on disk before writing.
- Phase 1 stays packet handed over until Andrew reports the apply on the databases he owns.
- File sizes: `scripting_session.c` 343, `scripting_session.h` 122, `scoreboard.c` 980, `worker_pool.c` 650, `worker_pool.h` 168, `scripting_invoke.c` 395, `scripting_api_query_submit.c` 407, `scripting_api_internal.h` 414, `scripting_api_mcp.c` 657, `script.c` 856, `mcp_auth.c` 661, `mcp_dispatch.c` 356, the Unity file 474. Keep each C file under 1000 lines.
- The payload archive is still `payloads/payload.tar.br.enc`, 1,379,780 bytes. `hydrogen` and `hydrogen_debug` each embed it once. Do not embed either binary again.
- Do not change `conduit_enforce_claim_params`. Do not call the HTTP claim-send helpers from Lua.

## Phase 6 — Revocation

**Goal.** Document how sessions end when claims change.

**Entry gate.** Phase 5 complete.

**Work items.**

- [x] Document logout, renewal, PAT revocation, and QueryRef #020.
- [x] Document the cross-reference to the separate amanapada membership lifecycle plan. No admin revocation endpoint in v1.

**Done means.** An application has a documented way to end a member's sessions after a claims change.

**Exit gate.** `tests/test_40_auth.sh`, `tests/test_90_markdownlint.sh`.

**Status.** Complete (2026-12-29). No source change. [Ending sessions](/docs/H/core/configuration.md#ending-sessions) is the application-facing description. Logout and OIDC end-session soft-expire the presented JWT through QueryRef #019. Renewal re-runs Get Session Claims when `ClaimParams` is set, and refuses a personal access token that is no longer live. QueryRef #020 deletes every stored JWT row for one account. The application runs that query from its own SQL. Hydrogen has no admin endpoint for it.

**Accomplished.**

- [Ending sessions](/docs/H/core/configuration.md#ending-sessions) covers logout, renewal, `POST /api/auth/tokens/revoke`, QueryRef #020, and the separate amanapada membership lifecycle. [API Overview](/docs/H/core/API_OVERVIEW.md) and [Database Configuration](/docs/H/core/reference/database_configuration.md) point there. [OIDC end-session](/docs/H/api/auth/oidc_rp.md) now says QueryRef #019 sets `valid_until` and keeps the row.
- QueryRef #019's stored statement is the soft-expire in [acuranzo_1411.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1411.lua), not the original delete in [acuranzo_1110.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1110.lua). QueryRef #020 remains the delete in [acuranzo_1111.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1111.lua).
- Test 40, run `test_40_20261229_121247_162725015_3072675`, version 1.12.0: 118 pass, 0 fail, 14.557s. Summary: 8/8 engines. The harness used `hydrogen_debug` because `hydrogen_coverage` and `hydrogen_release` are absent. Login, renewal, and logout passed on every engine.
- Test 90, version 3.1.0: 2 pass, 0 fail, 2.384s. No issues in 397 markdown files. That run includes this close. The link check resolved 3,277 of 3,277 links across 373 files.

**Lessons learned.**

- `delete_jwt_from_storage` still has that name. Since [acuranzo_1411.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1411.lua) it sets `valid_until` to now and keeps the row. The original QueryRef #019 text in [acuranzo_1110.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1110.lua) is a delete and is no longer the live statement.
- `POST /api/auth/tokens/revoke` revokes the access token. `access_token_refresh_roles` runs on renewal, not on every request. A JWT already minted from that access token stays valid until it expires, logout ends it, or QueryRef #020 deletes the account's rows. The design note's shorter sentence is unchanged. The operator page states the renewal check.
- QueryRef #020 deletes `tokens` rows. It does not revoke personal access tokens. A still-live access token can mint a new session.
- This phase did not change C, so the trial build and cppcheck were not part of the gate. Test 40 still ran, on the debug binary the harness prefers while `hydrogen_debug` is present.

**Handoff.**

- Phase 7 starts in a new conversation. Wait for approval before editing source.
- Confirm that session claims are available to the Blob API for [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md). Blob implementation and its migration stay in that plan. Do not parse `BlobCell` in this plan. The exit gate is Test 74 and Test 10.
- Phase 1 stays packet handed over until Andrew reports the apply on the databases he owns.
- `hydrogen_debug` is the binary blackbox tests select while `hydrogen_coverage` and `hydrogen_release` are absent. It embeds the 1,379,780-byte payload once. Do not embed it again.
- File sizes are unchanged from Phase 5. `scoreboard.c` is 980 lines.

## Phase 7 — Blob API Handoff

**Goal.** Hand blob authorization to the separate blob plan.

**Entry gate.** Phase 6 complete.

**Work items.**

- [x] Confirm that session claims are available to the Blob API for [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md). Blob implementation and migration are tracked in that plan.

**Done means.** The blob plan can use the validated `session` claims. Existing blob behavior remains unchanged until that plan enables cells.

**Exit gate.** `tests/test_74_blob.sh`, `tests/test_10_unity.sh`.

**Status.** Complete (2026-12-29). No source change. [Session claims available to this plan](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md#session-claims-available-to-this-plan) records the two places Blob Auth can read the validated object. `BlobCell` is not parsed. Blob paths, registry queries, upload tokens, and responses are unchanged.

**Accomplished.**

- `validate_jwt` deep-copies a JSON object `session` onto `jwt_claims_t.session`. The claims struct owns it. A missing claim, and any claim that is not a JSON object, leaves the pointer NULL. `blob_api_handle_immediate` and `blob_api_put_first` already hold `jwt.claims` until `free_jwt_claims`. They copy `database` and `roles` only. `BlobApiCall` and `BlobUpload` have no session field. `free_jwt_claims` releases the object, so Blob Auth copies it with `json_deep_copy` before that call.
- A script or MCP job invoked with a Hydrogen JWT already stores `user_id`, the database, and that object in [`scripting_session.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_session.c). `scripting_session_export` returns an owned copy. The script cannot change the stored object. A bound job whose object is NULL is still bound. Orchestrator and webhook jobs are not bound. `H_lua_blob_snapshot_database` still stores only the database name.
- `src/` does not mention `BlobCell`.
- Test 74, run `test_74_20261229_124550_097918173_3157477`, version 1.0.2: 22 pass, 0 fail, 3.369s. The harness used `hydrogen_debug`.
- Test 10, run `test_10_20261229_124607_762603962_3159961`, version 3.5.0: 1435 pass, 0 fail, 85.632s. Unity 13,492 / 13,492. The executable-count line says 1432. The summary box is 1435.
- Markdownlint of the plan files exited 0. The link check resolved 3,280 of 3,280 links across 373 files. That run includes this close.

**Lessons learned.**

- The object is already on the claims struct at both blob JWT sites. The handlers do not read it. A later phase that keeps it past `free_jwt_claims` has to `json_deep_copy` it first.
- `validate_jwt` copies `session` only when the claim is a JSON object. Blob Auth's type check belongs with `BlobCell`, which this phase left unparsed.
- Lua blob calls still snapshot the database name from the job. The cell comes from `scripting_session_export`, which the script cannot rewrite. A bound job can carry a NULL session object, and that is still a bound job.
- This phase did not change C, so the trial build and cppcheck were not part of the gate. Test 74 ran on `hydrogen_debug`. The payload was not embedded again.

**Handoff.**

- Phase 8 starts in a new conversation. Wait for approval before editing.
- Finish `docs/H/core/configuration.md`, the Conduit API docs, the Lua docs, and the Blob docs, then run `tests/test_00_all.sh`. [Ending sessions](/docs/H/core/configuration.md#ending-sessions) is already written.
- Leave `BlobCell` unparsed. Blob Auth still starts at `acuranzo_1535.lua` and QueryRef #185. Re-check both on disk before writing.
- Phase 1 stays packet handed over until Andrew reports the apply on the databases he owns.
- `hydrogen_debug` embeds the 1,379,780-byte payload once. Do not embed it again.
- File sizes are unchanged from Phase 5. `scoreboard.c` is 980 lines.
- Blob Auth reads the HTTP cell from `jwt.claims->session` before `free_jwt_claims`, and the Lua cell from `scripting_session_export`.

## Phase 8 — Docs and Full Regression

**Goal.** Finish documentation and prove nothing else changed.

**Entry gate.** Phase 7 complete.

**Work items.**

- [x] `docs/H/core/configuration.md`, Conduit API docs, Lua docs, Blob docs.
- [x] Full suite.

**Done means.** The full test suite passes and docs describe the feature.

**Exit gate.** `tests/test_00_all.sh`.

**Status.** Complete (2026-12-29). Suite `20261229_153428_299361427_399295` is 72 tests, 8,530 pass, 0 fail, elapsed 00:22:41.755. Andrew reported process exit 0. All 58 parallel job files end in 0. Test 26 is 40/40 on version 2.9.2. Test 30 is 39/39, and all nine engines recorded `DQM_INITIALIZATION_COMPLETED`.

**Accomplished.**

- Operator pages describe the integer rules, the cross-database check, the public endpoints that stay unchecked, QueryRef #184, and the fact that the Blob API does not read `session`. The pages are [configuration.md](/docs/H/core/configuration.md), [API_OVERVIEW.md](/docs/H/core/API_OVERVIEW.md), [LUA_GUIDE.md](/docs/H/LUA_GUIDE.md), [lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md), [mcp.md](/docs/H/core/subsystems/mcp/mcp.md), [PARAMETER_TYPES.md](/docs/H/database/PARAMETER_TYPES.md), [blob_endpoints.md](/docs/H/api/blob/blob_endpoints.md), and [blob_operator.md](/docs/H/api/blob/blob_operator.md). [Ending sessions](/docs/H/core/configuration.md#ending-sessions) was already written in Phase 6.
- The suite that exited 1 at 13:49 failed in Test 26, not in session claims. Payload and filesystem login shared `/tmp/test26_login_$$.json`, and a body containing the letters `error` was treated as a failed login. Both servers had returned HTTP 200. The failure was a warning with no open TEST, so the results table stayed all passes. `terminal_utils.sh` 1.2.1 and `test_26_terminal.sh` 2.9.2 give each job its own file, accept `.token`, and count a real miss. The 15:34 suite includes that fix.
- No migration was added in Phases 5–8. SchemaTool was not run. `BlobCell` is not parsed.

**Lessons learned.**

- The results table counts closed TEST/PASS pairs. `print_result` with no open TEST is a warning and does not increment the fail column. The orchestrator still exits 1 when the script returns 1. The 13:12 suite did this from Test 30's MariaDB lead-queue timeout. The 13:49 suite did it from Test 26. A green table is not the gate.
- `$$` inside a background job is the parent shell. Two parallel logins need two response files.
- The amanapada appendix is the adoption handoff. This phase did not change amanapada.

**Handoff.**

- This plan is finished. The archive is [SESSION_CLAIMS_COMPLETE.md](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md).
- [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md) is a separate plan and was not started. It still begins at `acuranzo_1535.lua` and QueryRef #185. Re-check both on disk before numbering. Copy `session` with `json_deep_copy` before `free_jwt_claims`.
- Phase 1 stays packet handed over. SchemaTool was not run.
- The appendix is outside Hydrogen. Do not implement it from this plan.

## Backward Compatibility

- No `ClaimParams`: no session-claims query call, no `session` claim, no enforcement, same tokens.
- Existing tokens issued before configuration have no `session`. After configuration, a mapped claim under `session` is missing, so a supplied mapped parameter gets the security error until the user signs in again or renews (renewal re-runs the query). Plan the rollout so configuration and re-login happen together.
- `user_id` is already a top-level claim, so `"ACCOUNT_ID": "user_id"` works for tokens minted before the feature, once enforcement is configured.
- Public endpoints are unchanged.
- Clients that already send the correct `TREE_ID` / `ACCOUNT_ID` keep working.

## Appendix — amanapada Adoption

Not part of the Hydrogen phases. After Hydrogen ships:

1. amanapada migration: supply the body of Get Session Claims (or an amanapada query selected by `SessionClaimsQueryRef`) so it returns `{"tree_id": <tree>}` for the account, one tree per session, from `amanapada.tree_members` or the account's tree.
2. amanapada Hydrogen config for the `AMANAPADA` database:
   - `ClaimParams`: `"ACCOUNT_ID": "user_id"`, `"TREE_ID": "session.tree_id"`
   - `RequiredAuthParams`: `["ACCOUNT_ID", "TREE_ID"]`.
   - Both required parameters must be present on every authenticated query request, because `RequiredAuthParams` is per database. Update `runAuthQuery` in amanapada's `src/api.js`, which currently adds only `TREE_ID` and skips queries 4634 and 4635, to send both `ACCOUNT_ID` (the signed-in caller) and `TREE_ID` (from the session) on every request. Queries that do not reference one of these parameters receive it only for the claim check. Unused parameters are currently only a warning (see `check_unused_parameters_simple()` in `src/api/conduit/helpers/parameter_processing.c`); enforce the claims on the incoming request before any such parameter could be dropped.

   **Rename parameters for other people — Decision (Andrew, 2026-12-28).** `ACCOUNT_ID` always means the caller in amanapada. Rename every existing `ACCOUNT_ID` that identifies the person being viewed or edited, in the SQL, in the callers in `src/`, and in `tests/isolation/`. Deploy the SQL and frontend changes together, and enable enforcement only after that. All current uses in queries 4600–4645, checked against the live definitions:

   | QueryRef | Query | Current meaning of `ACCOUNT_ID` | Change |
   | --- | --- | --- | --- |
   | 4601 | Get Person Notes | Person whose notes are read | Rename to `PERSON_ID` |
   | 4602 | Get Person Documents | Person whose documents are read | Rename to `PERSON_ID` |
   | 4603 | Update Common Name | Person being edited | Rename to `PERSON_ID` |
   | 4604 | Update Primary Portrait | Person being edited | Rename to `PERSON_ID` |
   | 4609 | Update Account Relationships | Person whose relationships change | Rename to `PERSON_ID` |
   | 4610 | Update Account Events | Person whose events change | Rename to `PERSON_ID` |
   | 4611 | Upsert Story Note | Person the story belongs to | Rename to `PERSON_ID` |
   | 4612 | Delete Story Note | Person the story belongs to | Rename to `PERSON_ID` |
   | 4616 | Update Birth Name | Person being edited | Rename to `PERSON_ID` |
   | 4617 | Append History Action | Subject of the history entry; may be 0. The actor is the separate `ACTOR_ID` | Rename to `PERSON_ID`; replace `ACTOR_ID` with `ACCOUNT_ID` for signed-in callers, retaining any intentional researcher attribution separately |
   | 4618 | Update Account Access, Personal Key & Agents | Person whose access settings change | Rename to `PERSON_ID` |
   | 4637 | Upsert Tree Member | Account being added or changed as a member | Rename to `PERSON_ID` |
   | 4644 | Upsert Memorial | Person commemorated by the memorial | Rename to `PERSON_ID` |
   | 4629 | List Family Messages | Caller | Keep `ACCOUNT_ID` |
   | 4631 | Mark Family Thread Read | Caller | Keep `ACCOUNT_ID` |
   | 4634 | List My Trees | Caller | Keep `ACCOUNT_ID` |

   Other parameters that currently carry the caller's identity must also be replaced by `ACCOUNT_ID`: `SENDER_ACCOUNT_ID` (4630), `AUTHOR_ACCOUNT_ID` (4633), `CREATED_BY` (4621, 4624, 4635, 4639, 4640), `CALLER_ID` (4638), `REVIEWED_BY` (4641), and `PUBLISHED_BY` (4644). Otherwise the caller could still supply an identity through those names.

   Parameters that already have their own names for another person or object remain separate and must be scoped to the caller's tree: `RECIPIENT_ACCOUNT_ID` (4630), `CLAIMED_BY` (4621, 4622), `SUBJECT_ID` (4638, 4639), `OBJECT_ID` (4639), and `ENTITY_ID` (4642).
3. amanapada SQL cleanups:
   - Remove `COALESCE(NULLIF(:TREE_ID, 0), 1)` fallbacks (4600 and the other tree-scoped queries), so a missing or 0 tree never becomes tree 1.
   - Remove the hardcoded `OR CAST(:ACCOUNT_ID AS integer) = 1074` in 4634.
   - Use `ACCOUNT_ID` for sender, author, and creator in 4630, 4633, and 4635, and for the other caller-identity parameters listed above.
   - Add `TREE_ID` scoping where it is missing.
   - Curator-role checks on curator-only writes.
4. `mcp/lua/Gate.lua` around line 328: for curator JWT callers, verify membership for `params.tree_id` instead of trusting it. Researcher PATs already derive `tree_id` from `amanapada.researchers`.
5. Revoke a member's tokens through QueryRef #020 from amanapada SQL when claims change. See the cross-reference in [Revocation](#4-revocation) for the amanapada logout review and the separate membership lifecycle plan.
6. Update `G.query` in `mcp/lua/Gate.lua`, which sends amanapada MCP SQL through `H.altquery_sync`, so that each query also supplies the `ACCOUNT_ID` and `TREE_ID` required by the session. Use the verified server-side session values.
7. Blobs: set `"BlobCell": "tree_id"` for `AMANAPADA` and follow the migration appendix in [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md). This covers every blob type (photos, documents, audio, and others).

Also update the isolation tests and the frontend together with any parameter rename. **Success.** `npm run test:isolation` in `amanapada/` passes 95/95. Current result (2026-12-28): 44 passed, 51 failed, 95 total. Test files: `amanapada/tests/isolation/verify-isolation.mjs`, `fixture.mjs`, `lib/db.mjs`, `README.md`. Also re-run `node mcp/verify-mcp-live.mjs` (baseline 44/44).

## Open Questions for Andrew

None remaining from the 2026-12-28 review. The separate amanapada logout review and membership lifecycle plan are tracked as related work under [Revocation](#4-revocation).

## Working Log

### 2026-12-29 — Phase 0

Andrew approved Phase 0. Disk check: next file `acuranzo_1534.lua`, next caller-facing QueryRef #184. Suite `20261229_003545` already held Tests 10, 40, 52, 54, and 55 green. Its parallel Test 53 failed readiness because `Demo_SQL` bootstrap never finished. Isolated Test 53 `20261229_005613` passed 83/83 in 17.790s. No source change. Phase 1 is next.

### 2026-12-29 — Phase 1

Andrew chose `TYPE_INTERNAL_SQL` and column `session_claims`. Wrote `acuranzo_1534.lua`, QueryRef #184. Test 31, Test 98, and tests 32–39 passed. Test databases show `APPLY = 1534`. Packet handed over. SchemaTool was not run. Phase 2 waits on the apply report.

### 2026-12-29 — Phase 2

Andrew continued after the packet handoff. Phase 1 stays packet handed over. Added `ClaimParams`, `RequiredAuthParams`, and `SessionClaimsQueryRef` on `DatabaseConnection`, with validation in `config_databases_claims.c`. `BlobCell` is ignored. `mkt` exited 0 in 6m 50s. Test 10 `test_10_20261229_021409_888000364_228193` is 1432/1432 in 171.053s. Test 17 `test_17_20261229_021409_859775273_228182` is 12/12 in 1.226s. Test 91 is 2/2 in 181.348s. Test 93 is 158/158 in 13.100s. No token carries `session`. Phase 3 is next.

### 2026-12-29 — Phase 3

Andrew continued into Phase 3. Tokens gain `session` only when `ClaimParams` and a positive query ref are set. `mkt` exited 0 in 3m 51s. Test 10 follow-up `test_10_20261229_025255_256969803_449366` is Unity 13,446 / 13,446. The earlier full run `test_10_20261229_024915_790052933_386274` was 1433/1433 in 121.043s. Test 40 `test_40_20261229_025255_278035090_449376` is 118/118 in 21.441s on 8 engines. Test 42 `test_42_20261229_025255_332148865_449406` is 89/89 in 26.378s. Test 11 `test_11_20261229_025255_334943796_449421` is 6/6 in 0.803s with no leaks. Test 91 is 2/2 in 16.050s. Phase 4 is next.

### 2026-12-29 — Phase 4

Andrew continued into Phase 4. The four authenticated Conduit endpoints enforce integer claim parameters when `ClaimParams` is set. `mkt` exited 0 in 3m 18s. `mkq` after the cppcheck fix exited 0 in 2m 46s. Test 10 `test_10_20261229_032059_699898829_609702` is 1434/1434 in 120.778s, Unity 13,478 / 13,478. Test 52 is 71/71 in 26.427s. Test 53 is 83/83 in 29.169s. Test 54 is 28/28 in 23.718s. Test 55 is 52/52 in 25.812s. Test 11 is 6/6 in 1.086s with no leaks. Test 41 is 14/14 in 69.469s with no leaks. Test 91 is 2/2 in 7.423s. `session` stays out of Lua and MCP. Phase 5 is next.

### 2026-12-29 — Phase 5

Andrew continued into Phase 5. A script or MCP tool invoked with a Hydrogen JWT exposes `session` and enforces `ClaimParams` on `H.query`, `H.altquery`, and `H.authquery`. `mkt` exited 0 in 3m 49s. `mkq` after the final const-pointer fix exited 0 in 3m 4s. Test 10 `test_10_20261229_111315_532130749_2788864` is 1435/1435 in 108.750s, Unity 13,492 / 13,492. Test 43 is 55/55 in 22.248s. Test 46 is 21/21 in 12.755s. Test 47 is 23/23 in 24.024s. Test 98 is 2/2 in 15.505s. Test 11 `test_11_20261229_112536_768344330_2911546` is 6/6 in 0.807s with no leaks. Test 91 is 2/2 in 10.112s. Phase 6 is next.

### 2026-12-29 — Phase 6

Andrew continued into Phase 6. No source change. Ending sessions is documented in `docs/H/core/configuration.md`. Test 40 `test_40_20261229_121247_162725015_3072675` is 118/118 in 14.557s on 8 engines. Test 90 is 2/2 in 2.384s, no issues in 397 files. The link check resolved 3,277 of 3,277 links. Phase 7 is next.

### 2026-12-29 — Phase 7

Andrew continued into Phase 7. No source change. The Blob Auth plan records that the validated `session` object is already on the JWT and in the trusted Lua store. Test 74 `test_74_20261229_124550_097918173_3157477` is 22/22 in 3.369s. Test 10 `test_10_20261229_124607_762603962_3159961` is 1435/1435 in 85.632s, Unity 13,492 / 13,492. The link check resolved 3,280 of 3,280 links. Phase 8 is next.

### 2026-12-29 — Phase 8

Andrew reported the full suite exited 0. Suite `20261229_153428_299361427_399295` is 8,530/8,530 in 00:22:41.755. Test 26 is 40/40 on version 2.9.2. Test 30 is 39/39 with every engine's lead queue complete. Operator docs were already written. The plan is archived. Blob Auth was not started.
