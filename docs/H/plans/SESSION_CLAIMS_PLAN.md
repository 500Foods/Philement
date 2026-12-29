<!-- markdownlint-disable MD024 -->

# Hydrogen Session Claims and Authenticated Parameter Enforcement

**Date:** 2026-12-28 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Open design questions answered by Andrew on 2026-12-28. Blob design superseded on 2026-12-29 by [BLOB_AUTH_PLAN.md](/docs/H/plans/BLOB_AUTH_PLAN.md). No source, migration, or config has been changed.
**Target:** Hydrogen auth (JWT minting and validation), Conduit authenticated query endpoints, Lua scripting, MCP dispatch, and the Blob API. Adoption by amanapada is an appendix.
**Related:** [`BLOB_AUTH_PLAN.md`](/docs/H/plans/BLOB_AUTH_PLAN.md), [`OAUTH_21_PLAN.md`](/docs/H/plans/OAUTH_21_PLAN.md), [`LUA_SUPPORT_COMPLETE.md`](/docs/H/plans/complete/LUA_SUPPORT_COMPLETE.md), [`PARAMETER_TYPES.md`](/docs/H/database/PARAMETER_TYPES.md)

## Problem

Conduit's authenticated endpoints validate the caller's JWT, but the only claim they use for the query is `database`. Every other parameter, including parameters an application treats as "who is calling" or "which tenant", is taken from the request body exactly as the client sent it.

This was measured on amanapada (t-amanapada, 2026-12-28). A signed-in owner of a second test family sent `TREE_ID=1` and read the Simard family graph (Conduit 4600, 349 rows), notes, documents, stories, history, claims, revisions, members, and memorials, and wrote into tree 1 through the update queries. The reverse direction leaked too. `src/api/conduit/auth_query/auth_query.c` routes by `jwt_result->claims->database` and then calls `handle_parameter_processing()` on the client's `params`. The Blob API (`src/api/blob/blob_http.c`) likewise serves any blob to any valid JWT for that database: a Family B token fetched Family A document 5008 (HTTP 200, 656,311 bytes).

The repeatable test is `amanapada/tests/isolation/verify-isolation.mjs` (`npm run test:isolation`). Current result: **44 passed, 51 failed (leaks), 95 total**.

## Goal

Add a regular, project-agnostic Hydrogen feature:

1. At token mint time, optionally run a system query that returns a JSON object of **session claims**, and store that object in the JWT.
2. At every authenticated query entry point, optionally bind configured parameter names to those claims: reject a missing required parameter, and reject a supplied parameter that does not equal the claim.
3. Optionally store and authorize blobs by cell, using a session claim (see [BLOB_AUTH_PLAN.md](/docs/H/plans/BLOB_AUTH_PLAN.md)).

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

Proposed, **to be re-checked on disk before numbering**:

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

**Decision (Andrew, 2026-12-29 00:05 PCT).** Protect blobs with per-cell folders instead of the previously proposed blob access check query. The optional per-database setting `Databases.Connections.<Name>.BlobCell` names a session claim, for example `"BlobCell": "tree_id"` (`session.tree_id`), with the same integer-only rules. It applies to every blob store and blob type in that database. See [BLOB_AUTH_PLAN.md](/docs/H/plans/BLOB_AUTH_PLAN.md).

### Future: masquerade

Out of scope for v1. Noted 2026-12-28 in response to Andrew's question about masquerading.

An administrator requests a masquerade token. Hydrogen mints it with the **target account's** identity and session claims, plus an audit claim naming the administrator (for example, `"masq_by"`: the administrator's `user_id`). The normal `ClaimParams` and `RequiredAuthParams` enforcement then applies unchanged, because the token is already the target account's session. Audit records, including actions and revocation logs, record both the acting account and `masq_by`, so every action remains attributable to the administrator. There is still no path that overrides query parameters. Renewal, expiry, and revocation of masquerade tokens would be designed when this feature is picked up.

## Phases

