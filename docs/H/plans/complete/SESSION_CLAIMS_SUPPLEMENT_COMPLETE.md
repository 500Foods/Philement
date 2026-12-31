<!-- markdownlint-disable MD024 -->

# Session Claims Supplement — MCP PAT Sessions and Batch Unused Claim Parameters

**Date:** 2026-12-29 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Complete 2026-12-30 for the Hydrogen changes. Suite `20261230_001321_346757160_3876132` is 8,637 pass and 1 fail. The fail was Test 90 in `OAUTH_21_PLAN.md`. Andrew fixed that file. Test 90 at 2026-12-30 00:48:35 is 2/2, no issues in 398 files. The orchestrator was not re-run. Live checks 17–22 and section 8 were not run.
**Target:** Hydrogen MCP PAT authentication (`src/mcp/`), Conduit batch authenticated queries (`src/api/conduit/auth_queries/`), and a code check of the Blob cell and quota paths before Blob Auth Phase 5.
**Related:** [SESSION_CLAIMS_COMPLETE.md](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md), [BLOB_AUTH_PLAN_COMPLETE.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md), [OAUTH_21_PLAN.md](/docs/H/plans/complete/OAUTH_21_PLAN_COMPLETE.md)

Line numbers below were read from the Hydrogen source on angrin at 2026-12-29 22:10 PCT. Re-check each line before editing, because other work may have moved it.

## 1. Why This Supplement Exists