| Phase | Scope | Effort |
| --- | --- | --- |
| 0 | Confirm numbering and baseline | Easy |
| 1 | Acuranzo system query Get Session Claims | Easy |
| 2 | Config: `ClaimParams`, `RequiredAuthParams`, `SessionClaimsQueryRef` | Easy |
| 3 | Mint and parse `session` claims | Medium |
| 4 | Shared enforcement helper and Conduit endpoints | Medium |
| 5 | Lua, script endpoint, and MCP `_hydrogen` exposure and enforcement | Medium |
| 6 | Revocation documentation | Easy |
| 7 | Handoff to blob cell plan | Easy |
| 8 | Docs, full regression, and amanapada adoption handoff | Easy |

How a phase runs: [`/docs/PLANNING.md`](/docs/PLANNING.md). Each phase waits for approval before source edits.

## Phase 0 — Decisions and Baseline

**Goal.** Record a green baseline.

**Entry gate.** Andrew has reviewed this plan.

**Work items.**

- [ ] Re-check the next free Acuranzo migration file and QueryRef.
- [ ] Run the baseline suite listed in the exit gate with no changes.

**Done means.** Baseline results are recorded.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_40_auth.sh`, `tests/test_52_conduit_auth_query.sh`, `tests/test_53_conduit_auth_queries.sh`, `tests/test_54_conduit_alt_query.sh`, `tests/test_55_conduit_alt_queries.sh` pass.

## Phase 1 — Acuranzo System Query

**Goal.** Add Get Session Claims using the existing migration convention.

**Entry gate.** Phase 0 complete.

**Work items.**

- [ ] Add the migration (proposed `acuranzo_1534.lua`, QueryRef #184) with forward and reverse, modeled on `acuranzo_1108.lua`.
- [ ] Default body returns an empty JSON object.
- [ ] Ship it as a normal base Acuranzo migration; verify that Hydrogen calls the query only when `ClaimParams` is configured.
- [ ] Update the migration table in `elements/002-helium/acuranzo/README.md`.

**Done means.** The query exists where the chosen approach says it should, and reverses cleanly.

**Exit gate.** `tests/test_31_migrations.sh` and the engine migration tests `test_32` through `test_39`, plus `tests/test_98_luacheck.sh`.

## Phase 2 — Configuration

**Goal.** Parse and validate the new per-connection keys, defaulting to off.

**Entry gate.** Phase 1 complete.

**Work items.**

- [ ] Add fields to `DatabaseConnection` and parsing in `src/config/config_databases.c`.
- [ ] Validation rules from Design section 2.
- [ ] Unity tests for defaults, valid config, and each validation error.
- [ ] Config docs.

**Done means.** Configs without the keys load exactly as before, and invalid combinations fail startup with a clear message.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_17_startup_shutdown.sh`, `tests/test_91_cppcheck.sh`, `tests/test_93_jsonlint.sh`.

## Phase 3 — Mint and Parse Session Claims

**Goal.** Put the `session` object into tokens only when configured, and parse it back.

**Entry gate.** Phase 2 complete.

**Work items.**

- [ ] Call Get Session Claims from `generate_jwt_with_oidc()` and from `generate_new_jwt()` when configured.
- [ ] Add the object with jansson, not string concatenation, so JSON content is encoded safely.
- [ ] Add `session` to `jwt_claims_t`, parse it in `validate_jwt()`, free it in `free_jwt_claims()`.
- [ ] Fail closed if the query is missing or fails.
- [ ] Unity tests: login, PAT grant, OIDC callback shape, renewal, and unconfigured tokens unchanged.