The amanapada session-claims rollout (migration 018, QueryRef #184, `ClaimParams`, `RequiredAuthParams: ["ACCOUNT_ID", "TREE_ID"]`) exposed two Hydrogen gaps. Both were found on live t-amanapada on 2026-12-29 between 20:37 and 20:55 PCT.

| # | Gap | Live symptom | amanapada workaround in place |
| --- | --- | --- | --- |
| G1 | An MCP `pat_` token is bound to the Lua job with `user_id = 0` and no `session`. | `Amanapada.search_people` with the researcher PAT returns a tool error `auth lookup failed: Missing required authenticated parameter: ACCOUNT_ID`. Every PAT `tools/call` fails. `initialize` still returns HTTP 200. | None possible in Lua. Gate cannot supply a claim that Hydrogen does not bind. |
| G2 | `POST conduit/auth_queries` treats an unused supplied parameter as a failure. Single `POST conduit/auth_query` only logs it as a warning. | A batch of 4601 + 4602 from a tree-1 account returned HTTP 400, and each item said `"error": "Parameter processing failed"`, `"message": "Unused Parameters: ACCOUNT_ID, then Unused parameters: ACCOUNT_I"`. The same calls sent singly returned HTTP 200. The person photo drawer was empty for every person. | amanapada v0.21.59 routes authenticated reads through single `auth_query` (`src/api.js` `runAuthQuery`). |

The OAuth plan already names G1: [OAUTH_21_PLAN.md](/docs/H/plans/complete/OAUTH_21_PLAN_COMPLETE.md) section A4 says of MCP with a `pat_` token: "`user_id = 0`, `session` NULL, but bound as a Hydrogen JWT". This supplement specifies that fix on its own, so it can ship before the rest of the OAuth work.

## 2. Rules for This Work

- No new configuration keys. Both fixes use the existing `ClaimParams`, `RequiredAuthParams` and `SessionClaimsQueryRef` on `Databases.Connections[]`.
- Inert unless configured. A database connection with no `ClaimParams` (`claim_param_count <= 0`) must behave exactly as it does today, for PAT calls and for batches.
- Project- and database-agnostic. Hydrogen learns nothing about trees, researchers or families. It only maps a PAT to its account and runs the configured claims query.
- Python-free. Do not change any Hydrogen code outside the files named here.
- Do not change the public batch endpoint `conduit/queries` (see section 4.4).
- Do not roll pods. Garnet rolls t-amanapada after the binary is built.

## 3. G1 — MCP PAT Sessions

### 3.1 Current behaviour (verified in code)

1. `src/mcp/mcp_auth.c:524–565`, `mcp_try_pat()`:
   - Lines 530–532 set `out->user_id = 0` and `out->session = NULL`.
   - Line 534 calls `access_token_accept(token, "", &sub, &roles, &database)`.
   - Line 553 sets `out->kind = MCP_AUTH_KIND_HYDROGEN_JWT`. `user_id` and `session` are never filled.
2. `src/api/auth/tokens/tokens_store.c:217`, `access_token_accept()`: returns 1 for a live grant and fills `sub` with the decimal `grant.account_id` (`snprintf(rendered, ..., "%d", grant.account_id)`), plus `roles` and `database`. It returns 0 when the secret is not a live grant and -1 when the database call failed. The header comment is at `src/api/auth/tokens/tokens.h:157–163`. So the PAT's account id is already available as `sub`; it is simply not copied into `user_id`.
3. `src/mcp/mcp_dispatch.c:312–320`, `mcp_dispatch_submit_protocol()`: when `auth->kind == MCP_AUTH_KIND_HYDROGEN_JWT` and `auth->database` is not empty, it builds borrowed claims with `borrowed.user_id = auth->user_id` (0 for a PAT) and copies `auth->session` only when it is a JSON object (NULL for a PAT). It then calls `scripting_submit_session_job(..., bind)`.
4. `src/scripting/worker_pool.c:340–353` attaches that session to the job, and `worker_pool.c:559` binds it to the Lua state. The bound session is therefore `user_id = 0`, `session = NULL`.
5. `src/scripting/scripting_session.c:285` `scripting_claim_decide()` then enforces claims on every `H.query` / `H.altquery` (`_sync`) in the tool. In `src/api/conduit/helpers/claim_params.c:285–286`, a supplied claim parameter is a mismatch when the claim cannot be read as an integer or `claim_value == 0`. A missing required parameter is `CONDUIT_CLAIM_MISSING` (lines 270–276). With `user_id = 0` and `session = NULL`, a PAT call cannot satisfy `ACCOUNT_ID` (claim 0) or `TREE_ID` (no session), whether or not the Lua supplies them.
6. `params._hydrogen` (`mcp_dispatch.c:135–200`) carries `sub` (the account id string) and `auth_kind` `"hydrogen_jwt"` for PATs (`mcp_dispatch_auth_kind_name`, lines 97–109). It carries `session` only when `auth->session` is an object (lines 193–199). It does not carry `user_id`.

### 3.2 Decision

Give a validated `pat_` the account id and session claims of its own account, using the same loader that mints session claims for login JWTs. Do **not** add a separate PAT kind. Reasons:

- The dispatch bind at `mcp_dispatch.c:312–320` already binds any `MCP_AUTH_KIND_HYDROGEN_JWT` result. Filling `user_id` and `session` on that result is enough; dispatch needs no change.
- It matches OAuth plan S6.6 steps 2–3 and S5.3, which require PAT calls to bind `user_id` and `session` like a Hydrogen JWT.
- A separate kind would need new handling in dispatch, stats and `auth_kind` naming, with no security gain.

The `auth_kind` value stays `"hydrogen_jwt"` for PATs in this change. Changing it to `"pat"` belongs to OAuth S5.3 and is out of scope here.

### 3.3 Required behaviour

Apply only after `access_token_accept()` returned 1 (the PAT is a live grant).

| Case | Required result |
| --- | --- |
| The PAT's database connection has no `ClaimParams` (`claim_param_count <= 0`), or the connection is not found | Unchanged: `user_id = 0`, `session = NULL`, request proceeds. |
| `ClaimParams` configured, `sub` is not a positive decimal integer | Refuse with HTTP 403 (section 3.5). |
| `ClaimParams` configured, and at least one `ClaimParams` path starts with `session.` | Set `user_id` from `sub`. Run `jwt_session_load(user_id, database, &session)` (`src/api/auth/auth_service_jwt_session.c`, declared in `src/api/auth/auth_service_jwt.h:44`). On `JWT_SESSION_READY`, store the returned object in `out->session`. |
| `ClaimParams` configured, every path is `user_id` (no `session.` path) | Set `user_id` from `sub`. Leave `session = NULL`. Do not run the claims query. |
| Claims query fails, is missing, returns no row, or returns something other than one JSON object (`JWT_SESSION_FAILED`) | Refuse with HTTP 403, reason `session_claims_unavailable`. If the failure is a database error, return HTTP 503 instead (section 3.5). |
| Claims query returns `{}` | The loader accepts `{}` as a JSON object (`jwt_session_parse_cell`). Store it. Do not refuse at authentication. Any `RequiredAuthParams` entry mapped to `session.KEY` is then missing from the claims, so `claim_params.c:285` refuses each tool query with `Authenticated parameter mismatch`. This fails closed at the query, which is the same outcome a login JWT with `session: {}` gets today. |
| Claims query returns an object whose `session.KEY` is not a positive integer | Same as `{}`: stored, and tool queries that need that key are refused by the claim check. |

Load the claims **per HTTP request**, inside `mcp_try_pat()`, not once per MCP session. Reasons: `access_token_accept()` already checks the grant in the database on every request, so revocation is immediate; #184 re-reads the stored active tree, so a tree change applies on the next request; and per-request loading does not depend on `Mcp-Session-Id`, which keeps it compatible with stateless MCP (OAuth A10.2). Do not cache claims across requests or pods.

### 3.4 Implementation steps

1. In `src/mcp/mcp_auth.c`, add a static helper, for example `mcp_pat_bind_claims(McpAuthResult *out)`, and call it from `mcp_try_pat()` after the grant is accepted and `out->sub`, `out->roles` and `out->database` are set (after line 556), before `return true`.
2. The helper:
   1. Finds the connection for `out->database` with `find_database_connection()` (`src/config/config_databases.h`). If none, or `claim_param_count <= 0`, return "unchanged".
   2. Parses `out->sub` strictly: all characters digits, value > 0, value <= `INT_MAX`. Otherwise return "denied".
   3. Sets `out->user_id` to that value.
   4. Checks whether any `conn->claim_params[i].path` starts with `"session."`. If none, return "bound".
   5. Calls `jwt_session_load(out->user_id, out->database, &session)`. `JWT_SESSION_READY`: `out->session = session`. `JWT_SESSION_OFF`: leave `session = NULL` (this happens only if `SessionClaimsQueryRef` is 0, which the config loader prevents when a `session.` path exists; see `config_databases.h:66–67`). `JWT_SESSION_FAILED`: return "denied". `jwt_session_load` already logs `Session claims refused for account_id=...` on failure.
3. Add a reject reason `MCP_AUTH_REJECT_CLAIMS` to the enum in `src/mcp/mcp_stats.h:12–19`, before `MCP_AUTH_REJECT_REASON_COUNT`. Update any stats name table that lists reasons by index.
4. When the helper returns "denied", `mcp_try_pat()` calls `mcp_auth_fail(out, MCP_AUTH_REJECT_CLAIMS)` and returns false. `mcp_auth_fail` cleans the result, so no partial `session` leaks.
5. In `src/mcp/mcp_http.c`, where the bearer check fails (around lines 515–524), handle `MCP_AUTH_REJECT_CLAIMS` before the generic 401: send HTTP 403 with body `{"error":"connection_denied","reason":"session_claims_unavailable"}` and **no** `WWW-Authenticate` header. This is the contract in OAuth S4.2. Keep the existing 503 path for `MCP_AUTH_REJECT_UNAVAILABLE` (PAT database failure).
6. Log one line at `LOG_LEVEL_ALERT` when a PAT is refused for claims: `MCP PAT refused: account_id=%d database=%s reason=session_claims_unavailable`. Never log the token or any part of it.
7. Do not change `mcp_dispatch.c`, `worker_pool.c`, `claim_params.c` or `Gate.lua`.

### 3.5 Error contract

| Condition | HTTP | Body | Header |
| --- | --- | --- | --- |
| PAT invalid, expired or revoked | 401 (unchanged) | `{"error":"unauthorized"}` | `WWW-Authenticate` (unchanged) |
| PAT database unavailable | 503 (unchanged) | `{"error":"Authentication service unavailable"}` | none |
| PAT valid, claims required, `sub` not a positive integer, or claims query failed | 403 (new) | `{"error":"connection_denied","reason":"session_claims_unavailable"}` | none |

If `jwt_session_load` cannot tell a database outage from a bad result (it returns only `JWT_SESSION_FAILED`), use 403 for both. Do not add a new status to the loader in this change.

### 3.6 Data contract seen by Lua after the fix

For a PAT on a connection with `ClaimParams`:

```lua
params._hydrogen = {
  sub       = "account id",   -- unchanged
  auth_kind = "hydrogen_jwt",   -- unchanged in this supplement
  database  = "PAT database", -- unchanged
  session   = { ... },          -- NEW: the #184 object, e.g. { tree_id = 1 }; absent when no session.* path is configured
}
```

amanapada's `Gate.lua` `G.session_claims()` (lines 106–113) reads `hy.sub` and `hy.session.tree_id`, and `G.query()` (lines 119–131) adds `ACCOUNT_ID` and `TREE_ID` only when both are positive. After this fix a researcher PAT gets both, so its `H.altquery_sync` calls satisfy `RequiredAuthParams`. No amanapada Lua change is needed.

For amanapada, #184 (`Get Session Claims`) resolves a researcher account to its `amanapada.researchers.tree_id` (step 2 of that query), after checking a stored active tree. The researcher PAT for account 9101 therefore gets `{"tree_id": 1}`.

### 3.7 Interaction with the OAuth plan

- **A4 / A5 (PAT exemption).** A5 leaves open whether PATs stay exempt from claims. This supplement chooses session claims for PATs and adds no exemption key. If Andrew later wants an exemption, it would be the OAuth plan's `MCP.ExemptPatFromClaims`, which does not exist in the source today.
- **A5 binding pat_ to account and tree.** The binding here is: PAT -> `grant.account_id` -> #184 -> `session`. The tree comes from the account's claims query, never from the request. `MCP.ConnectionPolicyQueryRef` (A5) is not implemented and is not required by this supplement. When it is added, it runs after this binding.
- **A10.2 stateless MCP.** Per-request loading (section 3.3) works with or without `Mcp-Session-Id`. Nothing here stores state per MCP session.
- **S5.3 `auth_kind = "pat"` and `client_id = token_id`.** Not changed here. `access_token_accept()` does not return `token_id`; adding it is OAuth work.

## 4. G2 — Unused Claim Parameters in `conduit/auth_queries`

### 4.1 Current behaviour (verified in code)

**Single `conduit/auth_query`** uses `handle_parameter_processing()` (`src/api/conduit/auth_query/auth_query.c:361`). In `src/api/conduit/helpers/parameter_processing.c:656–660`, unused parameters are a warning only: they are logged and stored in `*message`, and the function returns `MHD_YES`, so the query runs. The claim check runs afterwards (`auth_query.c:377–385`).

**Batch `conduit/auth_queries`** uses `process_query_parameters()` (`src/api/conduit/helpers/query_exec_helpers.c:38–107`) from `execute_single_auth_query()` (`src/api/conduit/auth_queries/auth_queries.c:450`). Inside `process_query_parameters()`:

- Lines 78–84 build an unused warning (`"Unused Parameters: ..."`) and store it in `message`.
- Lines 90–104 call `generate_parameter_messages()`, which adds `"Unused parameters: ..."` again, and join the two with `" | "`. That is why the live message read `"Unused Parameters: ACCOUNT_ID | Unused parameters: ACCOUNT_I"`.
- Line 106 returns `message`, which is non-NULL for a warning.

The caller at `auth_queries.c:451–457` treats **any** non-NULL return as failure: it builds `"Parameter processing failed"` with that message and does not run the item.

The batch claim check runs earlier, at `auth_queries.c:752` (`conduit_reject_claim_batch`), on the request parameters. So the claim was already verified before the unused check failed the item.

The session-claims appendix anticipated this: "Unused parameters are currently only a warning ... enforce the claims on the incoming request before any such parameter could be dropped." That holds for the single path, not for the batch path.

### 4.2 Required behaviour

For `conduit/auth_queries` only:

- A supplied parameter that the SQL does not use must not fail the item, whether it is a claim parameter (`ACCOUNT_ID`, `TREE_ID`) or any other client parameter. Log the same warning the single path logs, and run the item.
- Missing SQL parameters, type errors and conversion failures still fail the item exactly as today.
- Claim mismatches and missing required claim parameters are still refused by the batch claim check before execution, unchanged.
- A database without `ClaimParams` gets the same result: unused parameters become a warning there too, because that is what single `auth_query` does for every database.

### 4.3 Implementation steps

1. In `src/api/conduit/helpers/query_exec_helpers.c`, split `process_query_parameters()` so the caller can tell a warning from an error. Preferred shape: add `process_query_parameters_ex(..., char **warning_out)` that returns NULL on success and an error string on failure, and sets `*warning_out` to the unused warning (or NULL). Keep `process_query_parameters()` as a wrapper with its current behaviour, so `conduit/queries` (`src/api/conduit/queries/queries.c:303`) is unchanged.
2. In `execute_single_auth_query()` (`auth_queries.c:450–457`), call the new function. On error, keep today's failure item. On success with a warning, log `%s: Query %d has unused parameters: %s` at `LOG_LEVEL_ALERT` (same text as `parameter_processing.c:658`), pass the warning string as the `message` argument when building that item's result, exactly as single `auth_query` does (`auth_query.c:454` passes `message` into the result builder; `query_execution.c:252–255` adds `"message": "Unused Parameters: …"` to a success response, and `query_execution.c:276–297` prepends a database error to it on an error response). So a batch item that succeeds with unused parameters returns `success: true`, its rows, and `"message": "Unused Parameters: ACCOUNT_ID"`. Then free it, and continue to queue selection.
3. Do not strip claim parameters from the parameter list. They are harmless when unused, and the claim check has already compared them.
4. Declare the new function in `query_exec_helpers.h` next to line 41.

### 4.4 Out of scope

- `conduit/queries` (public batch) has the same unused-as-failure behaviour. It is not authenticated and amanapada does not depend on it here. Leave it unchanged so public behaviour does not shift.
- `alt_queries` uses `handle_parameter_processing()` (`alt_queries.c:486`), the single-path helper, so it already treats unused parameters as a warning.

### 4.5 Remaining batch use in amanapada today

amanapada v0.21.59 sends reads through single `auth_query`, but `sendWriteWithChangeCheck()` (`src/api.js` around lines 2008–2035) still sends a waiting change check (4648) together with a write through `auth_queries`. If 4648 or that write does not use `:ACCOUNT_ID`, that item fails in the batch; a failed write item falls back to the single path, but a failed check item rejects the change check. G2 fixes this too.

## 5. Blob Auth Phase 5 — Hydrogen-Side Check

Checked in the current source, which includes the uncommitted Blob Auth Phase 3 and 4 work.

| Check | Finding | Needed? |
| --- | --- | --- |
| Blob HTTP endpoints derive the cell from session claims | `src/api/blob/blob_http.c:706–708` (GET, info, probe, usage) and `:801–802` (upload) call `blob_cell_for_database(jwt.claims->database, jwt.claims->session, jwt.claims->user_id, ...)`. `src/blob/blob_cell.c:59–71` returns OFF when `BlobCell` is unset, and `blob_cell_from_session()` (lines 28–56) denies when `session` is not an object or the claim is not a positive integer. `RequiredAuthParams` is not involved; the cell comes straight from the validated JWT `session`. | No change. |
| Lua `H.blob.*` derives the cell from the bound session | `src/scripting/scripting_api_blob.c:285–297` exports the bound scripting session and calls `blob_cell_for_database()` with `view.session` and `view.user_id`. | No change for web JWTs. MCP PAT calls reach Lua blobs with `session = NULL` until G1 is fixed; after G1 they carry the PAT account's session. |
| `BlobCellQuotaQueryRef` call path supplies its parameters | `src/blob/blob_quota.c:476–490` `blob_quota_fetch()` passes `blob_lock_params(cell, ...)`, which sets `CELL_ID` (lines 256–268). It runs through `blob_repo_execute_json()` -> `blob_repo_default_execute()` (`src/blob/blob_repo.c:149–168`, `:509`), an internal executor that does not apply Conduit claim checks. So `RequiredAuthParams` does not block the quota query. | No change. The quota query must use `:CELL_ID` only. |
| Blob endpoints accept `pat_` secrets | `blob_http.c:674` and `:762` use `extract_and_validate_jwt()`. A raw `pat_` is not a JWT, so blob HTTP is JWT-only. | No change. |
| t-amanapada config | `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json` has no `BlobCell` or `BlobCellQuotaQueryRef`, as expected before P5. QueryRefs #185–#191 are not present in `amanapada.queries` (only #183 and #184 exist in 183–192). | P5 work, not this supplement. |

**Conclusion:** apart from G1 and G2, no other Hydrogen-side change is needed for Blob Auth P5. G1 matters to P5 only if MCP tools use `H.blob.*` with a PAT.

## 6. Acceptance Tests

### 6.1 Unit tests (Unity, `tests/test_10_unity.sh`)

G1, in `tests/unity/src/mcp/mcp_auth_test_validate_bearer.c`:

- **1.** PAT accepted, connection without `ClaimParams`: result `user_id == 0`, `session == NULL`, accepted.
- **2.** PAT accepted, `ClaimParams` with `TREE_ID -> session.tree_id`, claims query returns `{"tree_id": 1}`: `user_id` equals the PAT account, `session.tree_id == 1`.
- **3.** PAT accepted, claims query returns `{}`: accepted, `session` is an empty object.
- **4.** PAT accepted, claims query fails: not accepted, reason `MCP_AUTH_REJECT_CLAIMS`.
- **5.** PAT accepted, `sub` not a positive integer: not accepted, reason `MCP_AUTH_REJECT_CLAIMS`.
- **6.** PAT accepted, `ClaimParams` only `ACCOUNT_ID -> user_id`: `user_id` set, `session == NULL`, claims query not called.
- **7.** PAT rejected by `access_token_accept` (0): unchanged 401 behaviour.

G1 dispatch, in `tests/unity/src/mcp/mcp_dispatch_test_submit_protocol.c`:

- **8.** Auth result of kind Hydrogen JWT with `user_id = 9101` and `session = {"tree_id": 1}` binds the job with those values.

G2, in `tests/unity/src/api/conduit/auth_queries/auth_queries_test_execute_single_auth_query.c` and `tests/unity/src/api/conduit/helpers/query_exec_helpers_test_process_query_parameters.c`:

- **9.** Batch item whose SQL uses `:TREE_ID` and `:PERSON_ID`, called with `TREE_ID`, `PERSON_ID` and unused `ACCOUNT_ID`: item succeeds and returns rows.
- **10.** Batch item with an unused non-claim parameter: item succeeds.
- **11.** Batch item missing an SQL parameter: item fails as today.
- **12.** `process_query_parameters()` wrapper keeps its current return for `conduit/queries`.

### 6.2 Integration tests

- **13.** `tests/test_47_mcp.sh`: add a PAT case on a claims-configured test database: `initialize`, then `tools/call` of a tool that runs a query with the required claim parameters; expect success.
- **14.** `tests/test_53_conduit_auth_queries.sh`: add a batch with an unused claim parameter; expect HTTP 200 and successful items. Add a batch where one item supplies a wrong `TREE_ID`; expect the claim refusal unchanged.
- **15.** `tests/test_52_conduit_auth_query.sh`: unchanged results.
- **16.** Full suite `tests/test_00_all.sh`, plus `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_91_cppcheck.sh`, `tests/test_90_markdownlint.sh`.

### 6.3 Live checks on t-amanapada (after Garnet rolls)

Run the MCP checks from the box, where `AMANAPADA_MCP_TOKEN` is set. It is not set on angrin.

- **17.** `initialize` with the PAT: HTTP 200.
- **18.** `tools/call` `Amanapada.search_people` with `{"query":"Simard"}` and the PAT: result without `isError`, rows from tree 1 only.
- **19.** `tools/call` with a revoked or invalid PAT: HTTP 401, unchanged.
- **20.** Batch `auth_queries` with 4601 + 4602, `PERSON_ID` 1062, and the bound `ACCOUNT_ID` and `TREE_ID`, as a tree-1 account: HTTP 200, both items succeed, 4602 returns doc 20013.
- **21.** Batch with a wrong `TREE_ID` from a Family B token: refused by the claim check, unchanged.
- **22.** `npm run test:isolation` in `amanapada/`: 98 passed, 2 failed of 100, the 2 being the expected Blob Auth P5 leaks on Family A doc 5008.

## 7. Rollout and Ordering

1. Hydrogen coding agent implements section 3 and section 4, with the unit and integration tests.
2. Run the full suite. Record the results in this document's working log.
3. Build the Hydrogen binary. Do not change `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json`; no key is added.
4. Ask Garnet to roll `amanapada-hydrogen-web` and `amanapada-hydrogen-mcp`. Garnet reports pod health.
5. Run live checks 17–22.
6. amanapada consumer steps (section 8).
7. Blob Auth P5 entry gate: Phase 4 complete, amanapada session claims enabled, and Andrew approves the maintenance window. Session claims are enabled. Before P5, also confirm checks 18 and 20 pass, so the app and MCP work normally during the window.

## 8. amanapada Consumer Steps After the Fix

1. Re-enable `auth_queries` batching in `amanapada/src/api.js`: restore the read-batching branch in `runAuthQuery()` (the v0.21.59 single-path override and its comment), keeping the `bindAuthParams` binding, the `takeChangeCheckCaller()` fix (`c.token`) and the `sendWriteWithChangeCheck()` binding from v0.21.59. The pre-override code is in `/mnt/extra/backups/amanapada-20261229T2051PCT-triage/api.js.bak` only as a reference; do not copy that file over the current one, because later edits exist.
2. Build, deploy with `./deploy.sh`, confirm `version.json`, bump the version, commit and push.
3. Open a person drawer (for example Crimson, 1062, and Andrew, 1074) and confirm photos load through the batched 4601 + 4602.
4. Retest the MCP PAT `search_people` from the box with `AMANAPADA_MCP_TOKEN`.
5. Run `npm run test:isolation`.
6. Then P5, in Andrew's maintenance window.

## 9. Open Questions for Andrew

1. **Decided (Andrew, 2026-12-29 22:19 PCT):** a PAT refused for session claims returns HTTP 403 `{"error":"connection_denied","reason":"session_claims_unavailable"}`, matching OAuth S4.2. Do not use 401.
2. **Decided (Andrew, 2026-12-29 22:19 PCT):** PAT `auth_kind` stays `"hydrogen_jwt"` in this supplement. Changing it to `"pat"` belongs to the OAuth 2.1 work.

## 10. Close-out

**Accomplished.** `mcp_pat_bind_claims` runs after a PAT is accepted. A positive decimal `sub` becomes `user_id`. A `session.` claim path loads `jwt_session_load` on that request. `JWT_SESSION_FAILED` is HTTP 403 `{"error":"connection_denied","reason":"session_claims_unavailable"}` with no `WWW-Authenticate`, logged before `mcp_auth_fail`. `auth_kind` stays `hydrogen_jwt`. `process_query_parameters_ex` returns unused parameters as a warning. `conduit/auth_queries` keeps the item successful and logs the numbered warning. `process_query_parameters` still fails `conduit/queries` on unused parameters.

**Lessons learned.** The trial build rejects a new `static` function, so the helper is a normal function with a prototype in `mcp_auth.h`. `mcp_auth_set_pat_accept_hook` is on `tests/.deadcode-baseline.txt`. The dead-code count stayed 359. A missing SQL parameter comes back as the bare name, such as `TREE_ID`, not a sentence that contains `Missing`. The auth-queries Unity test sets the mocked `gettimeofday` to the current time. Otherwise the pending wait expires at the epoch. Do not add `ClaimParams` to Test 47 or Test 53. QueryRef 184 returns `{}`, so a wrong `TREE_ID` on those configs is not a claim refusal. Coverage objects depend on the `.c` file only. Inserting `auth_rejected_claims` into `SystemMetrics` left `status.o` on the old size until the stale objects and `build/.last_build_timestamp` were removed. Test 01 skips the rebuild when the three executables exist and that stamp is newer than the sources.

**Handoff.** Live checks 17–22 need `AMANAPADA_MCP_TOKEN` after Garnet rolls the binary. Do not edit `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json` for this supplement. Section 8 restores `auth_queries` batching in `amanapada/src/api.js` from the current file. The backup `/mnt/extra/backups/amanapada-20261229T2051PCT-triage/api.js.bak` is a reference only. `payloads/swagger.json` still has no `claims` counter. Test 01 skipped payload generation because the archive already existed. `mcp_dispatch.c`, `worker_pool.c`, `claim_params.c`, and Gate.lua were not changed.

## 11. Working Log

### 2026-12-29 — Supplement written

Written by Amaranth from the Hydrogen source and the live findings of the session-claims rollout. No Hydrogen code changed.

### 2026-12-30 — Hydrogen changes closed

G1 and G2 are in source. Unity in suite `20261230_001321_346757160_3876132`: `mcp_auth_test_validate_bearer` 47/47, `mcp_dispatch_test_submit_protocol` 18/18, `mcp_stats_test_collect_metrics` 7/7, `query_exec_helpers_test_process_query_parameters` 15/15, `auth_queries_test_execute_single_auth_query` 8/8, `mcp_http_test_handle_request` 23/23. Test 10 is 13,541/13,541. Test 11 is 5/5. Test 21 is 11/11. Test 23 is 23/23. Test 26 is 40/40. Test 47 is 22/22 and was not given a PAT query. Test 52 is 70/70 and was not changed. Test 53 is 96/96 and covers an unused `ACCOUNT_ID` on query 30. Test 91 is 1/1. The suite total is 8,637 pass and 1 fail. Andrew cleared the Test 90 failure. The 00:48:35 re-run is 2/2. No pod was rolled. Checks 17–22 and section 8 remain with Andrew.