**Done means.** Configured databases mint tokens containing `session`, and unconfigured databases mint tokens identical to today.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_40_auth.sh`, `tests/test_42_oidc_rp.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_91_cppcheck.sh`.

## Phase 4 — Enforcement Helper and Conduit Endpoints

**Goal.** Enforce claim parameters in `auth_query`, `auth_queries`, `alt_query`, and `alt_queries`.

**Entry gate.** Phase 3 complete.

**Work items.**

- [ ] Implement `conduit_enforce_claim_params()` with the integer rules in Datatypes.
- [ ] Call it from the four endpoints; batch pre-check as decided.
- [ ] 400 and 403 responses and logging without values.
- [ ] Unity tests for match, mismatch, missing, wrong type group, duplicate group, null, missing claim, 0 claim, non-integer claim, unconfigured database.

**Done means.** A configured database rejects missing required parameters with 400 and mismatched parameters with 403 on all four endpoints, and an unconfigured database behaves as before.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_52_conduit_auth_query.sh`, `tests/test_53_conduit_auth_queries.sh`, `tests/test_54_conduit_alt_query.sh`, `tests/test_55_conduit_alt_queries.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_41_exercise_asan.sh`, `tests/test_91_cppcheck.sh`.

## Phase 5 — Lua, Script Endpoint, and MCP

**Goal.** Expose `session` to scripts and enforce claim parameters on queries run by session-invoked scripts.

**Entry gate.** Phase 4 complete.

**Work items.**

- [ ] Add `session` in `conduit_script_claims_to_hydrogen()`.
- [ ] Add `session` to `_hydrogen` in `src/mcp/mcp_dispatch.c`.
- [ ] Carry the session claims with the script job so `H.authquery`, `H.query`, and `H.altquery` can enforce.
- [ ] Orchestrator and other non-session scripts are not checked.

**Done means.** A script or MCP tool invoked with a session cannot bind a mapped parameter to a value other than the claim, and unconfigured databases are unchanged.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_43_scripting.sh`, `tests/test_46_conduit_script.sh`, `tests/test_47_mcp.sh`, `tests/test_98_luacheck.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_91_cppcheck.sh`.

## Phase 6 — Revocation

**Goal.** Document how sessions end when claims change.

**Entry gate.** Phase 5 complete.

**Work items.**

- [ ] Document logout, renewal, PAT revocation, and QueryRef #020.
- [ ] Document the cross-reference to the separate amanapada membership lifecycle plan. No admin revocation endpoint in v1.

**Done means.** An application has a documented way to end a member's sessions after a claims change.

**Exit gate.** `tests/test_40_auth.sh`, `tests/test_90_markdownlint.sh`.

## Phase 7 — Blob API Handoff

**Goal.** Hand blob authorization to the separate blob plan.

**Entry gate.** Phase 6 complete.

**Work items.**

- [ ] Confirm that session claims are available to the Blob API for [BLOB_AUTH_PLAN.md](/docs/H/plans/BLOB_AUTH_PLAN.md). Blob implementation and migration are tracked in that plan.

**Done means.** The blob plan can use the validated `session` claims. Existing blob behavior remains unchanged until that plan enables cells.

**Exit gate.** `tests/test_74_blob.sh`, `tests/test_10_unity.sh`.

## Phase 8 — Docs and Full Regression

**Goal.** Finish documentation and prove nothing else changed.

**Entry gate.** Phase 7 complete.

**Work items.**

- [ ] `docs/H/core/configuration.md`, Conduit API docs, Lua docs, Blob docs.
- [ ] Full suite.

**Done means.** The full test suite passes and docs describe the feature.

**Exit gate.** `tests/test_00_all.sh`.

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
7. Blobs: set `"BlobCell": "tree_id"` for `AMANAPADA` and follow the migration appendix in [BLOB_AUTH_PLAN.md](/docs/H/plans/BLOB_AUTH_PLAN.md). This covers every blob type (photos, documents, audio, and others).

Also update the isolation tests and the frontend together with any parameter rename. **Success.** `npm run test:isolation` in `amanapada/` passes 95/95. Current result (2026-12-28): 44 passed, 51 failed, 95 total. Test files: `amanapada/tests/isolation/verify-isolation.mjs`, `fixture.mjs`, `lib/db.mjs`, `README.md`. Also re-run `node mcp/verify-mcp-live.mjs` (baseline 44/44).

## Open Questions for Andrew

None remaining from the 2026-12-28 review. The separate amanapada logout review and membership lifecycle plan are tracked as related work under [Revocation](#4-revocation).
