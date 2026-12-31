<!-- markdownlint-disable MD024 -->

# OAuth 2.1 for Hydrogen MCP (RFC 9728 + Keycloak)

**Complete (Hydrogen) — 2026 Dec 30 PCT. Remaining consumer and operator items moved to amanapada/docs/FOLLOWUPS-HYDROGEN-PLANS.md in 500Foods/Andrew-Ancestry.**

**Date:** 2026-12-27 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Complete
**Target:** Hydrogen MCP server (`/mcp`), Keycloak (`500Passwords`), and tenant apps such as `amanapada`.
**Related:** [`AUTH_FINALE.md`](/docs/H/plans/AUTH_FINALE.md)
**Additions:** 2026-12-29 (PCT), Amaranth. See [Additions (2026-12-29, Amaranth)](#additions-2026-12-29-amaranth). Related since then: [`SESSION_CLAIMS_COMPLETE.md`](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md), [`BLOB_AUTH_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md), [`SESSION_CLAIMS_SUPPLEMENT_COMPLETE.md`](/docs/H/plans/complete/SESSION_CLAIMS_SUPPLEMENT_COMPLETE.md).
**Revised:** 2026-12-30 (PCT), Amaranth. See [Revisions (2026-12-30, Amaranth)](#revisions-2026-12-30-amaranth).

## Goal

Enable true one-click **"Connect to MCP"** (e.g. Grok Bot, Cursor, Claude Desktop) against any Hydrogen-hosted MCP endpoint such as `https://www.500nodes.com/amanapada/mcp` using the **MCP 2025-06-18 Authorization specification** (OAuth 2.1 + PKCE + RFC 9728 Protected Resource Metadata), backed by the existing Keycloak realm — while keeping existing `pat_` personal access tokens working unchanged for automated bots and scripts.

## Why This Is Small

Hydrogen already validates Keycloak JWTs for Conduit (`auth_query`) and Keycloak already acts as a full OAuth 2.0 / OIDC authorization server with PKCE (`S256`). We are **not** building an OAuth server in Hydrogen — only adding the MCP discovery glue, Keycloak client registration policy, and dual-mode token dispatch in Hydrogen's MCP `Gate`.

> **Note (2026-12-29, Amaranth).** Much of the discovery glue already exists in Hydrogen (see the checks at the start of the additions). The additions widen the scope beyond MCP glue: server-side IdP tokens, a post-login hook, back-channel logout, and session-claims alignment for MCP.

## Phases

| Phase | Scope | Effort |
| --- | --- | --- |
| 1 | Hydrogen Protected Resource Metadata endpoint (`/.well-known/oauth-protected-resource`) & `401` `WWW-Authenticate` header | Easy |
| 2 | Keycloak realm configuration (`amanapada:mcp` scope/audience mapper + constrained Dynamic Client Registration policy, plus Client ID Metadata Documents) | Easy |
| 3 | Hydrogen MCP `Gate` dual-mode auth (`pat_*` tokens + Keycloak JWT verification & Lua claim handoff) | Medium |
| 4 | Tenant Lua `Gate` integration (map verified JWT user to `account_id`, `tree_id`, and role; `403` on insufficient role) | Easy |
| 5 | End-to-end verification (curl, Grok Bot / Cursor one-click sign-in, `pat_` regression check) | Easy |

> **Note (2026-12-29, Amaranth).** Suggested ordering including the additions is in [A8](#a8-suggested-ordering).

---

## Phase 1 — Hydrogen Discovery Metadata & `401` Trigger

### 1.1 Protected Resource Metadata (RFC 9728)

Serve a public, unauthenticated JSON endpoint (configurable per Hydrogen instance / MCP mount):

- **Path:** `GET <app_prefix>/.well-known/oauth-protected-resource` (for `amanapada`: `GET /amanapada/.well-known/oauth-protected-resource`)
- **Optional alias:** `GET /.well-known/oauth-protected-resource<mcp_path>` (per RFC 9728 path-insertion rule) if the host root is routed to Hydrogen.
  > **Note (2026-12-29, Amaranth).** Live check: the host-root path `/.well-known/oauth-protected-resource/amanapada/mcp` answers `302` to the `oauth2-proxy` sign-in (festival realm), and `/amanapada/.well-known/oauth-protected-resource` returns `{"error":"not found"}` from the static web root.
  > **Note (2026-12-30, Amaranth).** Re-checked live: `/amanapada/.well-known/oauth-protected-resource` now returns `200` with PRM from Hydrogen, but `authorization_servers` is `[]` because `MCP.AcceptOidcRp` is `false`. The host-root paths still answer `302` to `oauth2-proxy`. See [R2](#r2-blockers-to-zero-touch-onboarding-today). Whichever path is chosen must be routed to Hydrogen without `oauth2-proxy`.
- **Headers:** `Content-Type: application/json`, `Cache-Control: public, max-age=300` (no auth required).
- **Body:**

```json
{
  "resource": "https://www.500nodes.com/amanapada/mcp",
  "authorization_servers": [
    "https://<keycloak-host>/realms/<realm>"
  ],
  "bearer_methods_supported": ["header"],
  "scopes_supported": [
    "openid",
    "profile",
    "email",
    "amanapada:mcp"
  ]
}
```

### 1.2 `WWW-Authenticate` Header on `401`

When an MCP request to `<mcp_path>` (`POST` or `GET`) arrives with **no** `Authorization` header, or with an **invalid/expired** Bearer token:

- Return **`HTTP 401 Unauthorized`** (not `403` or `400`).
- Include header:

```http
WWW-Authenticate: Bearer resource_metadata="https://www.500nodes.com/amanapada/.well-known/oauth-protected-resource"
```

This header is the exact trigger defined by MCP 2025-06-18 that causes MCP clients (Grok Bot, Cursor, Claude) to automatically discover Keycloak, register/identify themselves, and open the user's browser to sign in.

> **Note (2026-12-29, Amaranth).** Hydrogen already sends this header, but live it names `https://www.500nodes.com/.well-known/oauth-protected-resource/mcp` (the MCP listener's own `Path`, `/mcp`, not the public `/amanapada/mcp`), and that URL is behind `oauth2-proxy`. The metadata URL must be configurable to the public URL.

### 1.3 Traefik Ingress Check

Ensure the app's `IngressRoute` routes `<app_prefix>/.well-known/oauth-protected-resource` directly to Hydrogen **without** `oauth2-proxy` middleware (matching `/amanapada/mcp`).

### 1.4 Hydrogen Config Schema (Proposed)

Add an optional `OAuth` block under the MCP config section in `hydrogen-<app>.json`:

```json
"OAuth": {
  "Enabled": true,
  "Resource": "https://www.500nodes.com/amanapada/mcp",
  "MetadataPath": "/amanapada/.well-known/oauth-protected-resource",
  "AuthorizationServers": [
    "https://<keycloak-host>/realms/<realm>"
  ],
  "ExpectedAudience": "https://www.500nodes.com/amanapada/mcp",
  "ScopesSupported": ["openid", "profile", "email", "amanapada:mcp"],
  "JwksUrl": "https://<keycloak-host>/realms/<realm>/protocol/openid-connect/certs",
  "Issuer": "https://<keycloak-host>/realms/<realm>"
}
```

When `OAuth.Enabled` is `false` or omitted, Hydrogen keeps its current behavior untouched.

> **Note (2026-12-29, Amaranth).** MCP already has `Resource`, `AcceptOidcRp`, `AcceptOidcIdP`, `AcceptHydrogenJWT` and `RequiredScopes`. Prefer extending those keys over a second, overlapping `OAuth` block, so one setting has one meaning.

---

## Phase 2 — Keycloak Configuration (`500Passwords`)

1. **Verify OAuth 2.1 / PKCE discovery:** Confirm `GET https://<keycloak-host>/realms/<realm>/.well-known/openid-configuration` (and `/.well-known/oauth-authorization-server`) advertises `code_challenge_methods_supported` including `"S256"`.
   > **Note (2026-12-29, Amaranth).** The `amanapada` realm advertises both `plain` and `S256`. Require `S256` and refuse `plain`.
2. **Create scoped audience (`amanapada:mcp`):**
   - Add an optional client scope named `amanapada:mcp`.
   - Attach an **Audience Protocol Mapper** (`oidc-audience-mapper`) adding `https://www.500nodes.com/amanapada/mcp` to the access token's `aud` claim.
   - This prevents tokens issued for unrelated web apps from being replayed against `/amanapada/mcp`.
3. **Dynamic Client Registration (RFC 7591):**
   - Enable anonymous client registration on the realm, locked down with a **Client Registration Policy**:
     - Public clients only (`token_endpoint_auth_method: "none"`).
     - PKCE `S256` mandatory (`pkce.code.challenge.method: S256`).
     - Allowed grant types: `authorization_code` and `refresh_token` only (no implicit, no password, no client_credentials).
     - Allowed redirect URIs: HTTPS URLs plus `http://localhost:*` / `http://127.0.0.1:*` (required by desktop MCP clients).
     - Allowed scopes restricted to `openid`, `profile`, `email`, and `amanapada:mcp`.
     - Rate-limit registration endpoint via Traefik/Keycloak to prevent client-table spam.
   - *(Optional future enhancement)* If Keycloak version supports Client ID Metadata Documents (CIMD), allow HTTPS client_id metadata documents to reduce dynamic client rows.
   > **Note (2026-12-30 decisions, Amaranth).** Decided: support both. Keep constrained DCR enabled and add CIMD alongside it (Keycloak 26.8.2 contains CIMD; Garnet is being asked to enable it, in progress). See [D2](#d2-client-registration-cimd-and-dcr-both-in-keycloak).

---

## Phase 3 — Hydrogen MCP `Gate` Dual-Mode Auth

Keep existing `pat_` tokens 100% intact and add JWT verification for non-`pat_` Bearer tokens:

1. **Dispatch by token prefix:**
   - If `Authorization: Bearer <token>` starts with `pat_` → route through the existing `Gate` PAT path unchanged.

  > **Note (2026-12-29, Amaranth).** This dispatch already exists (`mcp_try_pat`). But `mcp_try_pat` sets `user_id = 0` and no `session`, while the job is still bound as a Hydrogen JWT, so once `ClaimParams` is configured for the database, PAT tool queries would fail the claim check unless PATs are handled deliberately. See [A4](#a4-session-claims-across-every-token-path) and [A5](#a5-mcp-oauth-clients-scoped-bound-tokens).
  > **Note (2026-12-30, Amaranth).** Done by the session claims supplement (`3f45d9e5d`): `mcp_pat_bind_claims()` sets `user_id` from `sub` and loads #184 when `ClaimParams` is set, and refuses with `403 session_claims_unavailable`. Still open for PATs: surfacing `token_id`, `auth_kind = "pat"`, and the connection policy.

- Otherwise, if `OAuth.Enabled == true` → treat `<token>` as a Keycloak OAuth 2.1 JWT.

1. **JWT verification in Hydrogen C core** (reusing existing OIDC/JWKS verifier):
   - Verify signature against cached `JwksUrl` (refresh JWKS on unknown `kid`, rate-limited).
   - Verify `iss == OAuth.Issuer`.
   - Verify `exp` (not expired, small clock skew tolerance) and `nbf` if present.
   - Verify `aud` contains `OAuth.ExpectedAudience` (or matches `OAuth.Resource`).
   - On failure → return **`HTTP 401`** with `WWW-Authenticate: Bearer resource_metadata="..."`.
2. **Pass verified claims to Lua `Gate`:**
   - Expose a read-only `oauth` table (or `ctx.oauth`) to the Lua `Gate` script with verified claims:
     - `sub` (string)
     - `email` (string)
     - `preferred_username` (string)
     - `name` (string)
     - `scope` (string)
     - `auth_mode = "oauth"` (vs `"pat"`)
   > **Note (2026-12-29, Amaranth).** MCP already injects `params._hydrogen` with `sub`, `iss`, `roles`, `scopes`, `database`, `session` and `auth_kind`. Extend that object rather than adding a second claims table.
3. **Status code distinction:**
   - **`401` + `WWW-Authenticate`:** Missing, malformed, invalid-signature, wrong-audience, or expired token → triggers client re-auth/refresh.
   - **`403 Forbidden`:** Valid token, but Lua `Gate` denied access (user not in any family tree, insufficient role for the tool, or missing scope) → client surfaces permission error without looping login.

---

## Phase 4 — Tenant Lua `Gate` Integration (`amanapada`)

In `amanapada/mcp/lua/gate.lua` (when `auth_mode == "oauth"`):

1. Look up the authenticated human user by verified `email` / `sub` in `amanapada.accounts` + `amanapada.tree_members`.
2. Resolve their active `tree_id` and role (`casual`, `contributor`, `curator`):
   - **Casual:** read-only tools only (respecting living-person privacy rules).
   - **Contributor:** read + submit AI Claims / add stories/photos per role gates.
   - **Curator:** full tree management tools (matching existing Curator permissions).
3. If the user belongs to multiple trees, default to their primary tree (or allow an optional `tree_id` tool argument validated against `amanapada.tree_members`).
   > **Note (2026-12-29, Amaranth).** Once `RequiredAuthParams` includes `TREE_ID`, a tool argument that differs from `session.tree_id` is refused as a mismatch. Bind the MCP token to the account's active tree instead. See [A5](#a5-mcp-oauth-clients-scoped-bound-tokens).
4. Audit every write in `amanapada.actions` with the real human `account_id` as `actor_id` and `auth_mode = "oauth"` in metadata.

---

## Phase 5 — Verification Checklist

1. **Unauthenticated trigger:**
   - `curl -i -X POST https://www.500nodes.com/amanapada/mcp` returns `HTTP/2 401` with `WWW-Authenticate: Bearer resource_metadata="https://www.500nodes.com/amanapada/.well-known/oauth-protected-resource"`.
2. **Metadata discovery:**
   - `curl -sS https://www.500nodes.com/amanapada/.well-known/oauth-protected-resource` returns `HTTP/2 200` and valid JSON pointing to the Keycloak realm.
3. **Token rejection:**
   - Expired JWT or JWT with wrong `aud` returns `401` + `WWW-Authenticate`.
   - Valid JWT for a user without tree membership or tool permission returns `403`.
4. **End-to-end one-click client test:**
   - Add `https://www.500nodes.com/amanapada/mcp` in Grok Bot / Cursor without pasting a token → browser opens Keycloak login → user signs in → 27 `amanapada` tools load and execute scoped to the user's `tree_id` and role.
5. **PAT regression:**
   - Existing `pat_` token (e.g. `AMANAPADA_MCP_TOKEN`) continues to pass all checks in `amanapada/mcp/verify-mcp-live.mjs` (`44/44`).

---

## Additions (2026-12-29, Amaranth)

Added at Andrew's request on 2026-12-29, before the OAuth work starts, so that the OAuth work also covers what amanapada needs from Hydrogen. Nothing above was removed. Where an addition changes an item above, a short **Note (2026-12-29, Amaranth)** sits under that item.

**Hard rule for every addition.** Hydrogen must not break other deployments. Every feature here is project-agnostic and database-agnostic, is off unless configured, and adds no application concepts (trees, families, plans, billing) to Hydrogen. amanapada appears only as an example of how a project would configure a generic hook.

**Checked on disk and live, 2026-12-29 (read-only):**

- MCP already serves RFC 9728 Protected Resource Metadata and already answers `401` with `WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="..."` (`src/mcp/mcp_prm.c`, `src/mcp/mcp_auth.c`). It already accepts `pat_` tokens (`mcp_try_pat`) and, when `MCP.AcceptOidcRp` is `true`, Keycloak RS256 tokens. See the notes under Phase 1 and Phase 3.
- Live: an unauthenticated `POST https://www.500nodes.com/amanapada/mcp` returns `401` with `resource_metadata="https://www.500nodes.com/.well-known/oauth-protected-resource/mcp"`. That URL, and the RFC 9728 path for this resource (`/.well-known/oauth-protected-resource/amanapada/mcp`), both answer `302` to the `oauth2-proxy` sign-in for the `festival` realm. `GET /amanapada/.well-known/oauth-protected-resource` returns `200` with `{"error":"not found"}` from the static web root. So today no MCP client can fetch the metadata.
- The OIDC RP callback keeps the validated `id_token` (copied into the Hydrogen JWT for logout) and frees the token response, which scrubs `access_token`. `oidc_rp_token.h` says the `refresh_token` is intentionally not surfaced ("the plan's non-goal #4").
- `POST /api/auth/oidc/end-session` deletes the Hydrogen JWT and returns the IdP logout URL with `id_token_hint`, `post_logout_redirect_uri` (the origin of the provider `RedirectUri`) and `client_id`.
- The OIDC RP linker has four strategies: `match_email_then_provision` (default), `match_sub_only`, `match_email_only`, `provision_only`. It already checks `email_verified` when `RequireEmailVerified` is set. The live amanapada provider uses `match_email_only` with `RequireEmailVerified: true`, so a new Keycloak user with no matching amanapada account gets `no_account` today.
- Session claims (#184) are minted by `generate_jwt_with_oidc()` and re-run by renewal. #184 receives only `ACCOUNTID`.
- MCP binds a Lua job to a session only when `auth->kind == MCP_AUTH_KIND_HYDROGEN_JWT` and the database is set (`mcp_dispatch.c`). `mcp_try_pat` sets `user_id = 0` and leaves `session` NULL, although `access_token_accept()` returns the PAT's account id as `sub`. A bound job whose claims do not satisfy `ClaimParams` is refused.
- The Keycloak `amanapada` realm discovery document advertises `code_challenge_methods_supported` `plain` and `S256`, the `implicit` and `password` grants, `registration_endpoint`, `revocation_endpoint`, `introspection_endpoint`, and `backchannel_logout_supported: true`.

### A1. Server-side IdP tokens and an IdP account proxy

**Need.** amanapada's Security section wants to show whether the signed-in person has an authenticator app, passkeys or recovery codes. Keycloak exposes that at `GET /realms/<realm>/account/credentials`, but only to a Keycloak access token for that user. Hydrogen drops that token today.

**Design (generic).** Optional per-provider block under `OIDC_RP.Providers[]`:

```json
"IdpTokens": {
  "Store": true,
  "EncryptionKey": "${env.HYDROGEN_IDP_TOKEN_KEY}",
  "RefreshSkewSeconds": 30
},
"AccountProxy": {
  "Enabled": true,
  "Path": "/api/auth/oidc/account",
  "AllowedPaths": [
    { "Method": "GET", "Path": "/realms/<realm>/account/credentials" }
  ],
  "MaxResponseBytes": 65536,
  "TimeoutSeconds": 5
}
```

- **Store.** When `IdpTokens.Store` is `true`, the callback keeps the IdP `access_token`, `refresh_token` (when issued) and their expiries, encrypted with AES-256-GCM (the primitive already used by `src/blob/blob_crypto.c`) under the configured key. They are stored in a new table in the provider's database, keyed by the Hydrogen JWT hash, with `account_id`, provider name, and the IdP `sid` when the `id_token` has one. Storage in the database, not in memory, because web deployments run several replicas. The tokens are never put in the Hydrogen JWT, the handoff response, logs, or any response body.
- **Refresh.** Before an upstream call, if the stored access token is within `RefreshSkewSeconds` of expiry, refresh it at the provider's token endpoint with the stored refresh token. If Keycloak rotates refresh tokens, store the new one. If the refresh fails (`invalid_grant`), delete the stored row and answer `409` with `{"error":"idp_session_expired"}` so the app can ask the person to sign in again.
- **Proxy endpoint.** `POST <AccountProxy.Path>` with the caller's Hydrogen JWT and a JSON body `{ "method": "GET", "path": "..." }`. Hydrogen forwards to the provider's issuer origin with `Authorization: Bearer <stored IdP access token>` only when the method and path match an `AllowedPaths` entry exactly (no `..`, no scheme, no host, query string only if the entry allows it). Anything else is `403`. The upstream status and body are returned, capped at `MaxResponseBytes`. Only `GET` in v1 unless an entry names another method.
- **Lua helper.** The same check exposed as `H.idp.request(method, path)` for scripts that run inside a bound session (script endpoint or MCP). It uses the bound session's stored tokens and never accepts a token or account id from Lua.
- **Cleanup.** `auth/logout`, `oidc/end-session`, renewal (move the row to the new JWT hash), #019 and #020 deletion, and expiry all delete or move the stored IdP tokens. Deleting them should also revoke the IdP refresh token at the provider's revocation endpoint when one is advertised (best effort).
- **Off by default.** Without `IdpTokens.Store`, the callback behaves exactly as today.

**Scope note.** The Keycloak access token must carry the audience or role the Account REST API requires. Check this on the realm before building the UI on it. If the stored token lacks it, the proxy returns Keycloak's `401`/`403` unchanged.

### A2. Post-login hook

**Need.** Andrew decided on 2026-12-29 that every new email-verified account gets its own Free tree on first sign-in. amanapada is building that in Lua/Conduit. A generic hook lets any project do this kind of provisioning inside Hydrogen's login, without app-side calls after the fact.

**Design (generic).** Optional per-provider block under `OIDC_RP.Providers[]`:

```json
"PostLoginHook": {
  "QueryRef": 0,
  "Script": "",
  "RequireEmailVerified": true,
  "OnFailure": "deny"
}
```

- Runs after `oidc_rp_link_resolve()` succeeds and **before** `generate_jwt_with_oidc()`, so that session claims (#184), which are computed at mint time, already see whatever the hook created.
- Exactly one of `QueryRef` or `Script` (a Lua `Group.Name`). Neither set means the hook is off.
- Inputs, all from the validated `id_token` or the resolved account: `ACCOUNTID`, provider name, `iss`, `sub`, `email`, `email_verified`, `preferred_username`, `name`, and `linked_now` / `provisioned_now` (whether this sign-in linked or created the account). A QueryRef receives them as typed parameters; a script receives them in a read-only table.
- **Verified gate.** When `RequireEmailVerified` is `true` (default), the hook is skipped unless `email_verified` is `true`.
- **Idempotent.** The hook runs on every successful sign-in, not only the first, so the project's query or script must be safe to repeat (for example, create the tenant only when the account has none). Hydrogen does not track "first" itself.
- **Failure.** `OnFailure: "deny"` (default) refuses the sign-in with a redirect error and mints no token. `"continue"` logs at `LOG_LEVEL_ERROR` and signs in anyway.
- The hook runs in the provider's `OIDC_RP.Database`.

**amanapada prerequisite (configuration, not Hydrogen).** The live provider uses `match_email_only`, which never creates an account, so a newly registered Keycloak user never reaches a hook. For every new verified account to get a tree, amanapada would switch to `match_email_then_provision` with `ProvisionDefaults.Enabled: true`, keeping `RequireEmailVerified: true`. That is an amanapada config decision for Andrew.

### A3. Logout: back-channel logout and all sessions

RP-initiated logout is done app-side (end-session, `id_token_hint`, `post_logout_redirect_uri`). What remains is the case where the Keycloak session ends somewhere else: another app, the Keycloak account console, an administrator, or session expiry.

- **Back-channel logout (OIDC Back-Channel Logout 1.0).** Optional per provider: `"BackchannelLogout": { "Enabled": true, "Path": "/api/auth/oidc/backchannel-logout" }`. Keycloak posts a signed `logout_token`. Hydrogen validates its signature against the provider JWKS, `iss`, `aud` (this client), `iat`, the `events` claim, and the absence of `nonce`, and rejects a replayed `jti` within its lifetime. It then deletes the matching Hydrogen JWTs from storage (#019 for sessions matched by `sid`, #020 for the account when the token carries only `sub`), together with their stored IdP tokens (A1). This needs the `sid` stored at login, which A1 stores; without `IdpTokens.Store`, store `sid` alone when this feature is on.
- Ingress must route the back-channel path to Hydrogen without `oauth2-proxy`, and Keycloak must be able to reach it.
- **All sessions.** #020 already ends every stored Hydrogen JWT of one account. An app that wants "sign out everywhere" calls it from its own SQL, as the session-claims plan describes. Optionally, also call the provider's logout for that user if a stored refresh token exists. No new admin endpoint.

### A4. Session claims across every token path

Session claims are implemented ([SESSION_CLAIMS_COMPLETE.md](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md)). The OAuth work must not open a path around them.

| Token path | Session claims today | Required after this plan |
| --- | --- | --- |
| Password login, OIDC RP callback, PAT grant, renewal | Minted / re-run when `ClaimParams` is set | Unchanged. The post-login hook (A2) runs before minting. |
| MCP with a Hydrogen JWT | Bound; Lua queries enforce `ClaimParams` | Unchanged. |
| MCP with a `pat_` token | Done 2026-12-30 (supplement G1, `3f45d9e5d`): `user_id` from `sub`, #184 session loaded; was `user_id = 0`, `session` NULL | With `ClaimParams` configured, these calls would fail the claim check (claim `0` is the security error). Either keep PATs exempt by explicit configuration, or give them the PAT's account id and run #184 for it. See A5. |
| MCP with a Keycloak token (`AcceptOidcRp`) | Not bound to a session | Must be mapped to a Hydrogen account and given session claims before any tool query runs (A5). |
| Blob API | Cell from the validated `session` | Unchanged (A6). |

Renewal re-runs #184, which is how a tree switch takes effect: the app stores the new active tree, then renews. Nothing in the OAuth flows should copy an old `session` object forward.

### A5. MCP OAuth clients: scoped, bound tokens

Bring-your-own AI agents will connect to `/amanapada/mcp`. Today they use `pat_` tokens.

- **Map to an account.** After Hydrogen verifies a Keycloak token for MCP (Phase 3), a configured `MCP.OAuth.AccountQueryRef` maps the verified `iss` + `sub` (or verified email) to a Hydrogen `account_id` in `MCP.Database`. No match means `403`. Hydrogen then runs #184 for that account when `ClaimParams` is set, and binds the Lua job with that `user_id` and `session`, exactly as for a Hydrogen JWT. The tenant `Gate` then sees the same claims as the web app, and `RequiredAuthParams` applies.
- **Tree choice.** Phase 4 lets a tool take an optional `tree_id` argument. Under `RequiredAuthParams`, a `TREE_ID` that differs from `session.tree_id` is refused. Keep the token bound to one tree (the account's active tree), and change trees by changing the stored active tree, not by a tool argument.
- **Audience.** Require `aud` to contain `MCP.Resource`, so a token issued for the web client cannot be replayed at MCP.
- **Connections, expiry and limits by configuration.** Add an optional `MCP.ConnectionPolicyQueryRef`. Before accepting a `pat_` or OAuth MCP request, Hydrogen calls it with the account id, the token kind, and the PAT id or OAuth client id. The query returns whether the connection is allowed, and Hydrogen refuses with `403` otherwise. Expiry, per-account connection limits and plan rules (for amanapada, decided 2026-12-30: Free gets 1 permanent MCP connection, the Family Intro Package gets 2, and each $10 agent add-on adds 1; counted per account; see [D1](#d1-pricing-permanent-connections-no-trial) and [D3](#d3-connections-per-account-q5-and-migration-020)) live in that query, not in Hydrogen. Revoking a connection is the project deleting or disabling its row; PATs are already revoked through `auth/tokens/revoke`.
- **PAT exemption.** Decide whether PATs stay exempt from claims or receive session claims (A4). Research PATs in amanapada derive their tree from `amanapada.researchers`, which the policy query can express.

### A6. Blob Auth alignment

Blob Auth ([BLOB_AUTH_PLAN_COMPLETE.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md), closed 2026-12-30) authorizes by the cell in the validated `session` claim, and signs the database and cell into the upload `Blob-Token` when `BlobCell` is set. There is no separate blob access token. The OAuth work keeps it that way:

- MCP tools that read or write blobs through `H.blob` run in the bound session from A5, so they get the same cell as the web app.
- A Keycloak token or PAT that is not bound to a session must fail closed on a cell-enabled database, as Blob Auth already requires for scripts without a session.
- Back-channel logout and #020 revoke the Hydrogen JWTs that blob requests use, so blob access ends with the session.

### A7. OAuth 2.1 hygiene

Most of this is Keycloak realm configuration; Hydrogen only verifies.

- **PKCE.** `S256` required for every client that uses the authorization code flow. Keycloak also advertises `plain`; do not allow `plain` in the registration policy or client settings. Hydrogen's own OIDC RP already uses `S256`.
- **No implicit grant, no password grant.** Both are advertised by the realm. Disable them on the MCP clients and, if nothing uses them, on the realm's clients generally.
- **Redirect URIs.** Exact matching. Allow `http://localhost` / `http://127.0.0.1` with any port only for native MCP clients, as Phase 2 says.
- **Refresh tokens.** Rotation with reuse detection (Keycloak: revoke refresh token, refresh token max reuse 0). Short access-token lifetime (for example 5 minutes) for MCP clients.
- **Sender-constraining.** DPoP is optional; Keycloak advertises DPoP algorithms. Not needed for v1.
- **Metadata.** RFC 9728 from Hydrogen (Phase 1). RFC 8414 / OIDC discovery comes from Keycloak.
- **Dynamic client registration.** Constrained policy as in Phase 2, plus a limit on the number of registered clients and periodic cleanup of unused dynamically registered clients.
- **Note (2026-12-30 decisions, Amaranth).** CIMD is enabled alongside DCR; see D2.
- **Consent.** Show a consent screen for dynamically registered and CIMD MCP clients, naming the client and the requested scopes.
- **Revocation and introspection.** Keycloak provides RFC 7009 revocation and introspection. Hydrogen verifies MCP JWTs locally by signature, so a revoked Keycloak token stays usable until it expires; short lifetimes bound that. Opaque tokens are out of scope.
- **Rate limits.** Traefik rate limits on the registration endpoint, the token endpoint, the metadata endpoint, the account proxy (A1) and the back-channel logout path (A3).

### A8. Suggested ordering

Extends the phase table above; Phases 1–5 stay as written, with the notes under them.

| Step | Scope | Depends on |
| --- | --- | --- |
| 0 | A10 multi-pod readiness: shared OIDC RP stores, stateless MCP sessions | — |
| 1 | Phase 1, corrected for the live routing (see note under 1.1) | — |
| 2 | Phase 2 Keycloak configuration, plus A7 hygiene | — |
| 3 | A2 post-login hook | — |
| 4 | A1 server-side IdP tokens and account proxy | — |
| 5 | Phase 3 and A5: MCP OAuth mapped to an account with session claims; PAT decision; connection policy query; D6 anti-sharing | Session claims (done); amanapada session-claims adoption |
| 6 | Phase 4 tenant `Gate` | Step 5 |
| 7 | A3 back-channel logout | A1 (stored `sid`) |
| 8 | Phase 5 verification, extended with checks for A1–A6 | All |

Blob Auth is in progress separately; A6 only requires that it finish before MCP OAuth tools touch blobs on a cell-enabled database.

### A9. Questions for Andrew

1. amanapada's OIDC provider uses `match_email_only`, so new Keycloak users get no Hydrogen account. Switch it to `match_email_then_provision` with provisioning enabled, so the post-login hook can create the Free tree?
2. Should MCP `pat_` tokens stay exempt from session claims, or should they get the PAT's account and session claims like every other token?
3. Where should the public metadata live: under the app prefix (`/amanapada/.well-known/oauth-protected-resource`, served by Hydrogen), or at the host root path that `WWW-Authenticate` names today? Either way, `oauth2-proxy` must not sit in front of it.
4. Is a stored, encrypted Keycloak refresh token acceptable on the server? Without it, the account proxy works only while the original Keycloak access token is valid (minutes).

#### Answers (Andrew, 2026-12-29 18:53 PCT)

1. Yes. amanapada switches to `match_email_then_provision` with email verification required, so every new verified account gets its own Free tree. This is being applied as amanapada config now.
2. Bind `pat_` tokens to their owner's account and tree, carrying session claims like every other token, rather than keeping them exempt. Design goal: MCP stays **stateless**. Every request carries a token that names its account and tree, so any pod can serve it, with no `Mcp-Session-Id` or per-connection memory. Only the shared database checks revocation.
3. Use `.well-known`. Serve RFC 9728 Protected Resource Metadata at the spec's location, `https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp`, and point `WWW-Authenticate: resource_metadata` there. Route that exact path to Hydrogen ahead of `oauth2-proxy` (a Traefik rule). The metadata names the resource, the authorization server (Keycloak realm), the supported scopes and the bearer methods; clients then read Keycloak's own `/.well-known/openid-configuration`.
4. OK to store the encrypted Keycloak refresh token, in the database and never in pod memory. The key lives in the deployment secret shared by all pods, so the token works on any replica. Because Keycloak rotates refresh tokens, a refresh must first claim the row (a serializable transaction or a compare-and-swap on a token version). A pod that loses the race rereads the new token instead of reusing the old one, which would trip reuse detection and end the session.

### A10. Multi-pod readiness (added 2026-12-29 19:05 PCT, Amaranth)

Goal: N identical Hydrogen pods (amanapada target: 5), each serving web and MCP, with no request needing to land on any particular pod. Today amanapada runs 3 web pods plus 1 MCP pod, and in-memory state already causes real failures. This section should land **before** the OAuth work scales out, and ideally first in A8's ordering.

**Observed failure (2026-12-29).** "Your sign-in handoff expired or was already used." In VictoriaLogs, the OIDC callback returned 302 from one web pod, and the browser's single handoff redeem about one second later hit another pod, which returned `401 handoff_invalid (unknown/expired/replay)`. Every redeem that reached the callback's pod succeeded, and every cross-pod redeem failed. amanapada v0.21.55 mitigates this app-side by sending the redeem with `credentials: 'same-origin'`, so Traefik's sticky `amanapada_web` cookie applies. Sticky routing still fails when a pod restarts or is replaced, so this is not the fix.

#### A10.1 Shared OIDC RP stores (required)

- **Handoff store:** `src/api/auth/oidc_rp/oidc_rp_handoff_store.c` (process-global at :75, store at :372–434, consume at :436–476). Created in `oidc_rp_callback.c:677–697`. Every miss returns the same error at `oidc_rp_handoff.c:148–156`.
- **State store:** `oidc_rp_state.c` (:65, :354, :420), which holds state, nonce and PKCE verifier with a 600 s TTL.
- **Design:** an optional database backend selected by config. The in-memory store stays the default, so single-instance installs are unchanged and the feature is inert unless configured. Use internal auth queries via `execute_auth_query` (`api/auth/auth_service_database.h:25`).
  - Store only a hash of each code or state value. Encrypt the payload (handoff JWT, PKCE verifier) with a key from the shared deployment secret.
  - Consume atomically with a single `DELETE ... WHERE hash = :H AND expires_unix > :NOW RETURNING ...`, using database time, not pod time. One statement makes single use a guarantee across pods.
  - Fail closed. If the database is unavailable, refuse the login and never fall back to pod memory, because a silent fallback would bring back the random failures.
  - Sweep expired rows lazily on insert, or with a periodic delete.
  - No browser change is needed. A signed stateless token alone can't guarantee single use, so a shared store is still required.

#### A10.2 Stateless (or shared) MCP sessions (required for unified pods)

- `mcp/mcp_session.c:12` keeps sessions in a global list, and `mcp/mcp_http.c:233–236` returns 404 for an unknown `Mcp-Session-Id`. Header-based session ids ignore cookies, so stickiness can't fix this.
- **Preferred:** stateless Streamable HTTP. Every request is self-contained and authenticated by its bearer token. With A4/A5, the token carries the account and tree, so any pod can serve any request. Either issue no `Mcp-Session-Id`, or make it a signed, self-describing value that any pod can validate without a lookup.
- **Fallback, if some features truly need a session (subscriptions, long-running jobs):** keep the session record in the database, keyed by a hashed id, with a TTL, under the same fail-closed rule.
- Review the MCP session limits and any Lua that assumes same-session continuity. Watch per-pod database connection counts as N grows.

#### A10.3 Hydrogen's own OAuth/OIDC server state

`oidc/oidc_service.c:95–111` keeps authorization codes and refresh tokens in memory. This isn't enabled for amanapada today, but if Hydrogen ever acts as the authorization server for MCP, move these to the same database-backed store (hashed and single-use). A1's stored Keycloak tokens already live in the database, with rotation-safe refresh (see the A9 answers).

#### A10.4 Already shared, and what stays per pod

- **Shared today:** issued JWTs and logout records (PostgreSQL, `api/auth/auth_service_database.c:581–597`), PATs, the Kubernetes secret, and the ReadWriteMany volume for static files and blobs.
- **May stay per pod:** rebuildable caches such as Keycloak discovery and JWKS.
- **Query and Lua cache:** a change must reach every pod. This ties into the Conduit query-cache reloader idea, where an updating query triggers a reload and a NATS broadcast so the other instances reload too. Until then, a rollout restart is the reload.

#### A10.5 Secrets and logging hygiene

- **JWT signing secret:** the amanapada config sets no `API.JWTSecret`, and the running web pod has no `JWT_SECRET` environment variable, although `config/config_api.c:24` expects one. Confirm which secret is actually used. Startup should refuse to run, or log loudly, if no strong secret is configured, and all pods must share the same one. Garnet is checking the live deployment.
- **Logs:** Traefik access logs record full OIDC URLs, including `code`, `state` and handoff parameters. Hydrogen should never log those values, and the ingress should redact query strings on `/auth/oidc/*` routes. This is an ops task, with Garnet.

#### A10.6 Deployment shape (Garnet, after A10.1–A10.2)

One deployment of N replicas exposing 7000 (web) and 7002 (MCP), with the same config, and readiness covering both ports. Web and MCP routes target the same pods.

#### A10.7 Verification

- Run 10 or more logins with the handoff redeem forced to a different pod, for example with the sticky cookie stripped. All must succeed.
- Replay a used handoff and expect 401. An expired one must also return 401.
- Run an MCP session across pods, with round-robin and no affinity.
- Restart a pod mid-login: either the login completes or there's a clean retry, never a silent mismatch.

---

## Implementation Specification (2026-12-29, Amaranth)

This specification turns Phases 1–5 and Additions A1–A10 above into an implementation-complete contract for Hydrogen. Nothing above was removed; where a detail here tightens or supersedes an earlier sketch (for example, extending existing `MCP` keys instead of adding a duplicate `MCP.OAuth` block, or fixing `mcp_auth_aud_contains` to reject empty `aud`), this specification is authoritative.

**Hard compatibility rule.** Every new key is optional and defaults to inert/disabled. Single-pod deployments, deployments without `OIDC_RP`, deployments without `ClaimParams`, and deployments without `MCP` see zero behavior change. No application concepts (trees, families, plans, billing) appear anywhere in Hydrogen; all `amanapada` specifics live exclusively in [S9. Consumer: amanapada](#s9-consumer-amanapada).

---

### S1. Exact Configuration Schema

All new keys extend existing config structs (`src/config/config_mcp.h`, `src/config/config_oidc_rp.h`, `src/config/config_api.h`, `src/config/config_databases.h`). No overlapping `MCP.OAuth` wrapper block is added.

#### S1.1 `MCP` Section (`src/config/config_mcp.h`, `config_mcp.c`)

Existing keys retained unchanged: `Enabled`, `Interface`, `Port`, `Path`, `Protocol`, `RequireJWT`, `AcceptHydrogenJWT`, `AcceptOidcIdP`, `AcceptOidcRp`, `Resource`, `RequiredScopes`, `Database`, `MaxBodyBytes`, `MaxResultBytes`, `RequestTimeoutSeconds`, `ThreadPoolSize`, `AllowedOrigins`, `SessionIdleTimeoutSeconds`, `MaxSessions`.

| JSON Key | Type | Default | Validation | When Absent (Inert) |
| --- | --- | --- | --- | --- |
| `MetadataUrl` | string | `""` (derived from `Resource`) | If non-empty, must start with `https://` or `http://`; no whitespace. | Derived via RFC 9728 §3.1 path-insertion from `Resource` (e.g. `https://host/a/mcp` -> `https://host/.well-known/oauth-protected-resource/a/mcp`, **not** `cfg->Path`). |
| `MetadataPath` | string | `""` (derived) | If non-empty, must start with `/`. | Listener serves PRM on both `/.well-known/oauth-protected-resource<cfg->Path>` and `/.well-known/oauth-protected-resource<resource_path>`. |
| `ScopesSupported` | string[] (max 16) | `[]` (falls back to `RequiredScopes`) | Each element non-empty, no whitespace. | PRM omits `scopes_supported` when both `ScopesSupported` and `RequiredScopes` are empty. |
| `StatelessSessions` | bool | `false` | Boolean. | Existing in-memory `mcp_session.c` behavior unchanged. When `true`, `Mcp-Session-Id` is neither required nor stored in pod memory; every request authenticates independently from its Bearer token. |
| `RequireAudience` | bool | `true` when `AcceptOidcRp` or `AcceptOidcIdP` and `Resource` is set; `false` otherwise | Boolean. | When `true`, OIDC tokens with `aud_count == 0` or without exact match to `Resource` are rejected with `401`. (Fixes current `mcp_auth_aud_contains()` bug that returns `true` for `aud_count == 0`.) |
| `OidcAccountQueryRef` | int | `0` | `>= 0`. Must exist in `MCP.Database` query cache if `> 0`. | `0` uses built-in OIDC identity lookup (`account_oidc_identities` by `iss`+`sub`, then verified `email` if provider strategy permits). |
| `ConnectionPolicyQueryRef` | int | `0` | `>= 0`. Must exist in `MCP.Database` query cache if `> 0`. | `0` disables connection policy checks (inert). |
| `ConnectionMaxInFlight` | int | `0` | `0..64`; `0` disables. | No concurrency cap. See D6. |
| `ConnectionRatePerMinute` | int | `0` | `0..10000`; `0` disables. | No rate limit. See D6. |
| `ConnectionRateBurst` | int | `0` | `0..10000`; `0` means equal to `ConnectionRatePerMinute`. | Burst equals the per-minute rate. See D6. |
| `ConnectionLimitScope` | string | `"account_client"` | `"account_client"` or `"account"`. | Limits keyed by account plus client. See D6. |
| `ConnectionReplaceUrl` | string | `""` | `""` or an `https://` URL. | `replace_required` response omits `replace_url`. See D6. |
| `ExemptPatFromClaims` | bool | `false` | Boolean. | When `false` (default) and `MCP.Database` has `ClaimParams`, `pat_` tokens resolve their owner's `account_id` and run `SessionClaimsQueryRef` (#184) just like Hydrogen JWTs. Set `true` only for legacy deployments that want PATs unbound. |

C struct additions to `MCPConfig` (`src/config/config_mcp.h`):

```c
char *MetadataUrl;
char *MetadataPath;
char *ScopesSupported[MCP_MAX_REQUIRED_SCOPES];
size_t ScopesSupportedCount;
bool StatelessSessions;
bool RequireAudience;
int OidcAccountQueryRef;
int ConnectionPolicyQueryRef;
int ConnectionMaxInFlight;
int ConnectionRatePerMinute;
int ConnectionRateBurst;
char *ConnectionLimitScope;
char *ConnectionReplaceUrl;
bool ExemptPatFromClaims;
```

#### S1.2 `OIDC_RP` Section (`src/config/config_oidc_rp.h`, `config_oidc_rp.c`)

Top-level additions under `OIDC_RP`:

| JSON Key | Type | Default | Validation | When Absent (Inert) |
| --- | --- | --- | --- | --- |
| `StoreBackend` | string | `"memory"` | Enum: `"memory"` or `"database"`. If `"database"`, `OIDC_RP.Database` and `StoreEncryptionKey` are required at startup (fail launch readiness if missing/invalid). | Process-local in-memory state and handoff stores (exact current behavior). |
| `StoreEncryptionKey` | string | `""` | Supports `${env.VAR}`. Must decode to 32 bytes (64 hex chars or 44-char base64, same parser as `Blobs.Stores[].Key`). Required when `StoreBackend == "database"` or any provider has `IdpTokens.Store == true`. | No encryption needed when all DB-backed token/store features are off. |

Per-provider additions under `OIDC_RP.Providers[]`:

| JSON Key | Type | Default | Validation | When Absent (Inert) |
| --- | --- | --- | --- | --- |
| `IdpTokens.Store` | bool | `false` | Boolean. If `true`, requires `OIDC_RP.Database` and `IdpTokens.EncryptionKey` (or fallback to `OIDC_RP.StoreEncryptionKey`). | Callback drops `access_token` / `refresh_token` (current behavior). |
| `IdpTokens.EncryptionKey` | string | `""` | 32-byte hex/base64 via `${env.VAR}`. Falls back to `OIDC_RP.StoreEncryptionKey` if empty. | Uses `OIDC_RP.StoreEncryptionKey`; launch fails if both empty while `Store == true`. |
| `IdpTokens.RefreshSkewSeconds` | int | `30` | `0..3600`. | 30 s skew before expiry triggers refresh. |
| `IdpTokens.RefreshLockSeconds` | int | `15` | `5..120`. | Lease duration for multi-pod CAS refresh claim. |
| `AccountProxy.Enabled` | bool | `false` | If `true`, requires `IdpTokens.Store == true` and at least one `AllowedPaths` entry. | Endpoint returns `404` / unregistered. |
| `AccountProxy.Path` | string | `"/api/auth/oidc/account"` | Must start with `/`. | Default path used when enabled. |
| `AccountProxy.AllowedPaths` | object[] (max 16) | `[]` | Each entry: `{ "Method": "GET", "Path": "/...", "AllowQuery": false }`. `Method` in `["GET","POST","PUT","DELETE"]` (v1 default `"GET"`); `Path` must start with `/`, contain no `..`, no `://`, no whitespace. | Empty list fails validation when `Enabled == true`. |
| `AccountProxy.MaxResponseBytes` | int | `65536` | `1024..1048576`. | 64 KiB cap. |
| `AccountProxy.TimeoutSeconds` | int | `5` | `1..30`. | 5 s upstream timeout. |
| `PostLoginHook.QueryRef` | int | `0` | `>= 0`. Mutually exclusive with `PostLoginHook.Script`. | Hook disabled if both `QueryRef == 0` and `Script == ""`. |
| `PostLoginHook.Script` | string | `""` | Lua `Group.Name`. Mutually exclusive with `PostLoginHook.QueryRef`. | Hook disabled. |
| `PostLoginHook.RequireEmailVerified` | bool | `true` | Boolean. | Skips hook unless `id_token.email_verified == true`. |
| `PostLoginHook.OnFailure` | string | `"deny"` | Enum: `"deny"` or `"continue"`. | `"deny"` aborts login with `oidc_error=post_login_failed`. |
| `PostLoginHook.TimeoutSeconds` | int | `10` | `1..30`. | 10 s execution cap. |
| `BackchannelLogout.Enabled` | bool | `false` | If `true`, requires `OIDC_RP.Database`. | Endpoint returns `404` / disabled. |
| `BackchannelLogout.Path` | string | `"/api/auth/oidc/backchannel-logout"` | Must start with `/`. | Default path. |
| `BackchannelLogout.JtiTtlSeconds` | int | `3600` | `60..86400`. | 1 hour replay window. |
| `BackchannelLogout.MaxClockSkewSeconds` | int | `60` | `0..300`. | 60 s `iat`/`exp` skew tolerance. |

#### S1.3 `API` Section (`src/config/config_api.h`, `config_api.c`)

| JSON Key | Type | Default | Validation | When Absent (Inert) |
| --- | --- | --- | --- | --- |
| `RequireStrongJWTSecret` | bool | `false` (auto-warn if `OIDC_RP.StoreBackend == "database"`) | When `true`, startup refuses to launch if `API.JWTSecret` / `JWT_SECRET` is unset, default, or `< 32` bytes. | Existing single-pod behavior preserved; logs `LOG_LEVEL_ALERT` if unset when `StoreBackend == "database"`. |

#### S1.4 `Databases.Connections[]` Section (Existing — No New Keys Needed)

Session claims and blob cells already exist in `src/config/config_databases.h`:

- `ClaimParams`: `{ "ACCOUNT_ID": "user_id", "TREE_ID": "session.tree_id" }`

- `RequiredAuthParams`: `["ACCOUNT_ID", "TREE_ID"]`

- `SessionClaimsQueryRef`: `184` (default)

- `BlobCell`: `"tree_id"`

- `BlobCellQuotaQueryRef`: `0` (Blob Auth Phase 4)

No new database connection keys are needed for OAuth 2.1.

---

### S2. Storage, Migrations, and Encryption at Rest

#### S2.1 Acuranzo Migration and System QueryRef Numbering

Checked on 2026-12-29 19:12 PCT against `elements/002-helium/acuranzo/migrations/`:

- Highest existing migration: `acuranzo_1543.lua` (Blob Auth P1–P3 used `1535`–`1543`).

- Highest existing system QueryRef: `#191` (`Read Cell Lock`; Blob Auth P1–P3 used `#185`–`#191`).

- **Reservation rule:** If Blob Auth Phase 4 adds any Acuranzo migrations/QueryRefs before OAuth 2.1 starts, shift the table below up contiguously from the last Blob Auth P4 number and keep the `#define` constants in `auth_service_database.h` in sync.

| Migration | Object | System QueryRef | Purpose |
| --- | --- | --- | --- |
| `acuranzo_1544.lua` | Table `oidc_rp_states` | — | Shared OIDC RP state/nonce/PKCE store (A10.1) |
| `acuranzo_1545.lua` | Table `oidc_rp_handoffs` | — | Shared OIDC RP single-use handoff store (A10.1) |
| `acuranzo_1546.lua` | Table `oidc_rp_idp_tokens` | — | Encrypted IdP access/refresh tokens + `sid` (A1, A3) |
| `acuranzo_1547.lua` | Table `oidc_rp_logout_jtis` | — | Back-channel logout `jti` replay guard (A3) |
| `acuranzo_1548.lua` | Query: Insert OIDC RP State | `#192` | Store hashed state + encrypted payload |
| `acuranzo_1549.lua` | Query: Consume OIDC RP State | `#193` | Atomic single-use delete+return by state hash |
| `acuranzo_1550.lua` | Query: Sweep OIDC RP States | `#194` | Delete expired state rows |
| `acuranzo_1551.lua` | Query: Insert OIDC RP Handoff | `#195` | Store hashed handoff + encrypted payload |
| `acuranzo_1552.lua` | Query: Consume OIDC RP Handoff | `#196` | Atomic single-use delete+return by handoff hash |
| `acuranzo_1553.lua` | Query: Sweep OIDC RP Handoffs | `#197` | Delete expired handoff rows |
| `acuranzo_1554.lua` | Query: Upsert IdP Tokens | `#198` | Insert/replace encrypted IdP tokens + `sid` keyed by `jwt_hash` |
| `acuranzo_1555.lua` | Query: Read IdP Tokens | `#199` | Read encrypted IdP tokens + `token_version` by `jwt_hash` |
| `acuranzo_1556.lua` | Query: Claim IdP Token Refresh | `#200` | Multi-pod CAS lease claim before calling IdP refresh |
| `acuranzo_1557.lua` | Query: Commit IdP Token Refresh | `#201` | Store rotated encrypted tokens + bump `token_version` |
| `acuranzo_1558.lua` | Query: Rekey IdP Tokens | `#202` | Move row from old `jwt_hash` to new `jwt_hash` on `/api/auth/renew` |
| `acuranzo_1559.lua` | Query: Delete IdP Tokens by JWT | `#203` | Delete row on logout / end-session / #019 / `invalid_grant` |
| `acuranzo_1560.lua` | Query: Delete IdP Tokens by Account | `#204` | Delete all rows for `account_id` (#020 / sub-only back-channel logout) |
| `acuranzo_1561.lua` | Query: Find JWTs by IdP SID | `#205` | Return `jwt_hash` rows matching `(provider, idp_sid)` for back-channel logout |
| `acuranzo_1562.lua` | Query: Sweep IdP Tokens | `#206` | Delete expired rows |
| `acuranzo_1563.lua` | Query: Record Logout JTI | `#207` | Insert `(provider, jti_hash, expires_unix)`; conflict = replay |
| `acuranzo_1564.lua` | Query: Sweep Logout JTIs | `#208` | Delete expired `jti` rows |

#### S2.2 Table Definitions (All 7 Acuranzo Engines)

Acuranzo migrations target all 7 Hydrogen engines: `postgresql` (covers YugabyteDB), `sqlite`, `mysql`, `mariadb`, `mssql`, `db2`, `firebird`. Column macros follow `acuranzo_1536.lua` conventions (`${INTEGER}`, `${INTEGER_BIG}`, `${VARCHAR_100}`, `${VARCHAR_255}`, `${TEXT_BIG}` / engine-specific CLOB/TEXT for base64-encoded ciphertext). All timestamps are Unix epoch seconds in `${INTEGER_BIG}` so comparisons are identical on every engine; queries compare against database-side epoch time (never pod wall clock).

1. **`oidc_rp_states` (`acuranzo_1544.lua`)**

```sql
CREATE TABLE ${SCHEMA}oidc_rp_states
(
    state_hash          ${VARCHAR_100}      NOT NULL, -- lowercase hex SHA-256 (64 chars)
    provider            ${VARCHAR_100}      NOT NULL,
    payload_enc         ${TEXT_BIG}         NOT NULL, -- base64(HOD1 envelope: nonce, pkce_verifier, return_to, database, ip)
    expires_unix        ${INTEGER_BIG}      NOT NULL,
    created_unix        ${INTEGER_BIG}      NOT NULL,
    ${PRIMARY}(state_hash)
);
CREATE INDEX idx_oidc_rp_states_exp ON ${SCHEMA}oidc_rp_states (expires_unix);
```

1. **`oidc_rp_handoffs` (`acuranzo_1545.lua`)**

```sql
CREATE TABLE ${SCHEMA}oidc_rp_handoffs
(
    handoff_hash        ${VARCHAR_100}      NOT NULL, -- lowercase hex SHA-256 (64 chars)
    provider            ${VARCHAR_100}      NOT NULL,
    payload_enc         ${TEXT_BIG}         NOT NULL, -- base64(HOD1 envelope: jwt, user_id, username, roles, expires_at, ip)
    expires_unix        ${INTEGER_BIG}      NOT NULL,
    created_unix        ${INTEGER_BIG}      NOT NULL,
    ${PRIMARY}(handoff_hash)
);
CREATE INDEX idx_oidc_rp_handoffs_exp ON ${SCHEMA}oidc_rp_handoffs (expires_unix);
```

1. **`oidc_rp_idp_tokens` (`acuranzo_1546.lua`)**

```sql
CREATE TABLE ${SCHEMA}oidc_rp_idp_tokens
(
    jwt_hash            ${VARCHAR_100}      NOT NULL, -- lowercase hex SHA-256 of Hydrogen JWT (matches #018/#019)
    account_id          ${INTEGER}          NOT NULL,
    provider            ${VARCHAR_100}      NOT NULL,
    idp_sub             ${VARCHAR_255}      NOT NULL,
    idp_sid             ${VARCHAR_255},               -- nullable if IdP omits sid
    payload_enc         ${TEXT_BIG},                  -- nullable when BackchannelLogout is on without IdpTokens.Store
    access_exp_unix     ${INTEGER_BIG}      NOT NULL,
    refresh_exp_unix    ${INTEGER_BIG}      NOT NULL, -- 0 if no refresh token
    token_version       ${INTEGER_BIG}      NOT NULL, -- starts at 1, incremented on every refresh commit
    refresh_owner       ${VARCHAR_100},               -- UUID of pod currently refreshing, NULL when idle
    refresh_until_unix  ${INTEGER_BIG},               -- lease expiry for crash recovery
    updated_unix        ${INTEGER_BIG}      NOT NULL,
    ${PRIMARY}(jwt_hash)
);
CREATE INDEX idx_oidc_rp_idp_tok_acct ON ${SCHEMA}oidc_rp_idp_tokens (account_id);
CREATE INDEX idx_oidc_rp_idp_tok_sid  ON ${SCHEMA}oidc_rp_idp_tokens (provider, idp_sid);
CREATE INDEX idx_oidc_rp_idp_tok_exp  ON ${SCHEMA}oidc_rp_idp_tokens (refresh_exp_unix, access_exp_unix);
```

1. **`oidc_rp_logout_jtis` (`acuranzo_1547.lua`)**

```sql
CREATE TABLE ${SCHEMA}oidc_rp_logout_jtis
(
    provider            ${VARCHAR_100}      NOT NULL,
    jti_hash            ${VARCHAR_100}      NOT NULL, -- lowercase hex SHA-256 of logout_token jti
    expires_unix        ${INTEGER_BIG}      NOT NULL,
    ${PRIMARY}(provider, jti_hash)
);
CREATE INDEX idx_oidc_rp_logout_jtis_exp ON ${SCHEMA}oidc_rp_logout_jtis (expires_unix);
```

**Engine DDL notes:**

- `${TEXT_BIG}`: `TEXT` on PostgreSQL/SQLite, `MEDIUMTEXT` on MySQL/MariaDB, `NVARCHAR(MAX)` on MSSQL, `CLOB(65536)` on DB2, `BLOB SUB_TYPE TEXT` on Firebird (follow existing Acuranzo macro in `migrations/acuranzo_1000.lua` or engine-conditional block).

- **TTL sweep:** Each insert path triggers a lazy sweep at most once every 60 seconds per pod (guarded by an atomic timestamp), calling `#194`, `#197`, `#206`, `#208`. Expired rows are also ignored by every read/consume `WHERE` clause.

#### S2.3 Encryption-at-Rest Format (`HOD1`)

Reuse the AES-256-GCM construction from `src/blob/blob_crypto.c` in a small shared helper `src/api/auth/oidc_rp/oidc_rp_crypto.{c,h}` (never duplicate raw OpenSSL boilerplate inline):

- **Key:** 32-byte symmetric key from `IdpTokens.EncryptionKey` or `OIDC_RP.StoreEncryptionKey` (64 hex chars or 44-char standard base64, parsed with the same validator as `Blobs.Stores[].Key`). Stored in a shared Kubernetes Secret across all pods.

- **Key ID:** First 4 bytes of `SHA-256(key)`.

- **Wire envelope (before base64 encoding for DB storage):**
  `magic (4 bytes: "HOD1") || key_id (4 bytes) || nonce (12 bytes from RAND_bytes) || ciphertext (N bytes) || gcm_tag (16 bytes)`

- **AAD (Authenticated Additional Data):**
  `"HOD1" || key_id || purpose || "|" || provider || "|" || primary_key_hash`
  where `purpose` is one of `"state"`, `"handoff"`, `"idp_tokens"`. Binding the AAD to the table purpose, provider, and primary key hash prevents cross-row or cross-table ciphertext swapping.

- **Key rotation:** Optional secondary decryption key (`StoreEncryptionKeyPrev`) may be added later; mismatched `key_id` fails closed with a clear `LOG_LEVEL_ERROR` and never leaks plaintext.

- **Scrubbing:** Plaintext JSON buffers, nonces, and decrypted tokens are cleared with `explicit_bzero()` immediately after use.

---

### S3. Internal Queries (#192–#208) and Consumer Query Contracts

All internal queries execute via `execute_auth_query(ref, database, params)` (`src/api/auth/auth_service_database.h:25`). Parameter names are uppercase matching existing Hydrogen auth queries (`#001`–`#020`, `#184`–`#191`). Every expiry comparison uses database-side Unix epoch time (`DB_NOW_UNIX`), never pod wall clock:

| Engine | `DB_NOW_UNIX` expression |
| --- | --- |
| `postgresql` (incl. YugabyteDB) | `CAST(EXTRACT(EPOCH FROM CURRENT_TIMESTAMP) AS BIGINT)` |
| `sqlite` | `CAST(strftime('%s','now') AS INTEGER)` |
| `mysql` / `mariadb` | `UNIX_TIMESTAMP()` |
| `mssql` | `CAST(DATEDIFF_BIG(SECOND, '1970-01-01', SYSUTCDATETIME()) AS BIGINT)` |
| `db2` | `BIGINT(DAYS(CURRENT TIMESTAMP - CURRENT TIMEZONE) - DAYS('1970-01-01')) * 86400 + MIDNIGHT_SECONDS(CURRENT TIMESTAMP - CURRENT TIMEZONE)` |
| `firebird` | `DATEDIFF(SECOND, TIMESTAMP '1970-01-01 00:00:00', CURRENT_TIMESTAMP)` |

#### S3.1 Shared OIDC RP State and Handoff Queries (#192–#197)

| Ref | Name | Params | Expected Rows / Result |
| --- | --- | --- | --- |
| `#192` | Insert OIDC RP State | `STATE_HASH` (str), `PROVIDER` (str), `PAYLOAD_ENC` (str), `TTL_SECONDS` (int) | 0 rows; inserts with `created_unix = DB_NOW_UNIX`, `expires_unix = DB_NOW_UNIX + :TTL_SECONDS` |
| `#193` | Consume OIDC RP State | `STATE_HASH` (str), `PROVIDER` (str) | 0 rows (miss/expired/replay) or 1 row `{ payload_enc }` |
| `#194` | Sweep OIDC RP States | — | 0 rows; `DELETE FROM ${SCHEMA}oidc_rp_states WHERE expires_unix <= DB_NOW_UNIX` |
| `#195` | Insert OIDC RP Handoff | `HANDOFF_HASH` (str), `PROVIDER` (str), `PAYLOAD_ENC` (str), `TTL_SECONDS` (int) | 0 rows; inserts with `created_unix = DB_NOW_UNIX`, `expires_unix = DB_NOW_UNIX + :TTL_SECONDS` |
| `#196` | Consume OIDC RP Handoff | `HANDOFF_HASH` (str), `PROVIDER` (str) | 0 rows (miss/expired/replay) or 1 row `{ payload_enc }` |
| `#197` | Sweep OIDC RP Handoffs | — | 0 rows; `DELETE FROM ${SCHEMA}oidc_rp_handoffs WHERE expires_unix <= DB_NOW_UNIX` |

**Atomic single-use consume SQL (`#193` and `#196`) per engine:**

- **`postgresql`, `sqlite` (3.35+), `firebird`:**

  ```sql
  DELETE FROM ${SCHEMA}oidc_rp_handoffs
  WHERE handoff_hash = :HANDOFF_HASH
    AND provider = :PROVIDER
    AND expires_unix > <DB_NOW_UNIX>
  RETURNING payload_enc;
  ```

- **`mssql`:**

  ```sql
  DELETE FROM ${SCHEMA}oidc_rp_handoffs
  OUTPUT DELETED.payload_enc
  WHERE handoff_hash = :HANDOFF_HASH
    AND provider = :PROVIDER
    AND expires_unix > <DB_NOW_UNIX>;
  ```

- **`db2`:**

  ```sql
  SELECT payload_enc FROM OLD TABLE (
    DELETE FROM ${SCHEMA}oidc_rp_handoffs
    WHERE handoff_hash = :HANDOFF_HASH
      AND provider = :PROVIDER
      AND expires_unix > <DB_NOW_UNIX>
  );
  ```

- **`mysql` / `mariadb` (no `DELETE ... RETURNING` on MySQL 8):** Execute `#193`/`#196` inside a single `READ COMMITTED` transaction on one pooled connection (`SELECT payload_enc FROM ${SCHEMA}oidc_rp_handoffs WHERE handoff_hash = :HANDOFF_HASH AND provider = :PROVIDER AND expires_unix > UNIX_TIMESTAMP() FOR UPDATE; DELETE FROM ${SCHEMA}oidc_rp_handoffs WHERE handoff_hash = :HANDOFF_HASH AND provider = :PROVIDER; COMMIT;`). If `SELECT FOR UPDATE` returns 0 rows, commit and return empty. (MariaDB 10.5+ may use `DELETE ... RETURNING payload_enc` directly.)

#### S3.2 IdP Token Store and Rotation-Safe Refresh Queries (#198–#206)

| Ref | Name | Params | SQL Summary & Expected Rows |
| --- | --- | --- | --- |
| `#198` | Upsert IdP Tokens | `JWT_HASH`, `ACCOUNT_ID`, `PROVIDER`, `IDP_SUB`, `IDP_SID` (nullable), `PAYLOAD_ENC` (nullable), `ACCESS_EXP_UNIX`, `REFRESH_EXP_UNIX` | Insert row with `token_version = 1, refresh_owner = NULL, refresh_until_unix = NULL, updated_unix = DB_NOW_UNIX` (replace on `jwt_hash` conflict). |
| `#199` | Read IdP Tokens | `JWT_HASH` | `SELECT account_id, provider, idp_sub, idp_sid, payload_enc, access_exp_unix, refresh_exp_unix, token_version, refresh_owner, refresh_until_unix, <DB_NOW_UNIX> AS now_unix FROM ${SCHEMA}oidc_rp_idp_tokens WHERE jwt_hash = :JWT_HASH`. Returns 0 or 1 row. |
| `#200` | Claim IdP Token Refresh | `JWT_HASH`, `EXPECTED_VERSION`, `OWNER_UUID`, `LOCK_SECONDS` | `UPDATE ${SCHEMA}oidc_rp_idp_tokens SET refresh_owner = :OWNER_UUID, refresh_until_unix = <DB_NOW_UNIX> + :LOCK_SECONDS WHERE jwt_hash = :JWT_HASH AND token_version = :EXPECTED_VERSION AND (refresh_owner IS NULL OR refresh_until_unix <= <DB_NOW_UNIX>)`. Returns affected row count (`1` = won claim, `0` = lost race). Follow `acuranzo_1541.lua` pattern for affected-rows check across all 7 engines. |
| `#201` | Commit IdP Token Refresh | `JWT_HASH`, `OWNER_UUID`, `EXPECTED_VERSION`, `PAYLOAD_ENC`, `ACCESS_EXP_UNIX`, `REFRESH_EXP_UNIX` | `UPDATE ${SCHEMA}oidc_rp_idp_tokens SET payload_enc = :PAYLOAD_ENC, access_exp_unix = :ACCESS_EXP_UNIX, refresh_exp_unix = :REFRESH_EXP_UNIX, token_version = token_version + 1, refresh_owner = NULL, refresh_until_unix = NULL, updated_unix = <DB_NOW_UNIX> WHERE jwt_hash = :JWT_HASH AND refresh_owner = :OWNER_UUID AND token_version = :EXPECTED_VERSION`. |
| `#202` | Rekey IdP Tokens | `OLD_JWT_HASH`, `NEW_JWT_HASH` | `UPDATE ${SCHEMA}oidc_rp_idp_tokens SET jwt_hash = :NEW_JWT_HASH, updated_unix = <DB_NOW_UNIX> WHERE jwt_hash = :OLD_JWT_HASH`. Called by `POST /api/auth/renew`. |
| `#203` | Delete IdP Tokens by JWT | `JWT_HASH` | `DELETE FROM ${SCHEMA}oidc_rp_idp_tokens WHERE jwt_hash = :JWT_HASH`. |
| `#204` | Delete IdP Tokens by Account | `ACCOUNT_ID` | `DELETE FROM ${SCHEMA}oidc_rp_idp_tokens WHERE account_id = :ACCOUNT_ID`. |
| `#205` | Find JWTs by IdP SID | `PROVIDER`, `IDP_SID` | `SELECT jwt_hash, account_id, payload_enc FROM ${SCHEMA}oidc_rp_idp_tokens WHERE provider = :PROVIDER AND idp_sid = :IDP_SID`. Returns 0..N rows. |
| `#206` | Sweep IdP Tokens | — | `DELETE FROM ${SCHEMA}oidc_rp_idp_tokens WHERE (refresh_exp_unix > 0 AND refresh_exp_unix <= <DB_NOW_UNIX>) OR (refresh_exp_unix = 0 AND access_exp_unix <= <DB_NOW_UNIX>)`. |

#### S3.3 Back-Channel Logout JTI Replay Queries (#207–#208)

| Ref | Name | Params | SQL Summary & Expected Rows |
| --- | --- | --- | --- |
| `#207` | Record Logout JTI | `PROVIDER`, `JTI_HASH`, `TTL_SECONDS` | Insert `(provider, jti_hash, <DB_NOW_UNIX> + :TTL_SECONDS)` with `ON CONFLICT DO NOTHING` / engine-equivalent insert-if-absent (matching `acuranzo_1537.lua` / `acuranzo_1540.lua`), then check rows inserted (`1` = fresh, `0` = replay). |
| `#208` | Sweep Logout JTIs | — | `DELETE FROM ${SCHEMA}oidc_rp_logout_jtis WHERE expires_unix <= <DB_NOW_UNIX>`. |

#### S3.4 Consumer-Supplied Query Contracts (Configured by Ref)

1. **`MCP.OidcAccountQueryRef` (optional, default `0`):**
   - **Params:** `PROVIDER` (str), `ISS` (str), `SUB` (str), `EMAIL` (str, may be empty), `EMAIL_VERIFIED` (int: `1` or `0`).
   - **Expected row:** 0 rows (no match -> `403`) or 1 row with column `account_id` (int `> 0`) and optional `authorized` (int; if present and `0`, reject with `403`).
   - When `0`, Hydrogen runs the existing OIDC RP linker lookup in read-only mode (`match_sub_only` or `match_email_only` according to provider `AccountLinking`, never auto-provisioning during an MCP tool call).

2. **`MCP.ConnectionPolicyQueryRef` (optional, default `0`):**
   - **Params:** `ACCOUNT_ID` (int), `TOKEN_KIND` (str: `"pat"`, `"oidc_rp"`, `"oidc_idp"`, or `"hydrogen_jwt"`), `CLIENT_ID` (str: PAT `token_id` as string for `pat_`, OAuth `azp`/`client_id` for OIDC, empty for Hydrogen JWT), `TREE_ID` or session claims are **not** passed directly as magic names; instead pass `SESSION_JSON` (str: compact JSON of the computed `#184` session object, `"{}"` when no session claims).
   - **Expected row:** 1 row with `allowed` (int/bool: `1` = allow, `0` = deny) and optional `reason` (str, e.g. `"replace_required"`, `"revoked"`, `"no_membership"`). For `replace_required`, also return `limit_count` (int), `active_count` (int) and `active_json` (str: JSON array of active connections); Hydrogen copies these into the response body in D6.
   - **Fail-closed:** 0 rows, SQL error, timeout, or `allowed != 1` -> `403 Forbidden` with `{"error":"connection_denied","reason":"<reason or policy_denied>"}`. Never `401`.

3. **`OIDC_RP.Providers[].PostLoginHook.QueryRef` (optional, default `0`):**
   - **Params:** `ACCOUNTID` (int), `PROVIDER` (str), `ISS` (str), `SUB` (str), `EMAIL` (str), `EMAIL_VERIFIED` (int `0|1`), `PREFERRED_USERNAME` (str), `NAME` (str), `GIVEN_NAME` (str), `FAMILY_NAME` (str), `LINKED_NOW` (int `0|1`), `PROVISIONED_NOW` (int `0|1`).
   - **Expected result:** Query succeeds (0 or more rows; optional `ok` column if returned and `0`/false counts as failure). Failure obeys `PostLoginHook.OnFailure` (`"deny"` default).

---

### S4. HTTP Contracts

#### S4.1 Protected Resource Metadata (`GET /.well-known/oauth-protected-resource<path>`)

- **Auth:** None (public). Must bypass `oauth2-proxy` at ingress.

- **Paths served by MCP listener (`mcp_http.c`):**
  1. `/.well-known/oauth-protected-resource<resource_path>` where `<resource_path>` is the path component of `MCP.Resource` (e.g. `/amanapada/mcp` -> `/.well-known/oauth-protected-resource/amanapada/mcp`).
  2. `/.well-known/oauth-protected-resource<cfg->Path>` (backward-compatible alias, e.g. `/.well-known/oauth-protected-resource/mcp`).
  3. `MCP.MetadataPath` if explicitly configured.

- **Response (`200 OK`):**
  - Headers: `Content-Type: application/json`, `Cache-Control: public, max-age=300`, CORS `Access-Control-Allow-Origin: *` (public discovery metadata; handles `OPTIONS` preflight with `204`).
  - Body:

    ```json
    {
      "resource": "https://www.500nodes.com/amanapada/mcp",
      "authorization_servers": ["https://www.500passwords.com/realms/amanapada"],
      "bearer_methods_supported": ["header"],
      "scopes_supported": ["openid", "profile", "email", "amanapada:mcp"],
      "resource_signing_alg_values_supported": ["HS256", "RS256"]
    }
    ```

  - `scopes_supported` is emitted from `MCP.ScopesSupported` if non-empty, else `MCP.RequiredScopes` if non-empty, else omitted.

#### S4.2 MCP `401` and `403` Flows (`POST`/`GET <MCP.Path>`)

- **Missing, malformed, expired, bad-signature, wrong-`iss`, wrong-`aud` (including missing `aud` when `RequireAudience: true`), or insufficient-scope Bearer token -> `401 Unauthorized`:**
  - Header: `WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="<MetadataUrl>"` (where `<MetadataUrl>` defaults to `<origin of Resource>/.well-known/oauth-protected-resource<path of Resource>`).
  - On insufficient scope, append `, error="insufficient_scope", scope="<space-joined RequiredScopes>"` per RFC 6750 §3.
  - Body: `{"jsonrpc":"2.0","error":{"code":-32001,"message":"Unauthorized"}}` (or existing MCP 401 JSON body).

- **Valid token, but unmapped account (`OidcAccountQueryRef` returned 0 rows), disabled account, missing session claims when `ClaimParams` requires them, or `ConnectionPolicyQueryRef` denied -> `403 Forbidden`:**
  - **No** `WWW-Authenticate` header (prevents OAuth clients from looping on sign-in).
  - Body: `{"error":"connection_denied","reason":"<account_not_found|account_disabled|session_claims_unavailable|replace_required|revoked|policy_denied>"}`.

- **Connection limit reached (`ConnectionPolicyQueryRef` returns `reason = "replace_required"`) -> `403 Forbidden`:** no `WWW-Authenticate`; body adds `limit`, `active` and `replace_url` as shown in D6 (Decided 2026-12-30, Andrew, 01:45 PCT).
- **Per-connection rate or concurrency limit exceeded -> `429 Too Many Requests`:** `Retry-After` header and body `{"error":"rate_limited","reason":"concurrency" | "rate","retry_after":<seconds>}` (D6), for both OAuth and PATs.
- **Database unavailable while checking PAT, account mapping, session claims, or connection policy -> `503 Service Unavailable`:**
  - Header: `Retry-After: 5`.
  - Body: `{"error":"auth_backend_unavailable"}`.

- **Stateless MCP (`MCP.StatelessSessions: true`):**
  - `initialize` succeeds and does **not** emit `Mcp-Session-Id`.
  - Subsequent `POST` requests without `Mcp-Session-Id` (or with any client-cached header) are accepted based solely on Bearer auth; `mcp_session_resolve()` is bypassed completely so `404 Unknown session` can never occur across pods.
  - `DELETE <MCP.Path>` returns `204 No Content` as a no-op.

#### S4.3 OIDC RP Handoff (`POST /api/auth/oidc/handoff`)

- **Request:** `{"handoff":"<opaque_code>"}` (no cookies required; works cross-pod when `StoreBackend == "database"`).

- **Response `200 OK`:** `{"success":true,"token":"<hydrogen_jwt>","expires_at":<unix>,"user_id":<int>,"username":"...","roles":"..."}`.

- **Response `401 Unauthorized`:** `{"success":false,"error":"handoff_invalid"}` (unknown, expired, IP mismatch if `BindHandoffToIp: true`, or replay).

- **Response `503 Service Unavailable`:** `{"success":false,"error":"auth_store_unavailable"}` with `Retry-After: 5` if `StoreBackend == "database"` and DB is unreachable (fail closed; never falls back to memory).

#### S4.4 IdP Account Proxy (`POST <AccountProxy.Path>`, default `/api/auth/oidc/account`)

- **Auth:** `Authorization: Bearer <hydrogen_jwt>` (validated via standard Hydrogen JWT check, including `#018` not-revoked check). CORS uses `API.CORSOrigin`.

- **Request JSON:** `{"method":"GET","path":"/realms/amanapada/account/credentials"}` (optional `"query":"..."` only if the matched `AllowedPaths` entry has `AllowQuery: true`).

- **Path validation:** Exact match on `(method, path)` against `AccountProxy.AllowedPaths`. Reject any path containing `..`, `\`, `%2e`, `%2f`, `://`, control characters, or query string when `AllowQuery` is `false` -> `403 Forbidden` `{"error":"path_not_allowed"}`.

- **Token refresh:** If `access_exp_unix <= now_unix + RefreshSkewSeconds`, run the rotation-safe CAS refresh flow (S6.7). If refresh fails with `invalid_grant` or no refresh token exists, delete the row (`#203`) and return `409 Conflict` `{"error":"idp_session_expired"}`.

- **Upstream forward:** Sends `<method> <issuer_origin><path>` with `Authorization: Bearer <idp_access_token>` and `Accept: application/json`, timeout `TimeoutSeconds`, response cap `MaxResponseBytes` (oversized upstream -> `502 Bad Gateway` `{"error":"upstream_response_too_large"}`).

- **Response:** Upstream HTTP status code and JSON body passed through with `Cache-Control: no-store`. Never echoes any IdP token.

- **Status codes:** `200` (upstream OK), `400` (malformed JSON), `401` (invalid/missing Hydrogen JWT), `403` (path/method not allowlisted), `404` (proxy disabled or no stored IdP token row for this JWT), `409` (`idp_session_expired`), `502` (upstream error/oversize), `504` (upstream timeout).

#### S4.5 Back-Channel Logout (`POST <BackchannelLogout.Path>`, default `/api/auth/oidc/backchannel-logout`)

- **Spec:** OpenID Connect Back-Channel Logout 1.0 §2.6–§2.8.

- **Auth:** No Bearer header; authenticated by signed `logout_token` JWT in body. Must bypass `oauth2-proxy` at ingress.

- **Request:** `Content-Type: application/x-www-form-urlencoded`, body `logout_token=<compact_jws>`.

- **Validation (every check mandatory; failure -> `400 Bad Request` `{"error":"invalid_request","error_description":"..."}`):**
  1. Valid compact JWS verified against provider JWKS (`AllowedAlgorithms`, default `RS256`; on unknown `kid`, force one JWKS refresh with rate-limit guard).
  2. `iss` equals provider `Issuer`.
  3. `aud` contains provider `ClientId`.
  4. `iat` present and within `MaxClockSkewSeconds` of current time; if `exp` present, not expired beyond `MaxClockSkewSeconds`.
  5. `jti` present and non-empty.
  6. `events` is a JSON object containing key `"http://schemas.openid.net/event/backchannel-logout"` whose value is a JSON object `{}`.
  7. `nonce` claim MUST NOT be present.
  8. At least one of `sid` or `sub` is present.
  9. `#207` (`Record Logout JTI`) returns 1 inserted row; if 0 (replay) -> `400 Bad Request` `{"error":"invalid_request","error_description":"replayed_jti"}`.

- **Action:**
  - If `sid` is present: call `#205` (`Find JWTs by IdP SID`) -> for each `jwt_hash`, revoke via `#019` and delete IdP token row via `#203`.
  - If `sid` is absent and only `sub` is present: resolve `account_id` via `(iss, sub)` -> revoke all Hydrogen JWTs via `#020` and delete all IdP token rows via `#204`.

- **Response:** `200 OK` with empty body and `Cache-Control: no-store`. If DB is unreachable -> `503 Service Unavailable` so Keycloak can retry.

#### S4.6 End-Session (`POST /api/auth/oidc/end-session`) and Renew (`POST /api/auth/renew`)

- **`POST /api/auth/oidc/end-session`:** Existing behavior (revoke Hydrogen JWT via `#019`, build IdP `end_session_endpoint` URL with `id_token_hint`, `post_logout_redirect_uri`, `client_id`) **plus**: if a row exists in `oidc_rp_idp_tokens` for this `jwt_hash`, delete it (`#203`) and, if a refresh token was stored and the provider discovery doc advertises `revocation_endpoint`, send a best-effort RFC 7009 revocation request (timeout `3s`, non-blocking on failure).

- **`POST /api/auth/logout`:** Same `#203` deletion + best-effort refresh-token revocation.

- **`POST /api/auth/renew`:** Existing behavior (validate current JWT, re-run `#184` `SessionClaimsQueryRef` for fresh session claims, mint new JWT, store via `#018`, revoke old via `#019`) **plus**: call `#202` (`Rekey IdP Tokens`) moving `OLD_JWT_HASH -> NEW_JWT_HASH` before revoking the old JWT, so `AccountProxy` and `H.idp.request` continue working seamlessly after renewal and tree switches.

---

### S5. Lua API Contracts

#### S5.1 `H.idp.request(method, path [, opts])` (`src/scripting/scripting_api_idp.c`)

- **Availability:** Exposed on `H.idp` table in bound Lua sessions (Conduit script endpoint and MCP tool calls). Never accepts a caller-supplied token, account ID, or raw URL.

- **Signature:** `local res, err = H.idp.request(method, path, opts)`
  - `method` (string): HTTP method (e.g. `"GET"`).
  - `path` (string): Relative path starting with `/` (checked against `AccountProxy.AllowedPaths` for the session's OIDC provider).
  - `opts` (optional table): `{ query = "...", timeout = 5 }` (`query` allowed only when the matching `AllowedPaths` entry has `AllowQuery: true`; `timeout` clamped to `AccountProxy.TimeoutSeconds`).

- **Return shape on transport success:**
  - `res = { status = <int>, body = <string>, json = <table|nil> }`, `err = nil`.
  - `json` is populated when `body` parses as valid JSON.

- **Return shape on error (never raises unless bad argument types):**
  - `res = nil`, `err = { code = <string>, message = <string> }` where `code` is one of:
    `"unbound_session"`, `"not_configured"`, `"path_not_allowed"`, `"no_idp_token"`, `"idp_session_expired"`, `"upstream_timeout"`, `"upstream_too_large"`, `"upstream_error"`.

#### S5.2 `PostLoginHook` Lua Script Context (`OIDC_RP.Providers[].PostLoginHook.Script`)

Invoked synchronously inside `oidc_rp_callback.c` after `oidc_rp_link_resolve()` succeeds and before `generate_jwt_with_oidc()`. Runs against `OIDC_RP.Database` with timeout `PostLoginHook.TimeoutSeconds`.

The script receives a read-only `params` table:

```lua
params = {
  _hydrogen = {
    user_id   = <int>,      -- resolved accounts.account_id
    database  = <string>,   -- OIDC_RP.Database
    hook      = "post_login",
  },
  account_id         = <int>,
  provider           = <string>,  -- provider Name (e.g. "500nodes")
  iss                = <string>,
  sub                = <string>,
  email              = <string>,
  email_verified     = <boolean>,
  preferred_username = <string>,
  name               = <string>,
  given_name         = <string>,
  family_name        = <string>,
  linked_now         = <boolean>, -- true if (iss,sub) link was created on this login
  provisioned_now    = <boolean>, -- true if accounts row was created on this login
}
```

- **Success:** Script returns `0` (and optionally calls `H.set_result_json({ ok = true, ... })`). If `H.set_result_json` sets `ok = false`, Hydrogen treats the hook as failed.

- **Failure:** Non-zero return, Lua error, timeout, or `ok = false` -> obeys `PostLoginHook.OnFailure` (`"deny"` aborts login with `oidc_error=post_login_failed` and mints no JWT; `"continue"` logs `LOG_LEVEL_ERROR` and proceeds).

#### S5.3 MCP `Gate` `params._hydrogen` Contract (All Token Kinds)

After Phase 3 / A4 / A5, every authenticated MCP request (Hydrogen JWT, `pat_` token unless `ExemptPatFromClaims: true`, and OIDC RP / IdP JWT) binds the Lua job identically:

```lua
params._hydrogen = {
  user_id    = <int>,       -- resolved Hydrogen account_id (> 0)
  sub        = <string>,    -- account_id string or OIDC sub
  iss        = <string>,    -- issuer (for OIDC tokens) or "hydrogen"
  auth_kind  = <string>,    -- "hydrogen_jwt" | "pat" | "oidc_rp" | "oidc_idp"
  client_id  = <string>,    -- PAT token_id or OAuth azp/client_id (empty for hydrogen_jwt)
  scopes     = { ... },     -- array of granted scope strings
  roles      = <string>,    -- role CSV
  database   = <string>,    -- MCP.Database
  session    = { ... },     -- table from #184 SessionClaimsQueryRef (e.g. { tree_id = 1 })
}
```

All `H.query_sync` / `H.altquery_sync` / `H.blob.*` calls inside MCP tools inherit this bound `user_id` and `session`, so `ClaimParams`, `RequiredAuthParams`, and `BlobCell` enforcement apply identically to web requests.

---

### S6. End-to-End Flows

#### S6.1 First Login with Auto-Provisioning and `PostLoginHook`

1. Browser calls `GET /api/auth/oidc/start?database=<db>&provider=<p>&return_to=<path>` on **Pod A**.
2. Pod A generates `state`, `nonce`, and PKCE `code_verifier` (`S256`). With `StoreBackend: "database"`, Pod A encrypts `{ nonce, pkce_verifier, return_to, database, ip }` under `HOD1` and inserts `SHA-256(state)` via `#192` (`TTL = StateTtlSeconds`). Redirects browser to Keycloak.
3. User registers/verifies email and authenticates in Keycloak (password + optional TOTP/Passkey).
4. Keycloak redirects browser to `GET /api/auth/oidc/callback?code=...&state=...` on **Pod B**.
5. Pod B consumes `SHA-256(state)` via `#193` (atomic single-use delete+return) and decrypts the state payload.
6. Pod B exchanges `code` + `pkce_verifier` at Keycloak's token endpoint (`oidc_rp_token.c`, updated to surface `access_token`, `refresh_token`, `expires_in`, `refresh_expires_in`).
7. Pod B validates `id_token` (signature, `iss`, `aud`, `nonce`, `exp`, `email_verified` if `RequireEmailVerified`). Extracts `sid`.
8. Pod B runs `oidc_rp_link_resolve()` (`match_email_then_provision`): creates `accounts` row + `account_oidc_identities` row, setting `provisioned_now = true, linked_now = true`.
9. Pod B checks `PostLoginHook`: `email_verified == true` passes gate -> invokes `PostLoginHook.Script` or `QueryRef` synchronously with `ACCOUNTID`, `given_name`, `family_name`, `provisioned_now`, etc. Hook creates the tenant/tree and sets the account's active tree. If hook fails and `OnFailure == "deny"`, Pod B redirects to `?oidc_error=post_login_failed` without minting a JWT.
10. Pod B calls `generate_jwt_with_oidc()`, which runs `#184` (`SessionClaimsQueryRef`) — now seeing the newly created active tree — and mints the Hydrogen JWT with `session` claims. Stores JWT hash via `#018`.
11. If `IdpTokens.Store` or `BackchannelLogout.Enabled` is `true`, Pod B encrypts `{ access_token, refresh_token }` (when `Store` is `true`) and upserts `oidc_rp_idp_tokens` via `#198` keyed by `SHA-256(jwt)` with `idp_sid`.
12. Pod B generates opaque `handoff` code, encrypts `{ jwt, user_id, username, roles, expires_at, ip }` under `HOD1`, inserts `SHA-256(handoff)` via `#195` (`TTL = HandoffTtlSeconds`), and redirects browser to `<return_to>?oidc=1&handoff=<code>`.
13. Browser calls `POST /api/auth/oidc/handoff` `{ "handoff": "<code>" }` on **Pod C** (no sticky cookie needed). Pod C atomically consumes `SHA-256(handoff)` via `#196`, decrypts, scrubs, and returns `{ success, token, expires_at, user_id, username, roles }`.

#### S6.2 Normal Login Across Pods

Identical to S6.1 steps 1–13 except step 8 finds the existing `(iss, sub)` link (`provisioned_now = false, linked_now = false`), and step 9's idempotent `PostLoginHook` observes the account already has a tenant/tree and returns `ok = true` immediately with no writes.

#### S6.3 Active Context / Tree Switch

1. Signed-in user selects another tree in the UI.
2. App runs its own Conduit query updating the account's stored active tree (validated against membership).
3. App calls `POST /api/auth/renew` with the current Hydrogen JWT.
4. Hydrogen validates the current JWT, re-runs `#184` (`SessionClaimsQueryRef`) to fetch the new `session` object (new `tree_id`), mints a new Hydrogen JWT, stores it via `#018`, re-keys `oidc_rp_idp_tokens` via `#202` (`OLD_JWT_HASH -> NEW_JWT_HASH`), and revokes the old JWT via `#019`.
5. Browser replaces its stored JWT; subsequent Conduit, Blob, and `AccountProxy` calls all carry the new `session` claims and still have access to the stored IdP tokens.

#### S6.4 Logout (Front-Channel, Back-Channel, and Sign-Out Everywhere)

- **Front-channel (`POST /api/auth/oidc/end-session`):**
  1. Hydrogen validates the Hydrogen JWT, revokes it via `#019`, reads & deletes the `oidc_rp_idp_tokens` row via `#203`, and best-effort posts the stored `refresh_token` to Keycloak's `revocation_endpoint`.
  2. Returns `{ "redirect_url": "<end_session_endpoint>?id_token_hint=...&post_logout_redirect_uri=...&client_id=..." }`.
  3. Browser navigates to `redirect_url`, ending the Keycloak SSO session quietly and landing back on the app home page.

- **Back-channel (`POST /api/auth/oidc/backchannel-logout`):**
  1. Keycloak session ends elsewhere (Account Console, admin action, another client). Keycloak POSTs `logout_token=<JWT>` to Hydrogen.
  2. Any Hydrogen pod validates all 9 checks in S4.5 (including `#207` `jti` insert across all pods).
  3. If `sid` is present: `#205` finds all `jwt_hash` rows for `(provider, sid)`, revokes each via `#019`, and deletes each via `#203`. If only `sub` is present: resolves `account_id`, revokes all JWTs via `#020`, and deletes all IdP token rows via `#204`.
  4. Returns `200 OK` with `Cache-Control: no-store`.

- **Sign-out everywhere (app-initiated):**
  App runs `#020` for `account_id` (or on role/membership removal). Hydrogen's `#020` handler also calls `#204` to purge all `oidc_rp_idp_tokens` rows for that account.

#### S6.5 MCP Connect via OAuth 2.1 (One-Click Client Flow)

1. MCP client sends unauthenticated `POST https://www.500nodes.com/amanapada/mcp` (`initialize`).
2. Any unified Hydrogen pod returns `401 Unauthorized` with `WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp"`.
3. Client fetches `GET https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp` (bypassing `oauth2-proxy`), receives `200 OK` JSON naming `resource`, `authorization_servers`, and `scopes_supported`.
4. Client fetches Keycloak's `/.well-known/openid-configuration` (and/or `/.well-known/oauth-authorization-server`), verifies `S256` PKCE support.
5. Client identifies itself with its CIMD metadata URL as `client_id`, or registers dynamically at `registration_endpoint` (public client, `token_endpoint_auth_method: "none"`, `S256` required, localhost/HTTPS allowlisted redirect URI), or uses a preregistered client ID. Both CIMD and DCR are enabled (D2).
6. Client opens user's browser to Keycloak authorization endpoint with `code_challenge_method=S256`, `scope=amanapada:mcp offline_access` (Q3), and `resource=https://www.500nodes.com/amanapada/mcp` (RFC 8707).
7. User signs in and approves the Keycloak consent screen naming the client and scopes.
8. Client exchanges authorization code + `code_verifier` at Keycloak's token endpoint and receives a short-lived RS256 access token (`aud` includes `https://www.500nodes.com/amanapada/mcp`, `scope` includes `amanapada:mcp`) and a rotating refresh token.
9. Client sends `POST https://www.500nodes.com/amanapada/mcp` with `Authorization: Bearer <kc_access_token>` (no `Mcp-Session-Id` needed under `StatelessSessions: true`).
10. Any Hydrogen pod verifies RS256 signature via cached JWKS, `iss`, `exp`, exact `aud == MCP.Resource` (`RequireAudience: true`), and `RequiredScopes`.
11. Pod maps `(iss, sub)` (or verified `email`) to Hydrogen `account_id` via `MCP.OidcAccountQueryRef` (or built-in read-only linker). No match -> `403`.
12. Pod runs `#184` (`SessionClaimsQueryRef`) for `account_id` when `ClaimParams` is configured. Missing/invalid claims -> `403`.
13. Pod runs `MCP.ConnectionPolicyQueryRef` with `(ACCOUNT_ID, "oidc_rp", CLIENT_ID, SESSION_JSON)`. `allowed != 1` -> `403`.
14. Pod binds Lua job with `user_id` and `session` (S5.3) and dispatches to `Mcp.Server` / `Gate.lua`. Every tool query and `H.blob.*` call enforces `ClaimParams`, `RequiredAuthParams`, and `BlobCell`.

#### S6.6 PAT Use on MCP (`pat_...`)

1. Bot/script sends `POST https://www.500nodes.com/amanapada/mcp` with `Authorization: Bearer pat_...`.
2. Any Hydrogen pod calls `access_token_accept()`, updated to return `account_id` (`sub`), `token_id`, `roles`, and `database`.
3. Unless `MCP.ExemptPatFromClaims: true`, pod parses `user_id = atoi(sub)` (must be `> 0`; else `403`) and runs `#184` (`SessionClaimsQueryRef`) to populate `out->session`.
4. If `MCP.ConnectionPolicyQueryRef > 0`, pod runs it with `(ACCOUNT_ID, "pat", TOKEN_ID, SESSION_JSON)`. `allowed != 1` -> `403`.
5. Pod binds the Lua job with `user_id`, `session`, `auth_kind = "pat"`, `client_id = token_id`, and dispatches. `ClaimParams`, `RequiredAuthParams`, and `BlobCell` apply identically to web and OAuth MCP.

#### S6.7 Multi-Pod IdP Refresh-Token Rotation Race (A1)

When Pod A and Pod B both receive `AccountProxy` or `H.idp.request` calls for the same `jwt_hash` while `access_exp_unix <= now_unix + RefreshSkewSeconds`:

1. Both pods read the row via `#199` (`token_version = V`).
2. Both pods generate a fresh `owner_uuid` and call `#200` (`Claim IdP Token Refresh`) with `EXPECTED_VERSION = V`, `LOCK_SECONDS = RefreshLockSeconds`.
3. **Winner (affected rows == 1, say Pod A):**
   - Decrypts `refresh_token`, calls Keycloak's `token_endpoint` with `grant_type=refresh_token`.
   - On `200 OK`: encrypts the new `{ access_token, refresh_token }` (Keycloak rotates `refresh_token`), calls `#201` (`Commit IdP Token Refresh`) incrementing `token_version` to `V + 1` and clearing `refresh_owner`, then proceeds with the upstream call.
   - On `invalid_grant` / `400`: deletes row via `#203` and returns `409 {"error":"idp_session_expired"}`.
   - On transient network error/timeout: clears `refresh_owner` (or lets `refresh_until_unix` expire) and returns `502`/`504`.
4. **Loser (affected rows == 0, say Pod B):**
   - Does **not** call Keycloak's token endpoint (preventing reuse-detection session kill).
   - Polls `#199` with short backoff (e.g. `50ms`, `100ms`, `200ms`, `400ms`, up to `min(TimeoutSeconds, 3s)`):
     - Row gone -> return `409 {"error":"idp_session_expired"}`.
     - `token_version > V` and `access_exp_unix > now_unix + RefreshSkewSeconds` -> decrypt new `access_token` and proceed with upstream call.
     - Lease expired (`refresh_until_unix <= now_unix`) -> retry `#200` once.
     - Timeout waiting -> return `504` / `upstream_timeout`.

#### S6.8 Revocation Paths

- **PAT revoked** via `POST /api/auth/tokens/revoke`: immediate on next MCP request (`access_token_accept()` rejects).

- **Role or membership changed:** App revokes user's Hydrogen JWTs via `#020` (also purging `oidc_rp_idp_tokens` via `#204`) and disables/deletes any OAuth MCP connection rows so `ConnectionPolicyQueryRef` returns `allowed = 0` immediately even before Keycloak's 5-minute access token expires.

- **Keycloak session ended:** Back-channel logout (S6.4) revokes Hydrogen JWTs immediately; short MCP access-token TTL (5 min) + `ConnectionPolicyQueryRef` bounds any OAuth MCP client.

---

### S7. Failure Modes, Fail-Closed Rules, and Security Notes

| Failure Condition | Required Behavior (Fail Closed) |
| --- | --- |
| DB unreachable when `OIDC_RP.StoreBackend == "database"` | `oidc/start`, `oidc/callback`, and `oidc/handoff` fail closed (`503` / `oidc_error=auth_store_unavailable`). **Never** silently fall back to pod memory. |
| `StoreEncryptionKey` missing/invalid when DB store or `IdpTokens.Store` is on | Refuse startup at launch readiness check. |
| `HOD1` decryption failure / AAD mismatch / bad `key_id` | Log `LOG_LEVEL_ERROR` (no plaintext/ciphertext), treat row as invalid (`401` on handoff/state; `409` on IdP tokens). |
| `PostLoginHook` fails or times out | Under `OnFailure: "deny"` (default), abort login with `oidc_error=post_login_failed`; mint no JWT and store no IdP tokens. |
| `MCP.RequireAudience == true` and OIDC token has `aud_count == 0` or wrong `aud` | Return `401 Unauthorized` + `WWW-Authenticate`. Never accept empty `aud`. |
| `MCP.OidcAccountQueryRef` or `MCP.ConnectionPolicyQueryRef` returns 0 rows or SQL error | `403 Forbidden` (no rows / denied) or `503` (DB unreachable). Never proceed unbound. |
| `ClaimParams` configured and `#184` fails or returns 0/missing claim | Refuse request (`403` on MCP, `401`/`500` on login) — never mint or bind a zero/empty session claim. |
| `AccountProxy` path traversal (`..`, `%2e`, scheme, unexpected query) | `403 Forbidden` `{"error":"path_not_allowed"}`. |
| Replayed `state`, `handoff`, or back-channel logout `jti` | Rejected atomically across all pods (`401` for handoff, `oidc_error` for state, `400` for `jti`). |
| `API.JWTSecret` / `JWT_SECRET` unset or `< 32` bytes | Startup refuses when `API.RequireStrongJWTSecret: true`; logs `LOG_LEVEL_ALERT` when `OIDC_RP.StoreBackend == "database"`. |

**Security notes:**

- **CSRF / State binding:** `state` is 32 random bytes (base64url), stored only as SHA-256 hash in `oidc_rp_states`, single-use consumed in callback, bound to `provider` in both SQL `WHERE` and `HOD1` AAD.

- **RFC 8707 Resource Indicators & Audience Isolation:** MCP requires `aud` to match `MCP.Resource` exactly (`https://www.500nodes.com/amanapada/mcp`). Web client tokens (issued to the `amanapada` client, whose `aud` does not include the MCP resource) are rejected at MCP; MCP tokens are rejected by unrelated apps.

- **Token Logging Redaction:** Hydrogen must NEVER log `code`, `state`, `nonce`, `pkce_verifier`, `handoff`, `id_token`, `access_token`, `refresh_token`, `logout_token`, `pat_*`, or Hydrogen JWTs at any log level (including `LOG_LEVEL_DEBUG`). Ingress (Traefik) must redact query strings on `/api/auth/oidc/*` routes in access logs.

- **PKCE:** `S256` mandatory on all authorization code flows; disable `plain`, `implicit`, and `password` grants in Keycloak.

---

### S8. Acceptance Tests

Map every phase to Hydrogen's existing test layout (`tests/unity/src/{oidc,mcp}/`, `tests/test_10_unity.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_42_oidc_rp.sh`, `tests/test_47_mcp.sh`, `tests/test_73_argent_mcp.sh`, `tests/test_90_markdownlint.sh`).

#### S8.1 Unit Tests (Unity — `tests/test_10_unity.sh` + `tests/test_11_leaks_like_a_sieve.sh`)

1. `tests/unity/src/oidc/test_oidc_rp_crypto.c`: `HOD1` round-trip encrypt/decrypt, tampered tag rejection, tampered AAD (wrong purpose/provider/hash) rejection, wrong key_id rejection, `explicit_bzero` check.
2. `tests/unity/src/oidc/test_oidc_rp_store_db.c`: DB-backed state/handoff put/consume/replay/expiry/DB-down fail-closed (via `execute_auth_query` mock hook).
3. `tests/unity/src/oidc/test_oidc_rp_idp_tokens.c`: Upsert, read, CAS refresh win vs race-loss reread, `invalid_grant` delete + `409`, renew re-key (`#202`), logout delete (`#203`), `#020` account purge (`#204`).
4. `tests/unity/src/oidc/test_oidc_rp_account_proxy.c`: Exact path allowlist match, `..`/`%2e`/`://`/query-injection rejection (`403`), `MaxResponseBytes` cap (`502`).
5. `tests/unity/src/oidc/test_oidc_rp_post_login.c`: `QueryRef` vs `Script` mutual exclusion, `RequireEmailVerified` gate, `OnFailure: "deny"` vs `"continue"`, runs before `generate_jwt_with_oidc`.
6. `tests/unity/src/oidc/test_oidc_rp_backchannel.c`: All 9 OIDC Back-Channel Logout 1.0 validations (`nonce` present -> `400`, missing `events` -> `400`, replayed `jti` -> `400`, `sid`-based revoke, `sub`-only revoke).
7. `tests/unity/src/mcp/test_mcp_oauth21.c`: `mcp_prm_metadata_url` uses `Resource` path (not `cfg->Path`), `mcp_prm_build` emits `scopes_supported`, `mcp_auth_aud_contains` rejects `aud_count == 0` when `RequireAudience: true`, `StatelessSessions: true` accepts requests without `Mcp-Session-Id`, `mcp_try_pat` resolves `user_id` + `token_id` + `#184` session claims, `ConnectionPolicyQueryRef` allow (`200`) / deny (`403`, no `WWW-Authenticate`) / DB-down (`503`).

#### S8.2 Integration Tests (`tests/test_42_oidc_rp.sh`, `tests/test_47_mcp.sh`, `tests/test_73_argent_mcp.sh`)

1. **PRM & 401 Discovery:**

   ```bash
   curl -i -sS -X POST https://www.500nodes.com/amanapada/mcp
   # Expect: HTTP/2 401
   # Expect header: WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp"
   curl -i -sS https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp
   # Expect: HTTP/2 200, Content-Type: application/json (NOT 302 to oauth2-proxy)
   # Expect JSON: resource, authorization_servers, bearer_methods_supported=["header"], scopes_supported contains "amanapada:mcp"
   ```

2. **Audience & Scope Enforcement:**
   - Token with `aud` missing or set to web client -> `401` + `WWW-Authenticate`.
   - Token with valid `aud` but missing `amanapada:mcp` scope -> `401` + `error="insufficient_scope"`.
   - Valid token for user at the connection limit -> `403` `{"error":"connection_denied","reason":"replace_required","limit":1,"active":[...],"replace_url":"..."}` (no `WWW-Authenticate`; D6). Exceeding per-connection rate or concurrency -> `429` `{"error":"rate_limited",...}` with `Retry-After`, for both OAuth and PATs.
3. **Multi-Pod Handoff & Replay (live 5-pod cluster):**
   - Run 10+ OIDC logins where `POST /api/auth/oidc/handoff` strips any sticky cookie and is verified (via pod-name response header or VictoriaLogs) to hit a different pod than `/callback`. All 10 succeed (`200`).
   - Replay any consumed handoff code on any pod -> `401 {"success":false,"error":"handoff_invalid"}`.
   - Expired handoff (`sleep 65`) -> `401`.
   - Kill/restart the callback pod before redeem -> redeem still succeeds on another pod.
4. **Multi-Pod Stateless MCP:**
   - Send `initialize`, `tools/list`, and `tools/call` across pods with round-robin and no `Mcp-Session-Id` and no sticky cookies -> all `200`, zero `404 Unknown session`.
5. **Multi-Pod Refresh Rotation Race:**
   - Set short access-token TTL or trigger two simultaneous `POST /api/auth/oidc/account` calls on two pods right at expiry -> both return `200` with credentials JSON, and Keycloak receives only **one** refresh request (no reuse-detection revocation).
6. **Back-Channel Logout & Replay:**
   - End session in Keycloak Admin/Account Console -> Hydrogen receives `POST /api/auth/oidc/backchannel-logout` -> returns `200` -> previously valid Hydrogen JWT immediately returns `401` on Conduit and `AccountProxy`.
   - Replay the same `logout_token` -> `400 {"error":"invalid_request","error_description":"replayed_jti"}`.
7. **PAT Regression + Session Claims:**
   - `amanapada/mcp/verify-mcp-live.mjs` passes all checks (`44/44`) with PAT bound to its owner's `account_id` and `tree_id`.
   - Cross-tree `TREE_ID` argument on MCP tool call is refused under `RequiredAuthParams`.

---

### S9. Consumer: amanapada

Everything in this section belongs to `amanapada` (`/fvl/tnt/t-amanapada/` and `/mnt/extra/Projects/Andrew-Ancestry/amanapada`) and Garnet's cluster manifests — **none** of it goes into Hydrogen core.

#### S9.1 `hydrogen-amanapada.json` Additions

```json
{
  "API": {
    "JWTSecret": "${env.JWT_SECRET}",
    "RequireStrongJWTSecret": true
  },
  "Databases": {
    "Connections": [
      {
        "Name": "${env.AMANAPADA_DB_NAME}",
        "ClaimParams": {
          "ACCOUNT_ID": "user_id",
          "TREE_ID": "session.tree_id"
        },
        "RequiredAuthParams": ["ACCOUNT_ID", "TREE_ID"],
        "SessionClaimsQueryRef": 184,
        "BlobCell": "tree_id"
      }
    ]
  },
  "MCP": {
    "AcceptHydrogenJWT": true,
    "AcceptOidcRp": true,
    "AcceptOidcIdP": false,
    "Resource": "https://www.500nodes.com/amanapada/mcp",
    "MetadataUrl": "https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp",
    "RequiredScopes": ["amanapada:mcp"],
    "ScopesSupported": ["openid", "profile", "email", "amanapada:mcp"],
    "RequireAudience": true,
    "StatelessSessions": true,
    "ExemptPatFromClaims": false,
    "OidcAccountQueryRef": 0,
    "ConnectionPolicyQueryRef": 4652,
    "ConnectionMaxInFlight": 4,
    "ConnectionRatePerMinute": 120,
    "ConnectionRateBurst": 120,
    "ConnectionLimitScope": "account_client",
    "ConnectionReplaceUrl": "https://www.500nodes.com/amanapada/?mcp_connections=1"
  },
  "OIDC_RP": {
    "Enabled": true,
    "Database": "AMANAPADA",
    "StoreBackend": "database",
    "StoreEncryptionKey": "${env.HYDROGEN_OIDC_STORE_KEY}",
    "Providers": [
      {
        "Name": "500nodes",
        "AccountLinking": {
          "Strategy": "match_email_then_provision",
          "RequireEmailVerified": true,
          "ProvisionDefaults": { "Enabled": true, "Authorized": true }
        },
        "PostLoginHook": {
          "Script": "Amanapada.provision_tree",
          "RequireEmailVerified": true,
          "OnFailure": "deny",
          "TimeoutSeconds": 10
        },
        "IdpTokens": {
          "Store": true,
          "EncryptionKey": "${env.HYDROGEN_IDP_TOKEN_KEY}",
          "RefreshSkewSeconds": 30,
          "RefreshLockSeconds": 15
        },
        "AccountProxy": {
          "Enabled": true,
          "Path": "/api/auth/oidc/account",
          "AllowedPaths": [
            { "Method": "GET", "Path": "/realms/amanapada/account/credentials", "AllowQuery": false }
          ],
          "MaxResponseBytes": 65536,
          "TimeoutSeconds": 5
        },
        "BackchannelLogout": {
          "Enabled": true,
          "Path": "/api/auth/oidc/backchannel-logout",
          "JtiTtlSeconds": 3600,
          "MaxClockSkewSeconds": 60
        }
      }
    ]
  }
}
```

**Rollout gate on `AccountLinking.Strategy` (done):** **Note (2026-12-30, Amaranth).** `match_email_then_provision` with `ProvisionDefaults.Enabled: true` is live since 2026-12-30 01:17:40 PCT. The original gate read: keep `match_email_only` until `amanapada` session claims (migration `018`) and `npm run test:isolation` pass 100%, then flip to `match_email_then_provision` with `ProvisionDefaults.Enabled: true`.

#### S9.2 amanapada Migrations and QueryRefs

Existing state on 2026-12-29: migrations up to `017_auto_provision_free_tree.sql`; QueryRefs up to `4649` (next free is `4650`).

- **Migration `018_session_claims.sql`:** Enables `#184` (`SessionClaimsQueryRef`) returning `{ "tree_id": <active_tree_id> }` from `amanapada.accounts` / `amanapada.tree_members`, removes hardcoded account `1074` shortcuts (for example in QueryRef `4634` / `012_tree_plans.sql`), and adds `#020` revocation calls on role/membership removal.

- **Migration `020_mcp_connections.sql` (shifted from 019 after Blob Auth P5 took `019_blob_cells.sql` and QueryRef `4651`):**
  - Schema superseded by [D3](#d3-connections-per-account-q5-and-migration-020): connections are keyed `UNIQUE (account_id, token_kind, client_id)`, and there is no `expires_at`.
  - **QueryRef `4652` (`MCP.ConnectionPolicyQueryRef`):** Receives `ACCOUNT_ID`, `TOKEN_KIND`, `CLIENT_ID`, `SESSION_JSON`:
    1. Extracts `tree_id = (SESSION_JSON::jsonb ->> 'tree_id')::int`. Verifies active `amanapada.tree_members` row (`tree_id, account_id`) -> if missing, returns `allowed = 0, reason = 'no_membership'`.
    2. Reads `trees.plan` (`'free'` vs `'family_intro'` / paid) and `(trees.addons ->> 'agents')::int` (`012_tree_plans.sql`).
    3. Computes connection limit and expiry:
       - **`plan = 'free'`:** Base limit = `1` permanent connection + `addons.agents` (decided 2026-12-30; no trial).
       - **Paid (`plan <> 'free'`):** Permanent connections, base limit `2` permanent connections for the Family Intro Package (`family_intro`, decided 2026-12-30) + `addons.agents` ($10 add-ons stack). Keep the base per plan in a lookup, not hardcoded, so future tiers can differ.
    4. Checks `amanapada.mcp_connections` for `(tree_id, account_id, token_kind, client_id)`:
       - If existing row is revoked (`revoked_at IS NOT NULL`) -> `allowed = 0, reason = 'revoked'`.
       - If no row exists and active connections for the `account_id` (all trees, all token kinds) >= limit -> `allowed = 0, reason = 'replace_required'` (D6).
       - Otherwise inserts/updates `last_seen_at = NOW()` and returns `allowed = 1, reason = 'ok'`.
  - **QueryRef `4653`:** List the account's MCP connections for `(ACCOUNT_ID)` (for Family drawer UI).
  - **QueryRef `4654`:** Revoke one MCP connection (`SET revoked_at = NOW()`) for Curators / owners.

#### S9.3 amanapada Lua Changes

- **`mcp/lua/provision_tree.lua` (`Amanapada.provision_tree`):** Already exists and is idempotent under `SERIALIZABLE` + `trees.auto_provisioned_for` unique constraint. Update it to read `params.given_name or params.first_name` and `params.family_name` so it works identically whether called by Hydrogen's `PostLoginHook` (S5.2) or by the browser fallback.

- **`mcp/lua/Gate.lua`:**
  - Read `user_id = params._hydrogen.user_id`, `tree_id = params._hydrogen.session.tree_id`, and `auth_kind = params._hydrogen.auth_kind` (`"oidc_rp"`, `"pat"`, `"hydrogen_jwt"`).
  - Remove any tool-supplied `tree_id` override; reject if a tool argument passes a `tree_id` that differs from `params._hydrogen.session.tree_id`.
  - Look up role in `amanapada.tree_members` for `(tree_id, user_id)` (no hardcoded account shortcuts). Enforce Viewer (read-only), Member (contribute/propose), Curator (full tree management) at launch (Q6); a role refusal is a tool result `role_not_allowed`, not HTTP 403. See [D4](#d4-viewer-and-member-roles-on-mcp-at-launch-q6).
  - Audit every write in `amanapada.actions` with `actor_id = user_id` and `auth_mode = auth_kind`.

#### S9.4 amanapada Front-End Changes

- **`src/auth.js`:**
  - Keep `POST /api/auth/renew` on active-tree switch (already re-runs `#184`; now also preserves IdP tokens via `#202`).
  - Once Hydrogen's `OIDC_RP.StoreBackend: "database"` is live and verified across all 5 pods, remove the temporary v0.21.55 `credentials: 'same-origin'` sticky-cookie workaround on `POST /api/auth/oidc/handoff`.

- **`src/family-drawer.js` (Security section):**
  - Replace the placeholder `"Unknown"` status for Authenticator app, Passkeys, and Recovery codes by calling `POST /api/auth/oidc/account` with `{ "method": "GET", "path": "/realms/amanapada/account/credentials" }`.
  - Map Keycloak's credential types (`otp` -> Authenticator app, `webauthn-passwordless` / `webauthn` -> Passkeys, `recovery-authn-codes` -> Recovery codes) to live "Set up (N)" / "Not set up" badges.
  - On `409 {"error":"idp_session_expired"}`, show "Sign in again to view status" instead of an error.

#### S9.5 Infrastructure and Keycloak (Garnet + Ops)

- **5 unified Hydrogen pods:** Single Deployment of 5 replicas exposing both port `7000` (web/API) and port `7002` (MCP), identical config, readiness probes covering both ports, shared Kubernetes Secret holding `JWT_SECRET`, `HYDROGEN_OIDC_STORE_KEY`, and `HYDROGEN_IDP_TOKEN_KEY`.

- **Traefik IngressRoute (bypass `oauth2-proxy`):**
  1. `GET https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp` -> Hydrogen MCP port `7002`.
  2. `POST https://www.500nodes.com/amanapada/api/auth/oidc/backchannel-logout` -> Hydrogen web port `7000` (reachable from Keycloak).
  3. Rate limits on PRM, `AccountProxy`, `backchannel-logout`, and Keycloak DCR/token endpoints.
  4. Redact query strings on `/api/auth/oidc/*` in Traefik access logs.

- **Keycloak `amanapada` realm:** Disable PKCE `plain`, `implicit`, and `password` grants; create `amanapada:mcp` scope with `oidc-audience-mapper` -> `https://www.500nodes.com/amanapada/mcp`; configure constrained DCR policy (public clients, `S256`, localhost/HTTPS redirect allowlist, client cap + cleanup) and enable CIMD alongside it (D2); enable consent screen for MCP clients; set MCP access-token TTL to 5 min and refresh-token rotation with max reuse `0` and refresh-token family revocation on reuse (D6); confirm the `amanapada` client's access token has `account` / `view-profile` (or `manage-account`) audience/role for `GET /realms/amanapada/account/credentials`; configure Backchannel Logout URL on the `amanapada` client.

---

### S10. Gap Check and Blob Auth (P4/P5) Alignment

#### S10.1 Gaps Found in Code and Earlier Plan (Now Closed)

| # | Gap Found | Where Closed |
| --- | --- | --- |
| 1 | `mcp_auth_aud_contains()` (`src/mcp/mcp_auth.c:154`) returns `true` when `claims->aud_count == 0`, allowing audience-less tokens into MCP. | S1.1 (`MCP.RequireAudience`, default `true` for OIDC) + S4.2 + S7 + S8.1. |
| 2 | `mcp_prm_metadata_url()` (`src/mcp/mcp_auth.c:100`) appends `cfg->Path` (`/mcp`) instead of the path of `cfg->Resource` (`/amanapada/mcp`), producing the wrong RFC 9728 URL. | S1.1 (`MCP.MetadataUrl` / `MetadataPath`) + S4.1. |
| 3 | `mcp_prm_build()` (`src/mcp/mcp_prm.c`) omits `scopes_supported`, leaving MCP clients guessing which scope to request. | S1.1 (`MCP.ScopesSupported`) + S4.1. |
| 4 | `mcp_try_pat()` (`src/mcp/mcp_auth.c:524`) zeroes `user_id` and `session` and does not surface `token_id`, breaking both `#184` session claims and per-PAT connection policy. | S1.1 (`ExemptPatFromClaims`) + S3.4 + S5.3 + S6.6. |
| 5 | `oidc_rp_token.{c,h}` intentionally drops `refresh_token` and scrubs `access_token` before callback can store them. | S2.2 + S6.1 step 6 (surface tokens in `oidc_rp_token.c` when `IdpTokens.Store` is on; scrub immediately after encrypting). |
| 6 | `POST /api/auth/renew` rotates the Hydrogen JWT hash; without re-keying `oidc_rp_idp_tokens`, `AccountProxy` and `H.idp.request` would return `404` after the first silent renewal or tree switch. | S3.2 (`#202`) + S4.6 + S6.3. |
| 7 | Back-channel logout `jti` replay protection would fail across 5 pods if kept in memory. | S2.2 (`oidc_rp_logout_jtis`) + S3.3 (`#207`/`#208`) + S4.5. |
| 8 | `PostLoginHook` lacked `given_name` and `family_name` fields needed by `amanapada`'s `provision_tree.lua` for the starting person record. | S3.4 + S5.2 + S9.3. |
| 9 | Atomic single-use consume (`DELETE ... RETURNING`) is not supported uniformly across all 7 Acuranzo engines (MySQL, MSSQL, DB2 differ). | S3.1 per-engine SQL for all 7 engines. |
| 10 | Multi-pod Keycloak refresh-token rotation race could trigger reuse detection and kill the user's SSO session. | S2.2 (`token_version`, `refresh_owner`, `refresh_until_unix`) + S3.2 (`#200`/`#201`) + S6.7. |
| 11 | `ConnectionPolicyQueryRef` denial must return `403` without `WWW-Authenticate` (returning `401` causes OAuth MCP clients to infinite-loop on login). | S3.4 + S4.2. |
| 12 | `API.JWTSecret` / `JWT_SECRET` absent on live pods could silently split signing keys across replicas. | S1.3 (`API.RequireStrongJWTSecret`) + S7 + S9.1. |

#### S10.2 Alignment with `BLOB_AUTH_PLAN.md` (Phases 4 and 5)

- **Cell enforcement:** Blob Auth P3 enforces `session.<BlobCell>` (`tree_id`) on HTTP and `H.blob.*` calls. Because S5.3 / S6.5 / S6.6 bind both OAuth MCP and `pat_` MCP jobs to `user_id` and `session` from `#184`, MCP tools calling `H.blob.*` automatically run inside the account's active cell and fail closed if unbound.

- **Phase 4 (Usage and Quotas):** Blob Auth P4 adds `BlobCellQuotaQueryRef` and usage reporting. MCP tool uploads through `H.blob.*` go through the same shared upload path and therefore automatically enforce P4 quotas with zero extra OAuth code.

- **Phase 5 (`amanapada` Migration & Isolation):** `amanapada` should complete Blob Auth P5 and `npm run test:isolation` (including cross-family blob 404 checks) **before** flipping `OIDC_RP.Providers[0].AccountLinking.Strategy` from `match_email_only` to `match_email_then_provision`. **Note (2026-12-30, Amaranth).** Both are done: Blob Auth P5 passed isolation, and `match_email_then_provision` is live.

- **Acuranzo migration numbering:** Blob Auth P1–P3 used `acuranzo_1535`–`acuranzo_1543` and QueryRefs `#185`–`#191`. Check `elements/002-helium/acuranzo/migrations/` after Blob Auth P4 finishes and start OAuth 2.1's tables/queries at the next free numbers (`acuranzo_1544+`, `#192+` if P4 adds none).

---

### S11. Updated Ordering, Phase Table, and Definition of Done

| Phase | Scope | Depends On | Size | Exit Gate / Definition of Done |
| --- | --- | --- | --- | --- |
| **P0** | **Multi-Pod Readiness (A10.1, A10.2, A10.5):** `oidc_rp_crypto` (`HOD1`), `acuranzo_1544`–`1545` + `#192`–`#197` (7 engines), `OIDC_RP.StoreBackend: "database"`, `MCP.StatelessSessions: true`, `API.RequireStrongJWTSecret` | — | Medium | Unity (`test_10_unity.sh`, `test_11_leaks_like_a_sieve.sh`), `test_42_oidc_rp.sh`, `test_47_mcp.sh`; 10/10 cross-pod handoff redeems without sticky cookie, replay -> `401`, DB-down -> `503` (no memory fallback), stateless MCP across pods with zero `404`. |
| **P1** | **RFC 9728 PRM & 401 Discovery (Phase 1):** Fix `mcp_prm_metadata_url` to use `Resource` path, add `MetadataUrl`/`MetadataPath`/`ScopesSupported` to `config_mcp`, serve PRM on resource path, Traefik bypass of `oauth2-proxy` | — | Small | `curl POST /amanapada/mcp` -> `401` with exact `resource_metadata`; `curl GET /.well-known/oauth-protected-resource/amanapada/mcp` -> `200` JSON with `scopes_supported`. |
| **P2** | **Keycloak Realm & OAuth 2.1 Hygiene (Phase 2 + A7):** Disable `plain`/implicit/password, add `amanapada:mcp` scope + audience mapper, constrained DCR policy plus CIMD (D2; Garnet enabling `--features=cimd`, in progress), consent screen, 5-min MCP TTL, refresh rotation max-reuse `0` with family revocation on reuse (D6), Account API role check | — | Small | Discovery doc shows `S256` only; test token carries `aud: https://www.500nodes.com/amanapada/mcp` and `scope: amanapada:mcp`; Account API responds `200` with user access token. |
| **P3** | **Post-Login Hook (A2):** `PostLoginHook` config (`QueryRef` / `Script`, `RequireEmailVerified`, `OnFailure`, `TimeoutSeconds`), execution in `oidc_rp_callback.c` between `oidc_rp_link_resolve` and `generate_jwt_with_oidc` | P0 | Small | Unity + `test_42_oidc_rp.sh`: hook runs before `#184`, unverified email skipped, `OnFailure: "deny"` mints no JWT, idempotent on repeat login. |
| **P4** | **Server-Side IdP Tokens, CAS Refresh, Account Proxy & `H.idp.request` (A1):** `acuranzo_1546` + `#198`–`#206`, surface `access_token`/`refresh_token`/`sid` in `oidc_rp_token.c`, renew re-key (`#202`), logout/end-session/`#020` cleanup + RFC 7009 revoke, `POST /api/auth/oidc/account`, `H.idp.request` Lua API | P0 | Medium | Unity + `test_42_oidc_rp.sh`: allowlist enforcement (`403` on traversal), concurrent 2-pod refresh triggers 1 Keycloak refresh and 2x `200`, `invalid_grant` -> `409` + delete, renew preserves tokens. |
| **P5** | **MCP OAuth Account Binding, PAT Claims & Connection Policy (Phase 3 + A4 + A5 + A6):** Anti-sharing (D6, confirmed): `replace_required` response, `ConnectionMaxInFlight`, `ConnectionRatePerMinute`, `ConnectionRateBurst`, `ConnectionLimitScope`, `ConnectionReplaceUrl`, `429` with `Retry-After` for OAuth and PATs; fix `mcp_auth_aud_contains` (`RequireAudience`), `OidcAccountQueryRef` / built-in linker, `#184` binding for OIDC and PAT (`ExemptPatFromClaims: false`), surface PAT `token_id`, `ConnectionPolicyQueryRef` (`403` without `WWW-Authenticate`) | P0, P1, P2, Session Claims | Medium | Unity + `test_47_mcp.sh` + `test_73_argent_mcp.sh`: empty `aud` -> `401`, unmapped/denied -> `403`, PAT and OAuth both run with bound `user_id` + `session` + `BlobCell`; D7 tests 15 and 16 pass (D6 anti-sharing). |
| **P6** | **Back-Channel Logout (A3):** `acuranzo_1547` + `#207`–`#208`, `POST /api/auth/oidc/backchannel-logout`, all 9 OIDC Back-Channel Logout 1.0 checks, multi-pod `jti` replay guard, `sid` + `sub` revocation, Traefik route + Keycloak client config | P4 | Small | Unity + `test_42_oidc_rp.sh`: Keycloak console sign-out invalidates Hydrogen JWT immediately; replayed `logout_token` -> `400`. |
| **P7** | **Consumer Rollout (`amanapada` — Phase 4 + S9):** Migration `020` (OAuth 2.1 adds `020` / QueryRefs `4652`–`4654`; `018` took `4650`, `019` took `4651`; `018` and `019` are done), `Gate.lua` + `provision_tree.lua` updates, Security UI live credential badges, D6 replacement page and anti-sharing config for amanapada, remove `auth.js` sticky-cookie workaround, Garnet 5-pod unified deployment, `match_email_then_provision` already live since 2026-12-30 | P0–P6, Blob Auth P5 (done) | Medium | `npm run test:isolation` 100% pass; `verify-mcp-live.mjs` `44/44`; one-click Grok Bot / Cursor OAuth sign-in works across 5 pods; Security UI shows real TOTP/Passkey/Recovery status. |
| **P8** | **Docs and Full Regression (Phase 5):** Update `docs/H/core/configuration.md`, OIDC RP & MCP docs, Lua docs, and run full Hydrogen regression suite | P0–P6 | Small | `tests/test_00_all.sh` and `tests/test_90_markdownlint.sh` pass with zero errors. |

---

## Revisions (2026-12-30, Amaranth)

Reviewed on 2026 Dec 30 between 01:22 and 01:40 PCT against Philement HEAD `606235465` (which contains `3f45d9e5d`, "Session Supplemental and Blob Auth…"), the live Hydrogen build 1.0.0.2812, the live config `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json` (read only), amanapada v0.21.70 source, and live read-only HTTP probes. Backup of the plan before this revision: `/mnt/extra/backups/OAUTH_21_PLAN-20261230T0125PCT.md.bak`.

Andrew's goals, stated 2026 Dec 30 01:23 PCT, now drive the ordering and the tests:

1. **MCP must be stateless**, so any pod can serve any request. Top priority.
2. **Zero-touch onboarding.** amanapada must be listable in the Grok Bot connector directory, and a bot must be able to sign a new person up and be operational almost instantly: 401 with `resource_metadata`, PRM and Keycloak discovery, DCR, Keycloak sign-up or sign-in with email verification, automatic account plus Free tree on the first verified sign-in, a token that leads to the account and tree claims, and a first `tools/call` that succeeds on the new tree. No PAT copying, no admin approval, no tree selection for a single-tree user.

What changed in this revision:

- **Status of earlier work.** Session claims, the session claims supplement (G1, G2) and Blob Auth P5 are marked done, with commits. See [R1](#r1-what-is-done-verified-2026-dec-30).
- **Stale statements corrected in place** (each marked **Note (2026-12-30, Amaranth)**): the Phase 3 PAT note, the A4 PAT row, the S9.1 `ConnectionPolicyQueryRef: 4650` (wrong: 4650 is "Set Active Tree"; the policy query is 4652), the S9.1 and S10.2 rollout gates on `match_email_then_provision` (already live since 2026 Dec 30 01:17:40 PCT), P7's migration list and gate, and the Phase 1 note that `/amanapada/.well-known/oauth-protected-resource` returns "not found" (it now returns PRM from Hydrogen, but with an empty `authorization_servers`).
- **List numbering left as committed.** Phase 3 and S2.2 show items restarting at "1." after block quotes and code blocks; markdownlint (Test 90) accepts that, and renumbering it breaks Test 90, so it was not changed.
- **New sections** [R1](#r1-what-is-done-verified-2026-dec-30) to [R9](#r9-questions-for-andrew-2026-dec-30): verified state, blockers to zero-touch onboarding, the zero-touch walkthrough with exact HTTP exchanges, missing specifications (stateless MCP edge cases, MCP-path provisioning, tree selection, connection policy, revocation, discovery bodies, routing), directory requirements found in research, acceptance tests, the revised phase order, and new questions for Andrew.
- Where this revision and an earlier section disagree, **this revision wins**.

### R1. What is done (verified 2026 Dec 30)

| Item | State | Evidence |
| --- | --- | --- |
| Session claims (#184, `ClaimParams`, `RequiredAuthParams`) | Done | [`SESSION_CLAIMS_COMPLETE.md`](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md); amanapada migration `018_session_claims.sql` (#184, #4650 "Set Active Tree", `amanapada.account_active_tree`). |
| G1: MCP `pat_` tokens get `user_id` from `sub` and load #184 | Done | `3f45d9e5d`; `mcp_pat_bind_claims()` in `src/mcp/mcp_auth.c:532–596`; refusal is HTTP 403 `{"error":"connection_denied","reason":"session_claims_unavailable"}` (`mcp_http.c:522–524`). Live PAT `search_people` passed on 2026 Dec 30. |
| G2: batch `auth_queries` tolerate unused `RequiredAuthParams` | Done | `3f45d9e5d`; amanapada v0.21.69 re-enabled batching. |
| Blob Auth P5 for amanapada | Done | [`BLOB_AUTH_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md); migration `019_blob_cells.sql`; `BlobCell: "tree_id"`, `BlobCellQuotaQueryRef: 4651`; isolation 111/111 on 2026 Dec 30. |
| Auto-provisioning | Live | `AccountLinking.Strategy: "match_email_then_provision"`, `RequireEmailVerified: true`, `ProvisionDefaults { Enabled: true, Authorized: true }` in the live config; pods rolled 2026 Dec 30 01:17:40 PCT. Not yet exercised by a real new sign-up. |
| A10 multi-pod readiness (P0) | **Not started** | No `StatelessSessions` or `StoreBackend` anywhere in `src/`. `mcp_session.c:12` keeps an in-process list; `mcp_http.c:221–236` returns 404 `{"error":"session not found"}` for an unknown `Mcp-Session-Id`. `oidc_rp_handoff_store.c:75` and `oidc_rp_state.c:65` are process-global memory. |
| P1 discovery keys, P3 hook, P4 IdP tokens, P5 OAuth binding, P6 back-channel logout | **Not started** | None of `MetadataUrl`, `MetadataPath`, `ScopesSupported`, `RequireAudience`, `OidcAccountQueryRef`, `ConnectionPolicyQueryRef`, `ExemptPatFromClaims`, `PostLoginHook`, `IdpTokens`, `AccountProxy`, `BackchannelLogout` exists in `src/config/`. |

Numbering check: `elements/002-helium/acuranzo/migrations/` ends at `acuranzo_1543.lua`, so `acuranzo_1544`–`1564` and #192–#208 are still free. `amanapada/mcp/migrations/` ends at `019_blob_cells.sql` (016 is an unused gap, left alone), so **020** is next. amanapada QueryRefs in migrations reach 4651, so **4652** is next; 4652–4654 stay reserved for `mcp_connections`. `ConnectionPolicyQueryRef` is **4652**.

### R2. Blockers to zero-touch onboarding today

Live probes, 2026 Dec 30 about 01:24–01:26 PCT, read-only:

| # | Blocker | Evidence | Closed by |
| --- | --- | --- | --- |
| B1 | The 401 names a metadata URL that `oauth2-proxy` intercepts. | `POST /amanapada/mcp` without a token: `401`, `www-authenticate: Bearer realm="hydrogen-mcp", resource_metadata="https://www.500nodes.com/.well-known/oauth-protected-resource/mcp"`, body `{"error":"unauthorized"}`. That URL answers `302` to the `festival` realm sign-in. | P1 (`MetadataUrl` derived from `Resource`) plus the Traefik route in R4.6. |
| B2 | The RFC 9728 path for this resource is also intercepted. | `GET /.well-known/oauth-protected-resource/amanapada/mcp` answers `302` to `oauth2-proxy`. Clients that ignore the header and fall back to well-known URIs fail too. | Traefik route (R4.6). |
| B3 | The one reachable PRM names no authorization server. | `GET /amanapada/.well-known/oauth-protected-resource` returns `200` `{"resource":"https://www.500nodes.com/amanapada/mcp","bearer_methods_supported":["header"],"resource_signing_alg_values_supported":["HS256"],"authorization_servers":[]}`. `mcp_prm_build()` lists RP providers only when `MCP.AcceptOidcRp` is true, and live it is `false`. No `scopes_supported`, no CORS, no `Cache-Control`. | P1 + P5 config (`AcceptOidcRp: true`, `ScopesSupported`). |
| B4 | MCP does not accept Keycloak tokens. | Live `MCP.AcceptOidcRp: false`. | P5 config. |
| B5 | Keycloak tokens would not be bound to an account or session. | `mcp_auth_copy_oidc()` sets `user_id = 0`; `mcp_dispatch.c:312–320` binds a Lua job only when `auth->kind == MCP_AUTH_KIND_HYDROGEN_JWT`. | P5 (A5). |
| B6 | Tokens without `aud` pass. | `mcp_auth_aud_contains()` returns true when `aud_count == 0`. | P5 (`RequireAudience`). |
| B7 | A new person who signs up through an MCP client never gets a Free tree. | `Amanapada.provision_tree` is called by the browser after web sign-in (`src/main.js:1013–1072`). An MCP OAuth sign-in returns to the MCP client's redirect URI, not to amanapada, so the browser call never happens. S3.4 also says the built-in MCP linker "never auto-provision[s] during an MCP tool call", and there is no post-login hook. Result: #184 returns `{}`, and tool queries fail `RequiredAuthParams`. | R4.2 (MCP first-use provisioning). |
| B8 | MCP sessions live in one pod's memory. | `mcp_session.c:12`; unknown id gives 404. A client that keeps the `Mcp-Session-Id` from `initialize` fails when the next request lands on another pod. | P0 (`StatelessSessions`). |
| B9 | Keycloak is not ready for public MCP clients. | Realm discovery advertises `plain` and `S256`, `implicit` and `password`; `token_endpoint_auth_methods_supported` does not list `none`; `amanapada:mcp` is not in `scopes_supported`; `registration_endpoint` is advertised, but whether anonymous DCR is allowed and constrained is **unverified**. `client_id_metadata_document_supported` is not advertised. | P2. Garnet is being asked to enable CIMD (`--features=cimd`), in progress. |
| B10 | Connection limits are not enforced. | No `mcp_connections` table or policy query exists. | P7 (migration 020, 4652–4654) with P5. |
| B11 | Directory listing hygiene. | 5 of 27 tools lack `annotations.title` (`submit_claim`, `add_claim_evidence`, `list_claims`, `review_claim`, `get_revisions`). `OPTIONS` on `/amanapada/mcp` returns 405, and `GET` returns 405 `{"error":"method not allowed"}`. Browser-based clients that preflight would fail; server-side clients such as Grok Bot send no `Origin` and are unaffected (requests without `Origin` are allowed, `mcp_http.c:304`). | R6. |

Not blockers, but noted: `Gate.lua` comments (lines 104–105) still say PAT callers have no session; stale since G1. `Gate.authenticate` admits only researchers and curators, so a tree member with the Viewer or Member role who connects through OAuth is refused with a tool error. New owners are curators (`017_auto_provision_free_tree.sql:243–245`), so zero-touch sign-up is not affected; see question Q6.

### R3. Zero-touch onboarding walkthrough (target behaviour)

Preconditions: P0, P1, P2, P3, P5 and the amanapada part of P7 are live; 5 unified pods or the current 3 web + 1 MCP pods, either works once P0 is done. Values in `<...>` are placeholders. The client is any MCP client that follows the 2025-06-18 or 2025-11-25 authorization flow.

1. **Unauthenticated initialize.**

   ```http
   POST /amanapada/mcp HTTP/1.1
   Host: www.500nodes.com
   Content-Type: application/json
   Accept: application/json, text/event-stream

   {"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"example","version":"1"}}}
   ```

   ```http
   HTTP/1.1 401 Unauthorized
   Content-Type: application/json
   WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp", scope="amanapada:mcp offline_access"

   {"error":"unauthorized"}
   ```

   The `scope` parameter is added by `MCP.ChallengeScopes` (R4.5). No `Mcp-Session-Id` is issued.

2. **Protected Resource Metadata.**

   ```http
   GET /.well-known/oauth-protected-resource/amanapada/mcp HTTP/1.1
   Host: www.500nodes.com
   ```

   ```http
   HTTP/1.1 200 OK
   Content-Type: application/json
   Cache-Control: public, max-age=300
   Access-Control-Allow-Origin: *

   {"resource":"https://www.500nodes.com/amanapada/mcp","authorization_servers":["https://www.500passwords.com/realms/amanapada"],"bearer_methods_supported":["header"],"scopes_supported":["amanapada:mcp","offline_access"],"resource_signing_alg_values_supported":["RS256","HS256"]}
   ```

3. **Authorization server discovery.** The client requests `GET https://www.500passwords.com/realms/amanapada/.well-known/openid-configuration` (or `/.well-known/oauth-authorization-server/realms/amanapada`, RFC 8414 path insertion). It needs `authorization_endpoint`, `token_endpoint`, `registration_endpoint`, `S256` in `code_challenge_methods_supported`, and `none` in `token_endpoint_auth_methods_supported`.

4. **Client identification: CIMD, or Dynamic Client Registration for clients without CIMD (D2).**

   ```http
   POST /realms/amanapada/clients-registrations/openid-connect HTTP/1.1
   Host: www.500passwords.com
   Content-Type: application/json

   {"client_name":"Example MCP Client","redirect_uris":["https://client.example/callback"],"grant_types":["authorization_code","refresh_token"],"response_types":["code"],"token_endpoint_auth_method":"none"}
   ```

   ```http
   HTTP/1.1 201 Created

   {"client_id":"<dcr_client_id>","client_id_issued_at":<unix>,"redirect_uris":["https://client.example/callback"],"grant_types":["authorization_code","refresh_token"],"response_types":["code"],"token_endpoint_auth_method":"none", ...}
   ```

   Native clients may register `http://localhost:<port>/...` or `http://127.0.0.1:<port>/...`. A registration that asks for a secret-based method, `implicit` or `password` is refused by the realm policy with `400`.

5. **Authorization request.** The client opens the user's browser:

   ```http
   GET /realms/amanapada/protocol/openid-connect/auth?response_type=code&client_id=<dcr_client_id>&redirect_uri=<redirect>&code_challenge=<S256>&code_challenge_method=S256&state=<state>&scope=amanapada:mcp%20offline_access&resource=https%3A%2F%2Fwww.500nodes.com%2Famanapada%2Fmcp
   ```

   Keycloak shows the themed sign-in page with a **Register** link. A new person registers, receives the verification email, verifies, and returns. Keycloak then shows the consent screen naming the client and the `amanapada:mcp` scope. Keycloak redirects to `<redirect>?code=<code>&state=<state>&iss=https%3A%2F%2Fwww.500passwords.com%2Frealms%2Famanapada`.

6. **Token request.**

   ```http
   POST /realms/amanapada/protocol/openid-connect/token HTTP/1.1
   Content-Type: application/x-www-form-urlencoded

   grant_type=authorization_code&code=<code>&redirect_uri=<redirect>&client_id=<dcr_client_id>&code_verifier=<verifier>&resource=https%3A%2F%2Fwww.500nodes.com%2Famanapada%2Fmcp
   ```

   ```json
   {"access_token":"<rs256_jwt>","token_type":"Bearer","expires_in":300,"refresh_token":"<refresh>","scope":"amanapada:mcp offline_access"}
   ```

   The access token carries `iss = https://www.500passwords.com/realms/amanapada`, `sub = <keycloak user id>`, `aud` containing `https://www.500nodes.com/amanapada/mcp`, `azp = <dcr_client_id>`, `scope` containing `amanapada:mcp`, and `email`, `email_verified`, `given_name`, `family_name` (R4.2 explains why the last four are needed).

7. **Authenticated initialize and tools/list.** Any pod:

   ```http
   POST /amanapada/mcp HTTP/1.1
   Authorization: Bearer <rs256_jwt>
   Content-Type: application/json
   Accept: application/json, text/event-stream

   {"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"example","version":"1"}}}
   ```

   ```http
   HTTP/1.1 200 OK
   Content-Type: application/json

   {"jsonrpc":"2.0","id":1,"result":{"protocolVersion":"2025-06-18","capabilities":{"tools":{}},"serverInfo":{...}}}
   ```

   On this first authenticated request Hydrogen, on whichever pod receives it (R4.2): verifies the token; finds no `account_oidc_identities` row for `(iss, sub)`; links by verified email or creates the account; runs `Amanapada.provision_tree`, which creates the Free tree and makes the account its curator; loads #184, which returns `{"tree_id": <new tree>}`; runs 4652, which records the permanent connection; binds the Lua job. `tools/list` then returns the 27 tools.

8. **First tools/call.**

   ```http
   POST /amanapada/mcp HTTP/1.1
   Authorization: Bearer <rs256_jwt>
   Content-Type: application/json

   {"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"search_people","arguments":{"query":"a"}}}
   ```

   ```http
   HTTP/1.1 200 OK

   {"jsonrpc":"2.0","id":3,"result":{"content":[{"type":"text","text":"..."}],"structuredContent":{...},"isError":false}}
   ```

   The result is scoped to the new tree, which holds the person's own starting record. No tree argument is sent or needed.

9. **Later requests** may land on any pod, with or without an `Mcp-Session-Id` header. When the access token expires, the client refreshes at Keycloak and retries; an expired token gets the step 1 `401`.

Failure branches the client may see, all specified in S4.2 and R4.4:

- Unverified email, when the token carries `email_verified: false`: `403` `{"error":"connection_denied","reason":"email_unverified"}`.
- Connection revoked: `403` `{"error":"connection_denied","reason":"revoked"}`, no `WWW-Authenticate`.
- Connection limit reached: `403` with `reason: "replace_required"`, `limit`, `active` and `replace_url` (D6), no `WWW-Authenticate`.
- Per-connection rate or concurrency exceeded: `429` `{"error":"rate_limited",...}`, `Retry-After` (D6).
- Database unavailable: `503` `{"error":"auth_backend_unavailable"}`, `Retry-After: 5`.

### R4. Missing specifications

#### R4.1 Stateless MCP (P0, top priority)

S4.2 already defines the core. Add these exact rules:

- `MCP.StatelessSessions` (bool, default `false`). When `true`:
  - `initialize` never creates a session and never sends `Mcp-Session-Id`.
  - Every later `POST` is accepted whether or not it carries `Mcp-Session-Id`; a header value is ignored, never looked up, and never echoed. `mcp_session_resolve()` is not called, so `MCP_SESSION_UNKNOWN` (404), `MCP_SESSION_HIJACK` (401) and `MCP_SESSION_LIMIT` cannot occur.
  - `DELETE <MCP.Path>` returns `204 No Content` with or without the header (no-op).
  - `GET <MCP.Path>` keeps today's `405` (no server-initiated SSE stream). This is allowed by Streamable HTTP, where the GET stream is optional.
  - Notifications still return `202 Accepted`.
  - `MaxSessions` and `SessionIdleTimeoutSeconds` are ignored.
  - Authentication still runs on every request, before any of the above.
- Nothing in `Mcp.Server` or the amanapada tools may depend on `Mcp-Session-Id`. `params._hydrogen` keeps the session id field only when `StatelessSessions` is false; when true it is absent or empty, and Lua must not read it.
- Multi-pod correctness for MCP then rests only on the bearer token plus shared database state (PAT grants, #184 claims, policy rows). No per-pod cache may decide authorization.

#### R4.2 First use of a Keycloak token on MCP: account and Free tree (zero-touch)

The web callback hook (A2) does not run for MCP OAuth sign-ins, because Keycloak returns the browser to the MCP client. Provisioning must therefore also happen on the MCP request path.

New `MCP` keys:

| JSON Key | Type | Default | Validation | When absent (inert) |
| --- | --- | --- | --- | --- |
| `OidcProvisionOnFirstUse` | bool | `false` | If `true`, requires `AcceptOidcRp: true`, `MCP.Database`, and `OidcProvider` naming an enabled `OIDC_RP.Providers[]` entry. | MCP never creates or links accounts. An unmapped `(iss, sub)` is `403 account_not_found`. |
| `OidcProvider` | string | `""` | Must match `OIDC_RP.Providers[].Name`. | First RP provider whose `Issuer` equals the token `iss`. |
| `OidcRequireEmailVerified` | bool | `true` | Boolean. | A token whose `email_verified` is not `true` cannot link by email or provision: `403 email_unverified`. |

Behaviour for a verified Keycloak token when `OidcProvisionOnFirstUse: true`, in order, on any pod:

1. Verify signature, `iss`, `exp`, `aud` (`RequireAudience`), `RequiredScopes`. Failure: `401` as in S4.2.
2. Look up `(iss, sub)` in `account_oidc_identities`. Found: go to step 5.
3. Not found: run the same linker the web callback uses (`oidc_rp_link_resolve()`) with the provider's `AccountLinking` strategy and `RequireEmailVerified`, using `email`, `email_verified`, `given_name`, `family_name` from the access token. `match_email_then_provision` links a verified email to an existing account or creates one. Strategy refuses: `403 account_not_found`. This replaces the S3.4 sentence "never auto-provisioning during an MCP tool call" **only** when this key is true.
4. Run the provider's `PostLoginHook` (A2) exactly as the callback does, with `LINKED_NOW` / `PROVISIONED_NOW`, if configured and the verified-email gate passes. The hook is idempotent, so running it on both paths is safe. Hook failure with `OnFailure: "deny"`: `403` `{"error":"connection_denied","reason":"provisioning_failed"}`. With `"continue"`: log and proceed.
5. Also run the hook when the account exists but #184 returns `{}` (no tree), so an account created before this feature, or whose earlier provisioning failed, heals on its next MCP request. Skip when #184 returns a tree.
6. Load #184 for the account. Then `ConnectionPolicyQueryRef`. Then bind.

Concurrency: two pods may receive the first request of the same new user at once. The linker must rely on the unique `(iss, sub)` identity row (insert conflict means reread), and `provision_free_tree` is already idempotent under `SERIALIZABLE` with the unique `trees.auto_provisioned_for`. The result is one account and one tree.

Access-token claims: Keycloak puts `email` and profile claims in the ID token by default, not always in the access token. P2 must add protocol mappers on the `amanapada:mcp` scope (or on the DCR clients through a client registration policy) so the access token carries `email`, `email_verified`, `given_name` and `family_name`. Without them, a new user cannot be provisioned from MCP, and step 3 returns `403 account_not_found`. Add `email` and `email_verified` to the MCP copy of the OIDC claims if they are only in `user_data`.

Cost: steps 2–5 run only when the identity is unknown or the account has no tree. Known users cost one identity lookup plus #184 plus the policy query per request, which keeps MCP stateless.

#### R4.3 Tree selection for multi-tree users

- The MCP token never names a tree. Every request recomputes #184 for the account, so the tree is the account's stored active tree (`amanapada.account_active_tree`), else the researcher row's tree, else the lowest membership `tree_id`, else the account's own tree.
- A single-tree user therefore never selects anything.
- A multi-tree user changes the MCP tree by switching the active tree in the amanapada web app (QueryRef 4650). The next MCP request on any pod sees it, because #184 is read per request. No tool argument may choose a tree; `Gate.lua` already refuses a `params.tree_id` that differs from the session tree.
- Connection limits count per account (Q5, D3), so switching trees never starts a second connection for the same client.

#### R4.4 Connection policy and 403 shape (amanapada 4652)

Keep S3.4 and S9.2, with these corrections:

- `MCP.ConnectionPolicyQueryRef` for amanapada is **4652**, not 4650.
- The policy runs for `pat`, `oidc_rp` and `oidc_idp` tokens. It does **not** run for `hydrogen_jwt` MCP calls unless `MCP.ConnectionPolicyAppliesToHydrogenJWT: true` (bool, default `false`), so the web app's own JWT used at MCP is not counted as a connection.
- `CLIENT_ID` for OAuth is `azp`, falling back to `client_id`, from the verified token. `OIDCTokenClaims` already has both (`oidc/oidc_tokens.h:60–62`). For PATs it is the PAT `token_id`, which P5 must surface from `access_token_accept()`.
- 4652 must treat a researcher PAT by the researcher row's tree, which equals #184's tree for researchers.
- First request of a new `(account, kind, client)` inserts the row. All connections are permanent (D1).
- Denial is always HTTP `403`, no `WWW-Authenticate`, body `{"error":"connection_denied","reason":"<reason>"}`, with `reason` one of `account_not_found`, `account_disabled`, `email_unverified`, `provisioning_failed`, `session_claims_unavailable`, `no_membership`, `replace_required`, `revoked`, `policy_denied`. `replace_required` adds `limit`, `active` and `replace_url` (D6). Tool-level refusals after binding (role, permission) stay JSON-RPC results with `isError: true`, as today.

#### R4.5 Discovery bodies and headers (P1)

- `WWW-Authenticate` on every MCP `401`: `Bearer realm="hydrogen-mcp", resource_metadata="<MCP.MetadataUrl or derived from Resource>"`, plus `, scope="<MCP.ChallengeScopes joined by space>"` when `MCP.ChallengeScopes` is non-empty. `MCP.ChallengeScopes`: string array, default `[]`, max 16, each non-empty without whitespace.
- `resource_metadata` must be the public URL. Derivation uses the path of `MCP.Resource`, never `MCP.Path`.
- PRM is served on `/.well-known/oauth-protected-resource<path of Resource>`, on `/.well-known/oauth-protected-resource<MCP.Path>` (legacy), on `MCP.MetadataPath` if set, and, for compatibility with what is reachable today, keep `<app prefix>/.well-known/oauth-protected-resource` working if the web listener already serves it.
- PRM headers: `Content-Type: application/json`, `Cache-Control: public, max-age=300`, `Access-Control-Allow-Origin: *`. `OPTIONS` on PRM paths returns `204` with `Access-Control-Allow-Methods: GET, OPTIONS` and `Access-Control-Allow-Headers: *`.
- PRM body as in R3 step 2. `authorization_servers` must have at least one entry when `AcceptOidcRp` or `AcceptOidcIdP` is true; startup logs `LOG_LEVEL_ALERT` if it would be empty.
- `GET` on `<MCP.Path>` without a token returns `401` with the same `WWW-Authenticate` rather than `405`, because some clients probe with GET. `GET` with a valid token keeps `405`.

#### R4.6 Traefik and oauth2-proxy routing (Garnet)

Routes that must reach Hydrogen without `oauth2-proxy`, with a priority above the catch-all that sends `/.well-known/*` to `oauth2-proxy`:

1. "Host(`www.500nodes.com`) && Path(/.well-known/oauth-protected-resource/amanapada/mcp)" to the MCP port 7002 (Andrew's answer 3).
2. "Host(`www.500nodes.com`) && Path(/.well-known/oauth-protected-resource/mcp)" to port 7002, so the legacy header URL also works during rollout.
3. Keep `/amanapada/mcp` and `/amanapada/.well-known/oauth-protected-resource` as they are.
4. Later, P6: `/amanapada/api/auth/oidc/backchannel-logout` to port 7000, reachable from Keycloak.

After the 5-pod merge, routes 1–3 target the unified service. Rate limits as in S9.5.

#### R4.7 Revocation

- **PAT:** `POST /api/auth/tokens/revoke`; `access_token_accept()` checks the grant on every request, so the next request fails `401`.
- **OAuth client connection:** a curator or owner sets `revoked_at` through 4654; the next request gets `403 revoked`. Keep revoked rows, never delete them, so a revoked client stays revoked.
- **Keycloak session or consent removed:** the access token stays valid until `exp`; the 5-minute MCP access-token lifetime bounds this. Refresh then fails at Keycloak.
- **Membership removed or account disabled:** #184 returns `{}` or the policy returns `no_membership`; tool queries fail closed or the request gets `403`.
- **Back-channel logout (P6)** revokes Hydrogen web JWTs. It does not revoke Keycloak access tokens held by MCP clients; the short lifetime and the policy query cover MCP.

#### R4.8 Client registration: DCR and CIMD (superseded by D2)

The MCP authorization specification 2025-11-25 says authorization servers SHOULD support Client ID Metadata Documents and MAY support DCR. The 2026-07-28 revision deprecates DCR in favour of CIMD, keeping DCR for compatibility. The live realm does not advertise CIMD. Plan: ship DCR for v1 (Andrew's flow names DCR), and in P2 check whether the installed Keycloak supports CIMD; if it does, enable it alongside or instead of DCR only if Andrew agrees (Q4). Hydrogen needs no change for either, because it only verifies tokens.

### R5. Directory requirements (research, 2026 Dec 30)

- **MCP authorization spec** ([2025-11-25](https://modelcontextprotocol.io/specification/2025-11-25/basic/authorization)): MCP servers MUST implement RFC 9728 PRM; they MUST advertise it either in `WWW-Authenticate` `resource_metadata` on 401 or at a well-known URI (path-inserted or root). Clients MUST use the header URL when present, else try the path-inserted well-known URI, then the root. `authorization_servers` must contain at least one entry. Servers SHOULD include `scope` in the 401 challenge. Sources: the spec page above and the [2026-07-28 authorization tutorial](https://modelcontextprotocol.io/docs/2026-07-28/tutorials/security/authorization).
- **Streamable HTTP sessions** ([2025-11-25 transports](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports)): a server MAY assign `Mcp-Session-Id` at initialization. Not assigning one is allowed, so stateless MCP is spec-compliant.
- **Grok Bot / Cursor marketplace** ([submission form](https://x.ai/bot/marketplace/submit-a-plugin)): one form lists a plugin or MCP server for Grok Bot and Cursor (Grok "coming soon"). It asks for organization details and handle, MCP server URL, a square SVG or PNG logo on a background plate, optional website, description, testing instructions including test credentials, and acceptance of the Publisher Terms. Every submission is reviewed. The form publishes no technical review criteria. A third-party guide ([Alpic, 2026 Oct 23](https://alpic.ai/blog/how-to-publish-mcp-server-grok)) says the same and notes that xAI has not published review criteria or timelines. **Unverified:** any Grok Bot requirement beyond a public HTTPS Streamable HTTP endpoint and working OAuth.
- **Grok custom connectors** ([x.ai connectors docs](https://x.ai/docs/grok/connectors)): a custom MCP server must be reachable over the public internet; the user enters the URL and completes authentication.
- **Claude Connectors Directory**, used as a published example of typical directory criteria ([review checklist](https://claude.com/docs/connectors/building/review-criteria), [submission](https://claude.com/docs/connectors/building/submission)): OAuth 2.0 for authenticated services; every tool has a `title` and the applicable `readOnlyHint` or `destructiveHint`; tool names of 64 characters or fewer; separate read and write tools; actionable errors; public documentation and privacy policy. Treat these as likely expectations for other directories, not as confirmed Grok Bot rules.

### R6. Acceptance tests added 2026 Dec 30

Add to S8. Tests marked live run against `https://www.500nodes.com` after the relevant roll.

**Stateless MCP (P0):**

1. `initialize` with `StatelessSessions: true` returns 200 and no `Mcp-Session-Id` header.
2. `tools/list` and `tools/call` without `Mcp-Session-Id`: 200. With a random `Mcp-Session-Id`: 200. With an `Mcp-Session-Id` issued earlier by a stateful pod: 200.
3. `DELETE` with or without the header: 204.
4. Live, across pods with round-robin and no sticky cookie, PAT and OAuth: 50 requests, zero 404 `session not found`.
5. With `StatelessSessions` absent: behaviour unchanged (Unity regression).
6. Restart a pod during a client session: the next request succeeds on another pod without re-initialize.

**Discovery (P1):**

1. Live: unauthenticated `POST /amanapada/mcp` gives 401 with exactly `WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp", scope="amanapada:mcp offline_access"`.
2. Live: `GET /.well-known/oauth-protected-resource/amanapada/mcp` gives 200 JSON equal to R3 step 2, not 302. `GET /amanapada/.well-known/oauth-protected-resource` gives the same JSON.
3. `OPTIONS` on the PRM path gives 204 with CORS headers.
4. Unauthenticated `GET /amanapada/mcp` gives 401 with the same header.

**Zero-touch onboarding (P7 exit gate, live):**

1. Start from a fresh Keycloak user and a fresh MCP client registration. Run R3 steps 1–8 with `curl` or the MCP Inspector, sending successive requests without affinity so they reach different pods. Pass when: every discovery step returns the bodies in R3; DCR returns 201; the Keycloak pages are themed and require email verification; after the token is issued, the first authenticated request creates exactly one `accounts` row, one `account_oidc_identities` row, one tree with `auto_provisioned_for` set to that account, and one curator `tree_members` row; #184 returns that `tree_id`; `tools/list` returns 27 tools; `search_people` returns the new tree's starting person with `isError` not true; one `mcp_connections` row exists. No PAT, admin action or tree choice occurs anywhere.
2. Repeat the previous step with the same user from a second client: no new account or tree is created.
3. Two simultaneous first requests for one new user on two pods: one account, one tree.
4. A token with `email_verified: false` for an unknown subject: 403 `email_unverified`, and no account is created.
5. An existing web user who connects an MCP client: mapped to the same account and active tree, no new tree.
6. Sign up through the MCP client first, then sign in to the web app: the web app shows the same tree.
7. Limits: revoke through 4654: 403 `revoked`. Second distinct client on a Free account: 403 `replace_required`. See D7 for plan and add-on limits.
8. Multi-tree user: MCP uses the stored active tree; after switching in the web app, the next MCP request uses the new tree.
9. Existing researcher PAT: `verify-mcp-live.mjs` passes all checks, and the PAT is bound to its account and researcher tree.
10. Directory hygiene: every tool in `tools/list` has `annotations.title` and a `readOnlyHint` or `destructiveHint`.

### R7. Revised phase order

| Order | Phase | Why here |
| --- | --- | --- |
| 1 | **P0 Multi-pod readiness**: stateless MCP (R4.1), shared OIDC RP state and handoff stores, JWT secret check | Andrew's top priority; everything multi-pod depends on it. Start here. |
| 2 | **P1 Discovery**: `MetadataUrl` from `Resource`, `ScopesSupported`, `ChallengeScopes`, PRM headers, Traefik routes (R4.5, R4.6) | Unblocks B1–B3; small. |
| 3 | **P2 Keycloak**: `amanapada:mcp` scope with audience mapper and access-token claim mappers (R4.2), constrained DCR plus CIMD (D2; Garnet enabling CIMD, in progress), public clients, consent, 5-minute tokens, refresh rotation with family revocation (D6), PKCE `plain`/`implicit`/`password` off, CIMD check | Needed before any OAuth client can get a usable token. |
| 4 | **P3 Post-login hook** | Needed by R4.2 for MCP first use and for web sign-ins that never load the browser fallback. |
| 5 | **P5 MCP OAuth binding**: `RequireAudience`, account mapping, **MCP first-use provisioning (R4.2)**, #184 per request, PAT `token_id` and `auth_kind`, `ConnectionPolicyQueryRef`, dispatch binds OIDC kinds, **D6 anti-sharing** (confirmed) | Core of zero-touch onboarding. |
| 6 | **P7a amanapada consumer for MCP**: migration 020 and 4652–4654, D6 replacement page and limits config, `Gate.lua` updates, tool titles, config keys, live zero-touch tests (R6, zero-touch group) | Delivers goal 2. |
| 7 | **P4 Server-side IdP tokens and account proxy**, then **P6 Back-channel logout** | Security UI and logout; not needed for goals 1 or 2. |
| 8 | **P7b** Security UI badges, remove the `same-origin` handoff workaround after P0 is verified, 5 unified pods (Garnet) | After P0 and P4. |
| 9 | **P8 Docs and full regression** | Last. |

### R8. Phase table updates

- P7 no longer includes "flip `match_email_then_provision`": it is live.
- P7 exit gate adds the R6 zero-touch onboarding tests.
- P5 scope adds R4.2 and dispatch binding for `MCP_AUTH_KIND_OIDC_RP` / `OIDC_IDP`.

### R9. Questions for Andrew (2026 Dec 30)

Answered by Andrew on 2026-12-30, 01:33–01:38 PCT. See [Decisions (2026-12-30, Andrew, 01:33–01:38 PCT)](#decisions-2026-12-30-andrew-01330138-pct--amaranth).

1. **Q1. Phase order.** Decided 2026-12-30 (Andrew): start with P0. Yes.
2. **Q2. MCP first-use provisioning.** Decided 2026-12-30 (Andrew): yes, behind the off-by-default key.
3. **Q3. Scopes.** Decided 2026-12-30 (Andrew): yes, request `offline_access`.
4. **Q4. CIMD.** Decided 2026-12-30 (Andrew, 01:38 PCT): support both CIMD and DCR; keep DCR enabled and add CIMD alongside it. Registration happens in Keycloak, not Hydrogen.
5. **Q5. Connection counting across trees.** Decided 2026-12-30 (Andrew): count per account.
6. **Q6. Non-curator members.** Decided 2026-12-30 (Andrew): Viewer and Member roles can use MCP through OAuth at launch.
7. **Q7. Browser CORS on MCP.** Decided 2026-12-30 (Andrew): yes, as a small P1 item.
8. **Q8. Directory submission.** Decided 2026-12-30 (Andrew): yes, prepare it after the zero-touch test passes; submitting needs Andrew's approval.
9. **Anti-sharing.** Decided 2026-12-30 (Andrew, 01:45 PCT): confirmed; implement D6.

---

## Decisions (2026-12-30, Andrew, 01:33–01:38 PCT) — Amaranth

Andrew answered R9 and changed pricing between 01:33 and 01:35 PCT, then changed Q4 at 01:38 PCT, and confirmed the anti-sharing design (D6) at 01:45 PCT. Backup before recording the 01:45 PCT confirmation: `/mnt/extra/backups/OAUTH_21_PLAN-20261230T0146PCT.md.bak`. Backup of the plan before this revision: `/mnt/extra/backups/OAUTH_21_PLAN-20261230T0136PCT.md.bak`. **This section is authoritative.** Earlier text that disagrees with it has been corrected in place with a **Note (2026-12-30 decisions, Amaranth)**, or is superseded by the subsections below.

### D0. Decisions

| # | Question | Decided 2026-12-30 (Andrew) |
| --- | --- | --- |
| Q1 | Phase order | Start with **P0**. Yes. P0 (stateless MCP plus shared OIDC RP stores, no sticky routing) stays the top priority. |
| Q2 | First-use MCP provisioning behind an off-by-default key | Yes. `MCP.OidcProvisionOnFirstUse` as specified in R4.2; amanapada sets it to `true`. |
| Q3 | `offline_access` refresh tokens | Yes. Clients request `amanapada:mcp offline_access`; both are listed in `scopes_supported`. |
| Q4 | Client registration | **Support both CIMD and DCR.** Keep DCR enabled for current clients and add CIMD alongside it; neither is disabled. (This replaces the 01:33 "CIMD only" answer.) Client registration happens in Keycloak, not Hydrogen, so it does not affect Hydrogen statelessness. See D2. |
| Q5 | Connection counting | Count connections **per account**. Yes. See D3. |
| Q6 | Viewer and Member roles on MCP through OAuth | Yes, **at launch**, not after. See D4. |
| Q7 | CORS and `OPTIONS` on MCP | Yes, as a small P1 item. See D5. |
| Q8 | Directory submission | Prepare the Grok Bot directory submission after the zero-touch test passes. Yes. Submitting needs Andrew's approval. |
| Anti-sharing | MCP connection sharing | **Decided 2026-12-30 (Andrew, 01:45 PCT).** The whole anti-sharing design is confirmed and in scope: replacement flow, refresh-token rotation and family revocation, 5-minute access tokens, and per-connection rate and concurrency limits for OAuth and PATs. See [D6](#d6-anti-sharing-design--decided-2026-12-30-andrew-0145-pct). |
| Pricing | MCP connections | The Free tier's **1 MCP connection is permanently free** (no trial). The Family Intro Package includes **2 permanent MCP connections**. Each $10 "+1 Agent + MCP Package" add-on adds **1** connection. See D3. |

### D1. Pricing: permanent connections, no trial

- `amanapada.trees.plan` is `free` or `family_intro` (`012_tree_plans.sql`). `amanapada.trees.addons` is JSONB with keys `people`, `agents`, `photos`; `agents` counts "+1 Agent + MCP Package" add-ons, and the Family drawer says each "Adds 1 MCP connection to the family's allowance" (`src/family-drawer.js:93`). QueryRef 4651 reads plans the same way (`t.plan = 'family_intro'`, otherwise free) and guards addon values with `~ '^[0-9]+$'`.
- Allowed MCP connections for an account = base(plan) + agents, where base is **1** for `free` and **2** for `family_intro`. Keep the base in a small lookup (`amanapada.mcp_plan_limits(plan TEXT PRIMARY KEY, base_connections INT NOT NULL)` seeded with `('free', 1), ('family_intro', 2)`), so later tiers do not need code changes.
- The limit belongs to the tree whose plan pays for it: the tree in the account's #184 session claims for OAuth and Hydrogen-account callers, and the researcher row's tree for researcher PATs. The connection itself is keyed per account (D3).
- All connections are permanent. There is no trial, no trial expiry, and no `trial_expired` reason anywhere.
- Consumer follow-up (amanapada front end, not Hydrogen): **Done 2026 Dec 30.** amanapada v0.21.72 (commits `a843cc6` and `ce4fd35`) describes Free as 1 permanent MCP connection and the Family Intro Package as 2; each $10 add-on adds 1. The front-end agent limit for the Family Intro Package is also 2.

### D2. Client registration: CIMD and DCR, both in Keycloak

**Where it happens.** Registration is between the MCP client and Keycloak. Hydrogen never registers clients, never fetches client metadata, and stores nothing per client except the connection rows amanapada keeps in its own database. Hydrogen only verifies the resulting access token. So adding CIMD or keeping DCR changes nothing about Hydrogen's statelessness; P0 remains independent and first.

**Installed Keycloak (verified 2026 Dec 30 about 01:40 PCT, read-only).** The `t-500passwords` pod runs **Keycloak 26.8.2** (`kc.sh --version`; image `keycloak-500passwords:26.8.2-themes-13`). `org.keycloak.keycloak-services-26.8.2.jar` contains the CIMD classes (`org/keycloak/protocol/oauth2/cimd/...`, including `ClientIdMetadataDocumentExecutor` and `ClientIdUriSchemeCondition`). The deployment starts with `start --optimized` and sets no `KC_FEATURES`, and the realm discovery documents (`/.well-known/openid-configuration` and `/.well-known/oauth-authorization-server`) do **not** include `client_id_metadata_document_supported`. So: **native CIMD support is present in the installed version but not enabled (verified); whether it works end to end for amanapada is unverified until it is enabled and tested.** Keycloak documents CIMD as experimental, enabled with `--features=cimd` ([Keycloak MCP guide](https://www.keycloak.org/securing-apps/mcp-authz-server)). No newer Keycloak or Hydrogen-side CIMD front is needed.

**Enabling CIMD (P2, Garnet + ops).** **In progress (2026 Dec 30, 01:46 PCT):** Garnet is being asked to enable Keycloak CIMD with `--features=cimd`. Constrained DCR stays enabled. Not yet verified; remove this note only after discovery advertises `client_id_metadata_document_supported: true` and the CIMD acceptance test passes.

1. Rebuild or restart Keycloak with `--features=cimd` (or `KC_FEATURES=cimd`). Because the image starts `--optimized`, the feature must be included at image build time if the optimized build does not already contain it; verify after restart that discovery shows `"client_id_metadata_document_supported": true`.
2. Optional: `--features=resource-indicators` so the CIMD executor can honour the `resource` parameter and add the matching audience mapper. If it is not enabled, the `amanapada:mcp` scope's audience mapper (Phase 2) still puts `https://www.500nodes.com/amanapada/mcp` in `aud`.
3. Client policy profile `cimd-profile` with executor `client-id-metadata-document`:
   - Allow http scheme: OFF.
   - Trusted domains: must admit any directory client's metadata host. Whether the executor accepts `*` is **unverified**; test it. If it does not, list the known hosts (`claude.ai`, `claude.com`, `chatgpt.com`, `openai.com`, `cursor.com`, `grok.com`, `x.ai`, `vscode.dev`, `code.visualstudio.com`) and add hosts as directories add clients. Also include `127.0.0.1` and `localhost` only if metadata URLs of native clients use them (they normally do not).
   - Restrict same domain: OFF, because native clients such as VS Code use `http://127.0.0.1:<port>/...` redirects.
   - Required properties: `client_id`, `client_name`, `redirect_uris`.
   - Only Allow Confidential Client: OFF (MCP clients are public clients).
   - Accept Public Client with Confidential-only Grant Types: ON.
4. Client policy `cimd-policy` with condition `client-id-uri`: URI scheme `https`; trusted domains as above; associated profile `cimd-profile`.
5. Cache and size (SPI options, not in the Admin Console): defaults `min-cache-time=300`, `max-cache-time=259200`, `upper-limit-metadata-bytes=5000`. Keep the defaults unless a directory client's document is larger than 5 KB.

**How CIMD works.** The client's `client_id` is an HTTPS URL with a path, no query, fragment, user info, or dot segments. Keycloak fetches the JSON document at that URL, checks that its `client_id` equals the URL exactly, and requires `client_name` and `redirect_uris`. The `redirect_uri` in the authorization request must exactly match one of the document's `redirect_uris`, except that loopback redirects (`http://localhost` / `http://127.0.0.1`) may vary by port. Keycloak caches the document between the min and max cache times, honouring cache headers within those bounds. The issued access token carries `azp` equal to the CIMD URL, which is the connection's `client_id` (D3, D6).

**DCR stays enabled.** Keep the constrained anonymous DCR policy from Phase 2 (public clients, `S256`, `authorization_code` and `refresh_token` only, HTTPS plus loopback redirects, allowed scopes `openid`, `profile`, `email`, `offline_access`, `amanapada:mcp`, client cap and cleanup, Traefik rate limit). A DCR client's `azp` is its generated client id. Both kinds of client are counted and limited the same way.

**Walkthrough change (R3).** Step 3 expects discovery to advertise `client_id_metadata_document_supported: true` and `registration_endpoint`. Step 4 becomes: a CIMD-capable client skips registration and uses its metadata URL as `client_id`; a DCR client registers as R3 step 4 currently shows. Steps 5–6 use whichever `client_id` applies. Zero-touch test R6 must pass with both a CIMD client and a DCR client.

### D3. Connections per account (Q5) and migration 020

Migration `020_mcp_connections.sql` (QueryRefs 4652–4654) is redefined as follows:

```sql
CREATE TABLE IF NOT EXISTS amanapada.mcp_plan_limits (
  plan              TEXT PRIMARY KEY,
  base_connections  INT NOT NULL CHECK (base_connections >= 0)
);
INSERT INTO amanapada.mcp_plan_limits (plan, base_connections)
VALUES ('free', 1), ('family_intro', 2)
ON CONFLICT (plan) DO UPDATE SET base_connections = EXCLUDED.base_connections;

CREATE TABLE IF NOT EXISTS amanapada.mcp_connections (
  connection_id  BIGSERIAL PRIMARY KEY,
  account_id     INT NOT NULL,
  token_kind     TEXT NOT NULL CHECK (token_kind IN ('pat', 'oidc_rp', 'oidc_idp')),
  client_id      TEXT NOT NULL,          -- CIMD URL or DCR client id (azp); PAT token_id as text
  tree_id        INT NOT NULL,           -- tree whose plan paid at last use; informational for limits
  label          TEXT,
  created_at     TIMESTAMPTZ NOT NULL DEFAULT NOW(),
  revoked_at     TIMESTAMPTZ,
  replaced_by    BIGINT,                 -- set when replaced through the D6 replace flow
  last_seen_at   TIMESTAMPTZ,
  UNIQUE (account_id, token_kind, client_id)
);
CREATE INDEX IF NOT EXISTS idx_mcp_connections_acct ON amanapada.mcp_connections (account_id) WHERE revoked_at IS NULL;
```

`expires_at` is dropped from the design because every connection is permanent.

**QueryRef 4652 (`MCP.ConnectionPolicyQueryRef`)**, parameters `ACCOUNT_ID`, `TOKEN_KIND`, `CLIENT_ID`, `SESSION_JSON`:

1. `tree_id = (SESSION_JSON::jsonb ->> 'tree_id')::int`. For `TOKEN_KIND = 'pat'`, if the account has an enabled `amanapada.researchers` row, use that row's `tree_id`.
2. Membership: the account must be an enabled researcher of that tree, a `tree_members` row of that tree, or the tree's family account; otherwise `allowed = 0, reason = 'no_membership'`.
3. Limit: `SELECT COALESCE(l.base_connections, 1) + CASE WHEN COALESCE(t.addons->>'agents','') ~ '^[0-9]+$' THEN (t.addons->>'agents')::int ELSE 0 END FROM amanapada.trees t LEFT JOIN amanapada.mcp_plan_limits l ON l.plan = t.plan WHERE t.tree_id = :tree_id AND t.status = 1`. No row: `allowed = 0, reason = 'no_membership'`.
4. Existing row for `(ACCOUNT_ID, TOKEN_KIND, CLIENT_ID)`:
   - `revoked_at IS NOT NULL`: `allowed = 0, reason = 'revoked'`.
   - otherwise update `last_seen_at = NOW()`, `tree_id`, and return `allowed = 1, reason = 'ok'`.
5. No row: count active rows `WHERE account_id = ACCOUNT_ID AND revoked_at IS NULL` (all token kinds together, across trees). If count >= limit: return `allowed = 0, reason = 'replace_required'` with `limit_count`, `active_count` and `active_json` (D6). Otherwise insert the row and return `allowed = 1, reason = 'ok'`.
6. Run steps 4–5 in one transaction that locks the account's connection rows (`pg_advisory_xact_lock(ACCOUNT_ID)`), so two pods cannot both admit a new client past the limit.

**QueryRef 4653:** list the account's connections (`ACCOUNT_ID`), with `token_kind`, `client_id`, `label`, `tree_id`, `created_at`, `last_seen_at`, `revoked_at`, plus the computed limit and active count.

**QueryRef 4654:** revoke one connection of the caller (`ACCOUNT_ID`, `CONNECTION_ID`): `SET revoked_at = NOW()`. Revoked rows are kept so a revoked client stays revoked.

Downgrade or add-on removal: if the active count exceeds the new limit, existing connections keep working and new ones are offered replacement under D6 until the count is within the limit. Nothing is revoked automatically.

### D4. Viewer and Member roles on MCP at launch (Q6)

Role names: the web app's access levels are `casual`, `contributor`, `curator` (`src/access.js:23`). Andrew's "Viewer" is `casual` (read-only) and "Member" is `contributor` (may add). `tree_members.role` values are `curator`, `member`, `guest`, `researcher`.

**Effective role for the session tree**, computed in `Gate.lua` from server data only:

1. `curator` if the account is a site admin (`account_roles` role 3), has `tree_members.role = 'curator'` for the tree, or has `accessLevel = 'curator'` and the tree is its own.
2. Else `viewer` if `accessLevel = 'casual'`, or `tree_members.role = 'guest'`, or access is revoked (`accessRevoked = 'true'` gives no access at all: tool error `forbidden: caller access has been revoked`).
3. Else `member` (includes `tree_members.role = 'member'` and the default `contributor`).
4. Researcher PATs keep their per-permission settings unchanged.

**Tools by role** (27 tools):

| Role | Allowed tools | Behaviour |
| --- | --- | --- |
| Viewer (`casual`, `guest`) | `search_people`, `get_person`, `get_family`, `get_ancestors`, `get_descendants`, `get_pathway`, `get_longest_pathway`, `get_sources`, `get_stories`, `get_change_history`, `get_revisions`, `list_claims`, `get_research_queue`, `flag_anomaly` | Read-only, with living-person redaction as today. `flag_anomaly` only opens a review note for a curator, which Casual viewers may also do in the web app (`src/archive-panel.js:2154`). `list_claims` hides other authors' pending claims as it does for non-curators. |
| Member (`contributor`) | Everything Viewer has, plus `create_person` (provisional), `add_story`, `add_source`, `add_event`, `add_research_note`, `submit_claim`, `add_claim_evidence`, `propose_correction`, `withdraw_claim` (own claims only) | Adds become provisional or review items exactly as the web app does for Contributors; Members may not edit or delete existing content. |
| Member, refused | `update_person`, `update_relationship`, `update_story`, `review_claim` | Curator only, matching "may not edit or delete existing content". |
| Curator | All 27 tools | `review_claim` stays curator-only. |

**Enforcement.**

- `Gate.lua` `G.authenticate()` admits Viewer and Member callers (today it admits only researchers and curators) and returns `caller.role`. Each tool checks `caller.role` against the table before doing anything. `tools/list` stays the same for every role; refusal happens at call time.
- Session claims stay `{ tree_id }`. #184 is not changed, so Hydrogen and Blob cells are unaffected.
- Hydrogen does not know roles. It binds `user_id` and `session` and runs the connection policy; role checks are amanapada's.
- Living-person visibility for Viewers and Members follows the web app's rules for those levels; if the web app shows living people to signed-in family members, MCP does the same. Record the chosen rule in the Gate comment.

**Error shape.** A role refusal is a tool result, not an HTTP error, so the MCP client does not restart sign-in:

```json
{"jsonrpc":"2.0","id":7,"result":{"isError":true,"content":[{"type":"text","text":"forbidden: role_not_allowed: update_person requires Curator; your role is Member"}],"structuredContent":{"error":"role_not_allowed","tool":"update_person","role":"member","required_role":"curator"}}}
```

HTTP status stays `200`. Existing researcher permission refusals keep their current text.

### D5. CORS and OPTIONS on MCP (P1, Q7)

New optional `MCP` keys:

| JSON Key | Type | Default | Validation | When absent (inert) |
| --- | --- | --- | --- | --- |
| `CorsEnabled` | bool | `false` | Boolean. | No CORS headers; `OPTIONS` keeps returning 405. |
| `CorsAllowedOrigins` | string[] (max 32) | `[]` | Each `*` or an origin `https://host[:port]`. | With `CorsEnabled: true` and an empty list, no cross-origin browser is allowed. |

When enabled: `OPTIONS <MCP.Path>` returns `204` with `Access-Control-Allow-Origin` (the request origin if allowed, or `*`), `Access-Control-Allow-Methods: POST, GET, DELETE, OPTIONS`, `Access-Control-Allow-Headers: authorization, content-type, accept, mcp-session-id, mcp-protocol-version`, `Access-Control-Expose-Headers: www-authenticate, mcp-session-id, retry-after`, `Access-Control-Max-Age: 600`. The same `Access-Control-Allow-Origin` and expose headers are added to MCP `POST`/`GET`/`DELETE` responses, including 401, 403, 404 and 429. The existing `AllowedOrigins` origin check still applies to requests that carry `Origin`; add browser client origins there or the request is refused with 403 `origin rejected`. PRM keeps `Access-Control-Allow-Origin: *` (R4.5). amanapada sets `CorsEnabled: true`, `CorsAllowedOrigins: ["*"]`.

### D6. Anti-sharing design — Decided 2026-12-30 (Andrew, 01:45 PCT)

Written after Andrew asked at about 01:36 PCT whether MCP should be locked to the first agent, so that many models cannot share one connection. **Decided 2026-12-30 (Andrew, 01:45 PCT):** confirmed and in scope. A new client at the limit gets the replace flow below (`403 replace_required`).

- **Connection identity.** A connection is `(account_id, client_id)`. For OAuth, `client_id` is the token's `azp`: the CIMD URL for CIMD clients, the generated id for DCR clients. For PATs, `client_id` is the PAT `token_id`; each PAT counts as one connection.
- **Replace flow instead of an error.** A new client at the limit is not refused outright. 4652 returns `allowed = 0, reason = 'replace_required'`, and Hydrogen answers HTTP `403` with no `WWW-Authenticate`:

  ```json
  {"error":"connection_denied","reason":"replace_required","limit":1,"active":[{"connection_id":12,"label":"Claude","token_kind":"oidc_rp","last_seen_at":"2026-12-30T08:40:00Z"}],"replace_url":"https://www.500nodes.com/amanapada/?mcp_connections=1"}
  ```

  The person opens `replace_url` in the amanapada web app, signs in, and chooses which existing connection to revoke. 4654 revokes it and records `replaced_by`. The new client's next request inserts its row. Listing active connections for this body needs 4652 to return them; add columns `limit_count`, `active_count`, `active_json`.
- **Token hygiene (Keycloak).** Refresh-token rotation with max reuse 0 and revocation of the refresh-token family on reuse; MCP access tokens live 5 minutes. A copied refresh token therefore stops working as soon as either holder refreshes.
- **Per-connection rate and concurrency limits (Hydrogen).** Decided `MCP` keys (also listed in S1.1), all inert by default so other Hydrogen projects are unaffected:

| JSON Key | Type | Default | Validation | When absent (inert) |
| --- | --- | --- | --- | --- |
| `ConnectionMaxInFlight` | int | `0` | `0..64`; `0` disables. | No concurrency cap. |
| `ConnectionRatePerMinute` | int | `0` | `0..10000`; `0` disables. | No rate limit. |
| `ConnectionRateBurst` | int | `0` | `0..10000`; `0` means equal to `ConnectionRatePerMinute`. | Burst equals the per-minute rate. |
| `ConnectionLimitScope` | string | `"account_client"` | `"account_client"` or `"account"`. | Limits keyed by account plus client. |
| `ConnectionReplaceUrl` | string | `""` | `""` or an `https://` URL. | `replace_required` response omits `replace_url`. |

amanapada values (confirmed): `ConnectionMaxInFlight: 4`, `ConnectionRatePerMinute: 120`, `ConnectionRateBurst: 120`, `ConnectionLimitScope: "account_client"`, `ConnectionReplaceUrl: "https://www.500nodes.com/amanapada/?mcp_connections=1"`. Hydrogen reads the replacement URL from this key and never hard-codes the amanapada address.

- Key: `(account_id, token_kind, client_id)`, where `client_id` is `azp` for OAuth and PAT `token_id` for PATs. PATs get the same limits.
- Over the concurrency cap or the rate: HTTP `429 Too Many Requests`, `Retry-After: <seconds>` (at least 1), no `WWW-Authenticate`, body `{"error":"rate_limited","reason":"concurrency" | "rate","retry_after":<seconds>}`.
- Counting is per pod unless shared. With 5 pods a per-pod counter allows up to 5 times the limit. Use per-pod counters and document the per-pod behaviour, since the purpose is to discourage sharing, not exact metering. Database counters would add one write per request; a per-pod counter adds none.
- Limits apply after authentication and the connection policy, before dispatch. Statelessness is preserved if counters are per pod and advisory, or in the database; never in a session.

### D7. Acceptance tests added by these decisions

1. Free tree, first OAuth client: allowed, permanent (`expires_at` does not exist). Second distinct client on the same Free account: `403 replace_required` with the first connection in `active`.
2. Family Intro tree: two distinct clients allowed; a third gets `403 replace_required`.
3. One "+1 Agent + MCP Package" add-on raises the limit by 1 on either plan.
4. Same client used on two trees by one multi-tree account: one connection row, counted once.
5. Researcher PAT plus an OAuth client on a Free tree: together they count as 2, so the second gets `403 replace_required`.
6. Two pods admitting two new clients at once for an account with one slot left: exactly one is admitted; the other gets `403 replace_required`.
7. Revoked connection: `403 revoked`; reconnecting with the same client stays revoked.
8. CIMD client: discovery shows `client_id_metadata_document_supported: true`; authorization with `client_id=https://.../client-metadata.json` succeeds; mismatched `redirect_uri` is refused by Keycloak; `azp` equals the CIMD URL.
9. DCR client: registration still returns 201 and the flow completes.
10. Zero-touch walkthrough (R3) passes with a CIMD client and with a DCR client.
11. Viewer OAuth caller: each Viewer tool succeeds; each write tool returns the `role_not_allowed` tool error with HTTP 200.
12. Member OAuth caller: add tools create provisional or review items; `update_person`, `update_relationship`, `update_story`, `review_claim` return `role_not_allowed`.
13. Curator OAuth caller: all 27 tools are callable.
14. `OPTIONS /amanapada/mcp` with an allowed `Origin`: 204 with the CORS headers in D5. A 401 response carries `Access-Control-Expose-Headers` including `www-authenticate`.
15. Anti-sharing (D6, required): new client at the limit gets 403 `replace_required` with `active` and `replace_url`; after replacing, the new client succeeds and the replaced one gets `403 revoked`. Reusing an old refresh token revokes the family; MCP access tokens expire after 5 minutes. Five parallel calls on one connection: four proceed and the fifth gets 429 with `Retry-After`. 121 requests in a minute on one connection: 429 `rate_limited` with `Retry-After`. A PAT gets the same limits.
16. With the D6 limit keys absent or `0`, Hydrogen applies no per-connection rate or concurrency limit (inert defaults).

### D8. Phase order after these decisions

Unchanged at the top: **P0 first**. P1 adds D5 CORS. P2 enables CIMD alongside constrained DCR (D2) and sets refresh rotation with reuse detection and 5-minute MCP tokens. P5 adds first-use provisioning (Q2) and the D6 anti-sharing design (replacement response and per-connection limits; confirmed). P7a adds migration 020 as redefined in D3, the D6 replacement page and amanapada limit settings, Viewer and Member roles (D4), the pricing text fix (D1), and the D7 tests. P7c, after the zero-touch test passes: prepare the directory submission (Q8); submitting needs Andrew's approval.

## P0 closeout (2026-12-30)

### Status

Complete for the local exit gate on 2026-12-30. Variances below are waiting on a person or on a live cluster. The packet is handed over and has not been applied. Do not archive this plan: P1 and later phases are still open.

### Accomplished

- Shared OIDC RP state and handoff stores. `StoreBackend` defaults to `memory`. `database` requires `OIDC_RP.Database` and a 32-byte `StoreEncryptionKey`, or launch is No-Go. Payloads are HOD1-sealed. Each consume is one `DELETE ... RETURNING` (MySQL and MariaDB use a stored procedure). A database failure refuses login and does not fall back to memory. Expired rows are swept lazily, at most once every 60 seconds per pod, through QueryRefs #194 and #197.
- `MCP.StatelessSessions` defaults to `false`. When true, initialize does not create a session or send `Mcp-Session-Id`, later requests ignore that header, `DELETE` returns 204, and `GET` stays 405.
- `API.RequireStrongJWTSecret` defaults to `false`. When true and API is enabled, a secret containing `${`, equal to `default`, or shorter than 32 bytes is No-Go with `No-Go:   API.JWTSecret is shorter than 32 bytes`. A database store with the flag false logs an ALERT and still launches.
- Acuranzo packet, not applied: `acuranzo_1544.lua` and `acuranzo_1545.lua` (tables), `acuranzo_1548.lua` through `acuranzo_1553.lua` (QueryRefs #192–#197). Files 1546 and 1547 stay reserved. Luacheck and sqruff passed. SchemaTool was not run. Last reported APPLY remains 1543. The migration index in the Acuranzo README was left at 1543 on purpose.
- Payload archive regenerated (`payloads/payload.tar.br.enc`, gitignored). It was not applied to a database.

Local verification on 2026-12-30:

- `mkt`: exit 0, static-function gate passed, dead-code count 359 (`/tmp/mkt-oauth-p0.log`).
- `mkq` after the cppcheck scope narrowing: exit 0, dead-code count 359 (`/tmp/mkq-oauth-p0.log`).
- `mkp`: no issues in 2,380 files (`/tmp/mkp-oauth-p0b.log`).
- Test 10: 13,566/13,566, exit 0 (`/tmp/test10-oauth-p0.log`). That run was before the two-line variable-scope narrowing. `mkq` rebuilt Unity after the narrowing. Test 42, Test 47, Test 11, and `mkp` ran on that rebuild.
- Test 11: 6/6, direct leaks 0, indirect leaks 0 (`/tmp/test11-oauth-p0.log`).
- Test 42: 89/89 (`/tmp/test42-oauth-p0.log`).
- Test 47: 23/23, eight engines (`/tmp/test47-oauth-p0.log`).
- Focused Unity before the scope narrowing: `oidc_rp_crypto_test_roundtrip` 8/8, `oidc_rp_store_db_test_consume` 6/6, `config_oidc_rp_test_load_oidc_rp_config` 36/36, `mcp_http_test_handle_request` 29/29, `launch_api_test_check_api_launch_readiness` 2/2.

### Lessons learned

- MySQL 8 and MariaDB have no `DELETE ... RETURNING`. The consume for those engines is one `CALL` of a procedure created by the table migration. Unity mocks `execute_auth_query`, so that result set is unproven against a live server.
- Adding `MCPConfig` fields at the end leaves `ServiceMetrics` layout alone. Inserting a field before `origin_rejected` changes `sizeof(SystemMetrics)`.
- `oidc_rp` sources match the auth Unity mock branch, not the `/oidc/oidc_` branch.
- A command that ends with `echo EXIT:$?` reports tool exit 0. The log line is the real status.

### Handoff

- P1 is discovery and D5 CORS only. Do not add the P5 or D6 keys in that phase.
- Live P0 checks were not run from this box: ten cross-pod handoff redeems without a sticky cookie, replay to 401, database-down to 503 with no memory fallback, and stateless MCP across pods with zero 404. R6 stateless items 4 and 6 are the same gap.
- Someone must apply `acuranzo_1544.lua`, `acuranzo_1545.lua`, and `acuranzo_1548.lua` through `acuranzo_1553.lua`. Do not apply 1546 or 1547.
- `configuration.md` stays until P8.
- Next free Acuranzo file after this packet is 1554, which is reserved for a later phase. Next small QueryRef is #198.

### Working Log

- 2026-12-30: P0 implemented and the local exit commands above passed. Packet handed over, not applied. Live five-pod checks recorded as variance.

## P1 closeout (2026-12-30)

### Status

Complete for the local exit gate on 2026-12-30. Live discovery curls and the Traefik routes in R4.6 were not run from this box. Do not archive this plan: P2 and later phases are still open. `configuration.md` stays until P8.

### Accomplished

Discovery (R4.5) and D5 CORS, both off unless configured. No P5 or D6 keys were added. `mcp_auth_aud_contains` is unchanged.

- `MCP.MetadataUrl` empty derives `resource_metadata` from the path of `MCP.Resource`. `https://www.500nodes.com/amanapada/mcp` becomes `https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp`. A set `MetadataUrl` is used as written. An empty or unparseable resource still yields `/.well-known/oauth-protected-resource`.
- PRM matches the well-known suffix, that suffix plus `MCP.Path`, that suffix plus the resource path, and `MCP.MetadataPath` when set. A URL that ends in `/.well-known/oauth-protected-resource` matches, so an application prefix in front of the well-known segment is accepted without naming a project.
- `ScopesSupported` (max 16, default empty) is the PRM `scopes_supported` list. An empty list falls back to `RequiredScopes`. The field is omitted when the chosen list is empty. `ChallengeScopes` (max 16, default empty) is appended to `WWW-Authenticate` as `scope="..."` only when non-empty.
- PRM responses send `Content-Type: application/json`, `Cache-Control: public, max-age=300`, and `Access-Control-Allow-Origin: *`. `OPTIONS` on a PRM path returns 204 with `Allow-Methods: GET, OPTIONS` and `Allow-Headers: *`. Those PRM CORS headers are not the D5 list.
- `GET` on `MCP.Path` runs the same origin check and bearer validation as `POST`. Auth failure is 503, 403, or 401. Auth success, including `RequireJWT: false` with no token, stays 405 and creates no session.
- `CorsEnabled` defaults to false. `CorsAllowedOrigins` defaults to empty, max 32, each `*` or `https://host[:port]`. When enabled, `OPTIONS` on `MCP.Path` returns 204 and does not apply the `AllowedOrigins` refusal. Real `GET`, `POST`, and `DELETE` still refuse an `Origin` that is not in `AllowedOrigins`. Allow-Origin is the request origin when that origin is listed, otherwise `*` when the list contains `*`, otherwise no Allow-Origin header. Expose headers go out with that Allow-Origin. Preflight also sends methods `POST, GET, DELETE, OPTIONS`, the D5 allow-headers, and `Max-Age: 600`.
- Launch logs an ALERT, not a No-Go, when `AcceptOidcIdP` or `AcceptOidcRp` is on and the PRM issuer rules would leave `authorization_servers` empty: `MCP authorization_servers would be empty while OIDC acceptance is enabled`.

Local verification on 2026-12-30:

- `mkq` after the final `mcp_www_authenticate_value` rewrite: exit 0, dead-code count 359 (`/tmp/mkq-oauth-p1c.log`).
- `mkp` after that rewrite: no issues in 2,380 files (`/tmp/mkp-oauth-p1b.log`).
- Unity after that rewrite: `mcp_auth_test_validate_bearer` 48/48, `mcp_http_test_handle_request` 35/35 (`/tmp/mku-oauth-p1c.log`).
- Unity before that rewrite, same discovery and CORS behaviour: those two plus `mcp_prm_test` 11/11 and `config_mcp_test_load_mcp_config` 12/12 (`/tmp/mku-oauth-p1b.log`).
- Test 47 on the trial binary from the earlier P1 `mkq`: exit 0, eight engines (`/tmp/test47-oauth-p1.log`). The later rewrite does not change the HTTP contract Test 47 checks.

### Lessons learned

- `mcp_queue_owned` has to stay on the production PRM path. Building the PRM response beside it raised the dead-code count from 359 to 360.
- A 401 CORS case must also pass `AllowedOrigins`. D5 does not replace that check on real requests. The preflight skips it.
- cppcheck reported `if (scope)` as always false when the pointer was allocated in a nested block and tested again outside it. Formatting the header on the allocation path removed the second test.
- A command that ends with `echo EXIT:$?` reports tool exit 0. The log line is the real status.

### Handoff

- P2 is the Keycloak operator packet: CIMD alongside constrained DCR, trusted domains `*.domain` only, loopback redirect URIs, refresh rotation with max reuse 0, 5-minute MCP access tokens, and clients requesting `amanapada:mcp` and `offline_access`. Hydrogen does not register clients. Keycloak on `t-500passwords` was not changed from this box.
- Live R6 discovery items 1, 2, and 4, and D7 item 14 against `https://www.500nodes.com/amanapada/mcp`, were not run. D7 item 14 has a Unity stand-in on `MCP.Path`. R4.6 Traefik routes are ops.
- The live amanapada config was not edited. `CorsEnabled` and `CorsAllowedOrigins` stay at the inert defaults until that config sets them.
- Do not add P5 or D6 keys in a later edit of this phase.

### Working Log

- 2026-12-30: P1 discovery and D5 CORS implemented. Local Unity, Test 47, `mkq`, and `mkp` passed. Live discovery and Traefik recorded as variance.

## P2 operator packet (2026-12-30)

Hand this to the person who administers Keycloak on `t-500passwords`. Hydrogen does not register clients, does not fetch client metadata, and stores nothing per client. Do not change Hydrogen for this packet. Do not edit the live amanapada Hydrogen config. This packet was not applied.

Realm: `https://www.500passwords.com/realms/amanapada`.

Read-only `GET` of `/.well-known/openid-configuration` on 2026-12-30, after P1, already returned `client_id_metadata_document_supported: true` and `registration_endpoint`. The 01:40 observation that the flag was absent is earlier. Do not rebuild the image unless a later read shows the flag gone. `scopes_supported` does not yet include `amanapada:mcp`. `code_challenge_methods_supported` is still `plain` and `S256`. `grant_types_supported` still includes `implicit` and `password`. `offline_access` is already listed.

Trusted domains accept a pattern `*.domain` or one exact host. A pattern `*.claude.ai` matches `claude.ai` and any subdomain. A bare `*` matches a host whose name is the character `*`, so it trusts nothing useful and must not be entered. An empty list denies every host.

The executor checks the host of `client_id` and of every `redirect_uri`. Loopback redirects therefore need the exact hosts `localhost` and `127.0.0.1` on the executor list. They are not a wildcard. Leave Allow http scheme OFF. Keycloak's redirect check already permits `http://localhost` and `http://127.0.0.1` with any port. Restrict same domain stays OFF, because a directory `client_id` and a loopback redirect are different hosts.

### Leave the feature flag as it is

Discovery already advertises CIMD. Keep DCR. Optional `--features=resource-indicators` is not required: the `amanapada:mcp` audience mapper below puts `https://www.500nodes.com/amanapada/mcp` in `aud`. Leave the CIMD cache SPI at its defaults: `min-cache-time` 300, `max-cache-time` 259200, `upper-limit-metadata-bytes` 5000.

### Scope `amanapada:mcp`

Create an optional client scope named `amanapada:mcp`. Do not make it a realm default scope. The web client must not receive this audience unless it asks for the scope. Consent screen text should name the client and this scope. Clients request `amanapada:mcp` and `offline_access`.

Protocol mappers on that scope, all with the access-token claim enabled and the ID-token claim left off:

| Mapper | Type | Claim | Source |
| --- | --- | --- | --- |
| MCP audience | `oidc-audience-mapper` | `aud` | included custom audience `https://www.500nodes.com/amanapada/mcp` |
| email | `oidc-usermodel-property-mapper` | `email` | user property `email` |
| email verified | `oidc-usermodel-property-mapper` | `email_verified` | user property `emailVerified`, JSON type boolean |
| given name | `oidc-usermodel-property-mapper` | `given_name` | user property `firstName` |
| family name | `oidc-usermodel-property-mapper` | `family_name` | user property `lastName` |

The built-in `profile` and `email` scopes often put those claims on the ID token only. MCP provisioning reads the access token, so these mappers have to be on `amanapada:mcp`.

### CIMD profile and policy

Read the current client-policy profiles and policies first. Merge. Do not replace the documents.

Profile `cimd-profile`, executor `client-id-metadata-document`:

| Key | Value |
| --- | --- |
| `cimd-allow-http-scheme` | false |
| `cimd-allow-permitted-domains` | `*.claude.ai`, `*.claude.com`, `*.chatgpt.com`, `*.openai.com`, `*.cursor.com`, `*.grok.com`, `*.x.ai`, `*.vscode.dev`, `*.code.visualstudio.com`, `localhost`, `127.0.0.1` |
| `cimd-restrict-same-domain` | false |
| `cimd-required-properties` | `client_id`, `client_name`, `redirect_uris` |
| `only-allow-confidential-client` | false |
| `accept-public-client-with-confidential-client-only-grant` | true |

Add a directory by adding one `*.domain` entry. Do not add `*`.

Policy `cimd-policy`, enabled, condition `client-id-uri`:

| Key | Value |
| --- | --- |
| `client-id-uri-scheme` | `https` |
| `client-id-uri-allow-permitted-domains` | the same `*.domain` list, without `localhost` and without `127.0.0.1` |

Attach profile `cimd-profile`. The condition looks only at `client_id`, so loopback stays off that list. The executor list still has the loopback hosts, because it checks redirects.

### Constrained DCR

The registration endpoint is already public. Constrain it. Do not turn it off.

On the anonymous client-registration policy set:

- Trusted hosts: the same `*.domain` list plus exact `localhost` and `127.0.0.1`. No bare `*`. Client URIs must match. The host that sends the registration request does not have to match, or desktop clients cannot register.
- Allowed scopes: `openid`, `profile`, `email`, `offline_access`, `amanapada:mcp`.
- Public clients only (`token_endpoint_auth_method` `none`).
- PKCE method `S256`. Refuse `plain` for these clients. Leave `plain` in the realm discovery document so other clients in the realm are not broken.
- Grant types `authorization_code` and `refresh_token` only.
- Consent required.
- A client cap and a cleanup of unused dynamic clients. Pick the cap in the admin console. This packet does not choose a number.

### Token lifetime and refresh rotation

Do not set the realm access-token lifespan to 300 seconds until the existing web client has its own `access.token.lifespan` override copied from the current realm value. MCP clients, both CIMD and DCR, need `access.token.lifespan` `300`.

Realm settings for refresh tokens, which the web client in this realm also inherits: revoke refresh token on, max reuse `0`. That is the D6 family revocation. A copied refresh token stops working when either holder refreshes.

### Checks after the change

1. Discovery still has `client_id_metadata_document_supported` true and `registration_endpoint`.
2. `scopes_supported` contains `amanapada:mcp` and `offline_access`.
3. A CIMD `client_id` whose host is not on the `*.domain` list is refused.
4. A document that uses `http://127.0.0.1:<port>/...` or `http://localhost:<port>/...` as a redirect is accepted. A bare `*` is not what makes that work.
5. An issued access token has `aud` containing `https://www.500nodes.com/amanapada/mcp`, `azp` equal to the CIMD URL or the DCR client id, and `email`, `email_verified`, `given_name`, `family_name`.
6. Reusing an old refresh token revokes the family.
7. The existing web client's access token still lasts as long as it did before the realm lifespan was touched.
8. The web client's access token can call `GET /realms/amanapada/account/credentials` (`account` role `view-profile` or `manage-account`). That check was not run from this box.

### What Hydrogen can assert

Nothing in this phase. Hydrogen only verifies the access token later, in P5. No new Hydrogen test script belongs here.

## P2 closeout (2026-12-30)

### Status

The operator packet above is handed over. Keycloak admin settings were not changed from this box. Discovery was read, not written. Do not archive this plan.

### Accomplished

- Read-only discovery on `https://www.500passwords.com/realms/amanapada/.well-known/openid-configuration` shows CIMD already advertised and DCR's registration endpoint present. `amanapada:mcp` is not a scope yet. `plain`, `implicit`, and `password` are still advertised by the realm.
- The packet names the Keycloak 26.8.2 config keys, the `*.domain` rule, the loopback hosts, the access-token mappers, and the web-client lifespan guard.

### Lessons learned

- `cimd-allow-permitted-domains` is applied to redirect URIs as well as to `client_id`. Loopback has to be listed there as `localhost` and `127.0.0.1`. The `client-id-uri` condition does not need those two, because it only sees `client_id`.
- A bare `*` is not an allow-all in `checkTrustedDomain`. The matcher treats `*.domain` as the apex plus subdomains, and any other string as an exact host.
- Realm access-token lifespan is shared with the web client. Shorten MCP tokens with a client override, after copying the web client's current lifetime.

### Handoff

- Someone with Keycloak admin on the `amanapada` realm applies the packet. Hydrogen stays unchanged.
- P3 is the post-login hook in Hydrogen. It stays off unless a provider sets `QueryRef` or `Script`.

### Working Log

- 2026-12-30: P2 packet written from a read-only discovery fetch and the Keycloak 26.8.2 executor source. No admin change was made.

## P3 closeout (2026-12-30)

### Status

Complete for the local exit gate on 2026-12-30. The hook stays off unless a provider sets `QueryRef` or `Script`. A configured QueryRef and the live Lua script path were not run. Do not archive this plan: P5 and later phases are still open. No new Acuranzo file. `configuration.md` stays until P8.

### Accomplished

`OIDC_RP.Providers[].PostLoginHook` runs after role mapping and before the session JWT is minted. Defaults: `QueryRef` 0, `Script` empty, `RequireEmailVerified` true, `OnFailure` `deny`, `TimeoutSeconds` 10. The hook is disabled when both `QueryRef` is 0 and `Script` is empty. Load refuses a timeout outside 1..30, a negative QueryRef, an `OnFailure` other than `deny` or `continue`, and a provider that sets both `QueryRef` and `Script`.

- A QueryRef receives INTEGER `ACCOUNTID`, `EMAIL_VERIFIED`, `LINKED_NOW`, `PROVISIONED_NOW` and STRING `PROVIDER`, `ISS`, `SUB`, `EMAIL`, `PREFERRED_USERNAME`, `NAME`, `GIVEN_NAME`, `FAMILY_NAME`. Empty strings stand in for missing claims. Zero rows, a missing `ok`, or empty `data_json` is success. `ok` false or integer 0 is failure. A SQL error or unparseable `data_json` is failure.
- A script receives a params object with `_hydrogen.user_id`, `_hydrogen.database`, `_hydrogen.hook` `post_login`, and the same claim fields. Return 0 is success. `H.set_result_json` with `ok` false or 0 is failure. The script timeout is `TimeoutSeconds`, passed to both the job submit and the wait.
- `OnFailure` `continue` logs an ERROR and still mints. `deny` logs an ALERT and redirects with `oidc_error=post_login_failed`. `RequireEmailVerified` skips the hook with a DEBUG line when the ID token is not email-verified, and does not log the address.
- `account_info_t` gained trailing `oidc_linked_now` and `oidc_provisioned_now`. Email-link sets `oidc_linked_now` only when this pod created the identity row. Provision sets `oidc_provisioned_now` and `oidc_linked_now` from the identity insert. A fast-path `(iss, sub)` hit leaves both false. QueryRef #083 still inserts empty first and last name; the hook reads those claims from the ID token.
- `given_name` and `family_name` sit at the end of `OidcRpIdTokenClaims`, after `nbf`, and are scrubbed with the other PII fields.

Local verification on 2026-12-30:

- Unity: `oidc_rp_callback_test_helpers` 33/33, `config_oidc_rp_test_load_oidc_rp_config` 40/40, `oidc_rp_idtoken_test_validate` 27/27, `oidc_rp_link_email_test_resolve` 11/11, `oidc_rp_link_provision_test_resolve` 12/12, `oidc_rp_link_default_test_resolve` 14/14, `oidc_rp_link_internal_test_resolve` 33/33. Exit 0.
- `mkq`: exit 0, dead-code count 359. Every new function has a production caller.
- Test 42: 89/89, exit 0. That run used `hydrogen_debug` with the hook off, so it covers the feature-off path. It does not prove the hook runs inside `hydrogen_debug`.
- `mkp`: no issues in 2,380 files, exit 0.

### Lessons learned

- A helper that was briefly `static` had to be renamed `oidc_rp_post_login_nz` and declared in the header. It was not added to the static baseline.
- `given_name` and `family_name` belong at the end of `OidcRpIdTokenClaims`. Inserting them after `name` would move `currency`, `roles`, and `exp` for any stale object.
- The script seam has to be a production-referenced function pointer. A test-only runner is a new dead function.
- A command that ends with `echo EXIT:$?` reports tool exit 0. The log line is the real status.

### Handoff

- P5 is next: MCP OAuth account binding, first-use provisioning, and the D6 connection policy and per-pod limits. Those keys were not added in P3. Binding stays off unless the MCP config sets a query ref, provisioning, or a policy.
- The live script path and a configured QueryRef were not executed. `match_email_only` never creates an account, so a new Keycloak user never reaches the hook until an operator switches that provider. The live amanapada config was not edited.
- `hydrogen_debug` was not rebuilt after P3. A later Test 11 or a hook-on blackbox needs that rebuild.
- Do not write Acuranzo 1546, 1547, or 1554 for this hook. The QueryRef is operator-configured.

### Working Log

- 2026-12-30: P3 post-login hook implemented. Local Unity, `mkq` (359 dead), Test 42 on the feature-off `hydrogen_debug` path, and `mkp` passed. A configured QueryRef and the live script were not run.

## P5 closeout (2026-12-30)

### Status

Complete for the local exit gate on 2026-12-30. Binding, first-use provisioning, the connection policy, and the D6 per-pod limits stay off unless the MCP config sets them. Live D7 items 1–13 and 15, and the configured-on half of item 16, were not run. Do not archive this plan: P7a and later phases are still open. No new Acuranzo file. `configuration.md` stays until P8. The live amanapada config was not edited.

### Accomplished

MCP OAuth binding and D6 limits, both inert unless configured. Hydrogen stays project-agnostic: no tree, plan, or billing names, and no hard-coded replacement URL.

- New keys sit at the end of `MCPConfig`: `RequireAudience`, `OidcAccountQueryRef`, `ConnectionPolicyQueryRef`, `ConnectionMaxInFlight`, `ConnectionRatePerMinute`, `ConnectionRateBurst`, `ConnectionLimitScope`, `ConnectionReplaceUrl`, `ExemptPatFromClaims`, `OidcProvisionOnFirstUse`, `OidcProvider`, `OidcRequireEmailVerified` (default true), `ConnectionPolicyAppliesToHydrogenJWT`. Cleanup frees the three new strings. `RequireAudience` is derived after load when the JSON key is absent: true only when `AcceptOidcRp` or `AcceptOidcIdP` is on and `Resource` is non-empty. An explicit false stays false. The derived resource URL is not treated as `Resource` being set.
- Binding runs only when `Database` is set and at least one of `OidcAccountQueryRef` > 0, `OidcProvisionOnFirstUse`, `ConnectionPolicyQueryRef` > 0, or that database has `claim_param_count` > 0. A PAT still hits the policy when `ConnectionPolicyQueryRef` > 0. A Hydrogen JWT hits the policy only when `ConnectionPolicyAppliesToHydrogenJWT` is true and the query ref is positive, and only after `mcp_try_hydrogen` succeeds. An audience failure on a Hydrogen JWT still falls through to OIDC.
- `mcp_auth_aud_contains` returns true for an empty `aud` unless `RequireAudience` is set. A missing audience then is 401 on the existing audience path, with `WWW-Authenticate`.
- `OidcAccountQueryRef` 0 uses the built-in linker. A positive ref runs that query and does not fall through to provisioning. Zero rows are 403 `account_not_found`. `authorized` 0 is 403 `account_disabled`. A SQL error is 503 `auth_backend_unavailable` with `Retry-After: 5`. The account flag is copied out before the row is released.
- With provisioning off, the linker sees a shallow copy of the provider: `match_email_*` becomes match-email-only, and `provision_only` or `match_sub_only` becomes match-sub-only. The copy is not freed. `OidcRequireEmailVerified` is applied to the copy. The post-login hook still receives the original provider. A linker fast-path returns an existing account even when email is unverified. A miss that would link by email or provision becomes 403 `email_unverified` when that check is required and the strategy is not match-sub-only.
- With `OidcProvisionOnFirstUse`, the order is verify, lookup, linker, then `oidc_rp_post_login_hook`. A hook deny is 403 `provisioning_failed`. One heal runs when the account exists, provisioning is on, the hook has not run, and `jwt_session_load` returns READY with an empty object. A non-empty session is skipped. `JWT_SESSION_OFF` is not empty. `JWT_SESSION_FAILED` stays 403 `session_claims_unavailable`. A positive `OidcAccountQueryRef` skips the linker and the hook, and still loads the session and the policy. There is no Hydrogen-side lock.
- The policy query takes INTEGER `ACCOUNT_ID` and STRING `TOKEN_KIND` (`pat`, `oidc_rp`, `oidc_idp`, `hydrogen_jwt`), `CLIENT_ID`, and `SESSION_JSON`. Timeout is 5 seconds. Allowed is a row `allowed` of 1 or JSON true. Anything else is a deny. The reason is copied out before the row is released, and must be one of `account_not_found`, `account_disabled`, `email_unverified`, `provisioning_failed`, `session_claims_unavailable`, `no_membership`, `replace_required`, `revoked`, `policy_denied`. Zero rows are `policy_denied`. A SQL error is 503, never 401, and never `WWW-Authenticate`. `replace_required` copies `limit` and `active` and adds `replace_url` from config only when that string is non-empty.
- `McpAuthResult` gained `client_id`, `is_pat`, `pat_token_id`, `deny_reason`, `deny_limit`, `deny_active_json`, and `limit_held` at the end. Cleanup releases `limit_held` before freeing `client_id`. `access_token_accept` is a header macro. Production `mcp_try_pat` calls `access_token_accept_ex` when both hooks are NULL. The PAT HTTP exchange in `tokens.c` still calls `access_token_load`. A PAT with no claim parameters leaves `user_id` at 0.
- D6 limits are per pod, after auth and policy, before dispatch, and only on POST tool calls. GET that has already authenticated returns 405 and does not reserve a slot. DELETE does not reserve. The rate applies to PATs and OIDC kinds, and to a Hydrogen JWT only when `ConnectionPolicyAppliesToHydrogenJWT` is true. Zeros are no-ops. `user_id` <= 0 does not reserve. The slot table is 128 entries behind one mutex. A full table fails closed with 429 `concurrency` and `retry_after` 1. The body is `{"error":"rate_limited","reason":"concurrency"|"rate","retry_after":N}` plus `Retry-After`, with no `WWW-Authenticate`.
- Unauthenticated GET on `MCP.Path` is 401 with the same `WWW-Authenticate` as POST (R4.5, R6 discovery item 4). Authenticated GET stays 405. Test 47 version 1.6.0 matches that. The August 2026 check expected 405 with no token.

Local verification on 2026-12-30:

- Unity after the style fixes: `mcp_auth_test_validate_bearer` 57/57, `config_mcp_test_load_mcp_config` 13/13, `mcp_http_test_handle_request` 35/35 (`/tmp/mku-oauth-p5c.log`, exit 0). `test_limits_inert_concurrency_and_rate` passed, which is D7 item 16 with the keys at 0. `mcp_dispatch_test_submit_protocol` 18/18 and `tokens_store_test_queries` 6/6 passed on the same sources before those declaration-only edits (`/tmp/mku-oauth-p5b.log`, `/tmp/mku-oauth-p5-tokens.log`).
- `mkq` after the style fixes: exit 0, dead-code count 359 (`/tmp/mkq-oauth-p5b.log`). `access_token_accept` was not added to the dead-code baseline. `mcp_auth_set_pat_accept_hook` remains the one-line baseline entry. The new setter is called from `mcp_init_state`.
- `mkp` after the style fixes: no issues in 2,384 files (`/tmp/mkp-oauth-p5b.log`, exit 0).
- `mks` after the Test 47 edit: no issues in 224 shell files (`/tmp/mks-oauth-p5.log`, exit 0).
- Test 47 on the trial binary: 23/23, eight engines, 37 cases (SQLite 38), exit 0 (`/tmp/test47-oauth-p5b.log`). Binding keys are absent, so this is the feature-off path. Unauthenticated GET is 401. GET with the demo JWT is 405.
- Test 73 on the same trial binary: 22/22, eight engines, 320 cases each, exit 0 (`/tmp/test73-oauth-p5.log`). Argent does not enable the new keys.

### Lessons learned

- A policy reason and an `authorized` flag that pointed into a JSON row became garbage after `json_decref`. Copy them out first.
- A C wrapper around `access_token_accept_ex` raised the dead-code count from 359 to 360. A header macro kept the count at 359. Unity objects do not rebuild on a header-only change, so the tokens test object had to be removed before the next `mku`.
- Test 47's unauthenticated GET still expected 405. R4.5 and the P1 closeout already required 401 when bearer validation fails, and 405 only after auth succeeds. The Unity fixture with `RequireJWT` false still expects 405. The blackbox configs set `RequireJWT` true.
- Rate limiting belongs on POST only. A GET that returns 405 must not take a slot.
- A command that ends with `echo EXIT:$?` reports tool exit 0. The log line is the real status.

### Handoff

- P7a is next, in the amanapada tree: migration `020_mcp_connections.sql` and QueryRefs 4652–4654 as D3 defines them (no `expires_at`, no trial), `Gate.lua` admitting Viewer and Member (D4), `provision_tree.lua` reading given and family names, the D6 replacement page, the D6 limit keys in the amanapada config packet (not the live file), and removal of the `auth.js` sticky-cookie workaround. Five tools still need `annotations.title`: `submit_claim`, `add_claim_evidence`, `list_claims`, `review_claim`, `get_revisions`. Do not apply the migration. Do not edit the live amanapada Hydrogen config. Hydrogen must not gain the amanapada URL.
- D7 items 1–13 and 15 need a live realm, migration 020, and the limit keys turned on. They were not run. Item 14 was the P1 CORS check. Item 16's inert half passed in Unity. The configured-on half (4 in flight, 120 per minute) was not run.
- Test 10 was not re-run on this diff. The trial binary is `hydrogen`. `hydrogen_debug` is not in the project root.
- Do not write Acuranzo 1546, 1547, or 1554 for this phase. Connection policy for amanapada is QueryRefs 4652–4654.

### Working Log

- 2026-12-30: P5 MCP OAuth binding, first-use provisioning, and D6 per-pod limits implemented. Unity, `mkq` (359 dead), `mkp`, `mks`, Test 47, and Test 73 passed on the feature-off path. Live D7 items 1–13 and 15, and the configured-on half of item 16, were not run.

## P7a closeout (2026-12-30)

### Status

The amanapada source and the unapplied packets are in place. The live exit gate was not run: migration 020 was not applied, the live Hydrogen config was not edited, and the script rows were not redeployed. D7 items 1–13 and 15, R6, `npm run test:isolation`, and `verify-mcp-live.mjs` were not run. Do not archive this plan. P4, P6, P7b, P7c, and P8 are still open.

### Accomplished

- Migration packet `amanapada/mcp/migrations/020_mcp_connections.sql`, not applied. Tables `mcp_plan_limits` (free 1, family_intro 2) and `mcp_connections`. No `expires_at`. `replaced_by` is left null on revoke because the new client id is not known then. `token_kind` also allows `hydrogen_jwt` so a later flag does not fail the insert; `ConnectionPolicyAppliesToHydrogenJWT` stays false, so that kind is not counted. Unknown kind or a blank `client_id` returns `policy_denied` and inserts nothing. Steps 4–5 run inside `amanapada.mcp_connection_decide` under `pg_advisory_xact_lock`.
- QueryRef 4652 is internal (type 0) and takes `ACCOUNT_ID`, `TOKEN_KIND`, `CLIENT_ID`, `SESSION_JSON`. It does not mention `TREE_ID`. QueryRefs 4653 and 4654 are conduit (type 1). 4654 revokes only the caller's own live row.
- `Gate.lua` admits viewer and member on the session tree. Researchers keep their row permissions and skip the role table. Each of the 27 tools calls `G.allow_tool` after authenticate. A refusal is a tool result with `error` `role_not_allowed`. `tools/list` is unchanged. Signed-in family viewers and members have `read_living` allowed. `add_research_note` refuses only `denied`. `list_claims` hides other authors' proposed claims from viewers and members.
- `G.session_claims` prefers `_hydrogen.user_id`, then `sub`. `G.log_action` stamps `auth_mode` in the actions JSON. Revisions have no such column, and their snapshots are unchanged.
- `mcp_dispatch_build_params` adds `_hydrogen.user_id` when `auth->user_id` is positive and omits it when it is 0. An OIDC `sub` stays the IdP subject.
- `provision_tree.lua` accepts `given_name`, with `first_name` as the older alias. Five manifest tools gained `annotations.title`: Submit Claim, Add Claim Evidence, List Claims, Review Claim, Get Revisions.
- Replacement page `src/mcp-connections.js`, mounted from `src/main.js` only when the URL has `mcp_connections=1`. It lists through 4653 and revokes through 4654. `config.api.queries.mcp_connections` and `mcp_connection_revoke` can override those refs. The query string is left in place.
- Config packet `amanapada/mcp/hydrogen-mcp-oauth.packet.json`. `OidcProvider` is `REPLACE_WITH_ENABLED_OIDC_RP_PROVIDER_NAME`. `ConnectionReplaceUrl` is `https://www.500nodes.com/amanapada/?mcp_connections=1`. Hydrogen does not contain that URL. The live `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json` was not edited.
- The `auth.js` handoff call still uses `credentials: 'same-origin'`. The five-pod database store was not verified, so the sticky-cookie workaround stays.
- Security credential badges were not implemented. They still depend on P4.

Local checks on 2026-12-30:

- `luac -p` on `Gate.lua`, `provision_tree.lua`, and the 27 tool scripts passed.
- `node --check` on `src/mcp-connections.js`, `src/api.js`, and `src/main.js` passed. The manifest and the config packet parsed as JSON.
- `mku mcp_dispatch_test_submit_protocol`: 18/18, exit 0 (`/tmp/mku-oauth-p7a.log`). libgcov reported a checksum mismatch while overwriting the old `mcp_dispatch` profile data. The test result was still 18/18.
- `mkp`: no issues found in 2,384 files, exit 0 (`/tmp/mkp-oauth-p7a.log`). That run scanned the 2 changed C files.
- `mkq` was not re-run. The change adds no function. The previous dead-code count was 359.

### Lessons learned

- `params._hydrogen.sub` is the IdP subject for an OIDC token. The bound account id is `user_id`. Gate has to read `user_id` first, and Hydrogen has to put that field on the Lua params.
- QueryRef 4652 is an internal call. It must not name `TREE_ID`. The browser still sends `TREE_ID` on 4653 and 4654; an unused parameter on `auth_queries` warns and the item succeeds.
- `replaced_by` cannot be filled at revoke time. The column stays, and the revoke statement only sets `revoked_at`.

### Handoff

- Apply `020_mcp_connections.sql` by hand. Do not treat this closeout as an applied migration.
- Set `MCP.OidcProvider` in the packet to the enabled `OIDC_RP.Providers[].Name`, then merge that MCP object into the live config. Do not copy the packet's `note` field into the live file.
- Reload the Amanapada scripts from `mcp/lua` (`deploy-mcp.sh`) so Gate and the tools pick up viewer and member. That script was not run.
- Leave the sticky-cookie workaround until `OIDC_RP.StoreBackend` `database` is live on all five pods and a cross-pod handoff has been verified.
- P4 is still required for Security credential badges. P7b, P7c, and P8 were not started.
- D7 items 1–13 and 15, and R6, need the migration, the live config, and a realm. They were not run. Item 14 was the P1 CORS check. Item 16's inert half passed in the P5 Unity run. The configured-on half was not run.

### Working Log

- 2026-12-30: P7a amanapada MCP rollout written. Migration 020 and the Hydrogen config packet were not applied. Dispatch `user_id` Unity 18/18 and `mkp` passed. Live D7 items 1–13 and 15, R6, isolation, and `verify-mcp-live.mjs` were not run. The sticky-cookie workaround stays.

## Remaining work handoff (2026-12-30, Amaranth)

Written 2026-12-30 at about 06:06 PCT, after Andrew said at 06:01 PCT that he wants all OAuth work completed as soon as possible. Backup of the plan before this section: `/mnt/extra/backups/OAUTH_21_PLAN-20261230T0602PCT.md.bak`.

**Scope.** Every phase still open after the P7a rollout: P4, P6, P7b, P7c and P8 (part A); the deviations found live during the P7a rollout (part B); the sign-up abuse and email-uniqueness work that zero-touch MCP sign-up makes necessary (part C); and one ordered checklist from now to "plan complete and archived" (part D). Read part D for the order of work.

**State this section starts from (checked 2026-12-30 about 06:02 PCT, read-only):**

- Live Hydrogen is 1.0.0.2813 on 3 web pods plus 1 MCP pod. Migration 020 is applied, the MCP config is merged, and amanapada v0.21.82 (`e650ddd`) is committed.
- Live `MCP`: `AcceptOidcRp: true`, `StatelessSessions: true`, `OidcProvisionOnFirstUse: true`, `OidcProvider: "500nodes"`, `ConnectionPolicyQueryRef: 4652`, `ConnectionMaxInFlight: 4`, `ConnectionRatePerMinute: 120`, `ConnectionRateBurst: 120`, `ScopesSupported: ["openid","profile","email","amanapada:mcp","offline_access"]`, `ChallengeScopes: ["amanapada:mcp","offline_access"]`.
- Live `OIDC_RP` has **no** `StoreBackend`, so the state and handoff stores are still in pod memory. `src/auth.js` still sends the handoff redeem with `credentials: 'same-origin'`.
- Live `Scripting.WorkerCount` is **2**.
- Keycloak: `amanapada:mcp` scope live since 05:45 PCT; refresh-token rotation with reuse detection on since 05:50:13 PCT (`revokeRefreshToken: true`, `refreshTokenMaxReuse: 0`).
- Acuranzo files 1546 and 1547 are reserved and not written. The next free Acuranzo file is **1554**; the next small QueryRef is **#198**. amanapada migration `021_oidc_rp_stores.sql` (P0 stores, QueryRefs #192–#197) was applied at about 06:07 PCT, so **022** is next. 022 is now the P4 IdP token store mirror (written 2026-12-30, not applied); email keys move to **023** and the global brake to **024**. amanapada QueryRefs 4652–4654 are used by 020. This snapshot said the next free amanapada QueryRef was 4655. That band is now used through 4664. Amaranth assigns part C from the next free number at or after 4665.

**Rules for every item below.** Hydrogen stays project- and database-agnostic. Every new key is optional and inert at its default. No tree, plan, billing or amanapada name enters Hydrogen. Each item is tagged **[Hydrogen]**, **[amanapada]** or **[Operator/Garnet]**. No Python anywhere: shell, Node.js, Lua and SQL only.

### A. Open phases

#### A.1 P4 — Server-side IdP tokens, claim-before-refresh, account proxy, `H.idp.request` [Hydrogen; amanapada configures]

**Purpose.** Keep the Keycloak access and refresh tokens server-side, encrypted, so the Security badges (P7b) can read `GET /realms/amanapada/account/credentials`. Specification: A1, S1.2, S2.2 item 3, S3.2, S4.4, S4.6, S5.1, S6.7, S8.

**Rotation is live.** Refresh-token rotation with reuse detection has been on in the amanapada realm since 05:50:13 PCT. A refresh that presents an already-rotated refresh token is rejected and ends that session, including the stored tokens. Therefore **a refresh must claim the stored row before calling Keycloak**, exactly as S6.7 says: `#200` compare-and-swap on `token_version` and lease; only the winner calls the token endpoint; losers reread `#199`. No code path may refresh without holding the claim, including `H.idp.request`, the account proxy, and any retry after a timeout.

**Config keys (all inert by default), from S1.2:**

| Key | Default |
| --- | --- |
| `OIDC_RP.StoreEncryptionKey` | `""` |
| `OIDC_RP.Providers[].IdpTokens.Store` | `false` |
| `OIDC_RP.Providers[].IdpTokens.EncryptionKey` | `""` (falls back to `StoreEncryptionKey`) |
| `OIDC_RP.Providers[].IdpTokens.RefreshSkewSeconds` | `30` |
| `OIDC_RP.Providers[].IdpTokens.RefreshLockSeconds` | `15` |
| `OIDC_RP.Providers[].AccountProxy.Enabled` | `false` |
| `OIDC_RP.Providers[].AccountProxy.Path` | `"/api/auth/oidc/account"` |
| `OIDC_RP.Providers[].AccountProxy.AllowedPaths` | `[]` |
| `OIDC_RP.Providers[].AccountProxy.MaxResponseBytes` | `65536` |
| `OIDC_RP.Providers[].AccountProxy.TimeoutSeconds` | `5` |

Launch is No-Go if `IdpTokens.Store` is true and neither key decodes to 32 bytes, or if `AccountProxy.Enabled` is true without `IdpTokens.Store` or with an empty allowlist.

**Migrations and QueryRefs.** Table `oidc_rp_idp_tokens`: `acuranzo_1546.lua` (reserved). Queries, as S2.1 assigns them, starting at the next free file 1554 and QueryRef #198:

| File | QueryRef | Query |
| --- | --- | --- |
| `acuranzo_1554.lua` | #198 | Upsert IdP Tokens |
| `acuranzo_1555.lua` | #199 | Read IdP Tokens |
| `acuranzo_1556.lua` | #200 | Claim IdP Token Refresh |
| `acuranzo_1557.lua` | #201 | Commit IdP Token Refresh |
| `acuranzo_1558.lua` | #202 | Rekey IdP Tokens. Sets `payload_enc` uncast in the same UPDATE, because the HOD1 AAD includes `jwt_hash` |
| `acuranzo_1559.lua` | #203 | Delete IdP Tokens by JWT |
| `acuranzo_1560.lua` | #204 | Delete IdP Tokens by Account |
| `acuranzo_1561.lua` | #205 | Find JWTs by IdP SID |
| `acuranzo_1562.lua` | #206 | Sweep IdP Tokens |

All 7 engines, HOD1 encryption with purpose `"idp_tokens"`, database time for every comparison. Parameters and SQL are exactly S3.2. If anything else takes 1554 first, shift these files up contiguously and keep the `#define` constants in sync; the QueryRefs #198–#206 stay as reserved.

**Contracts.**

- Callback: when `Store` is true, `oidc_rp_token.c` surfaces `access_token`, `refresh_token`, `expires_in`, `refresh_expires_in`; the callback extracts `sid` from the id token, encrypts `{"access_token":...,"refresh_token":...}`, and upserts #198 keyed by SHA-256 of the Hydrogen JWT. Tokens are scrubbed right after encryption.
- `POST /api/auth/oidc/account`: S4.4. Status codes: 200 upstream OK, 400 malformed JSON, 401 bad Hydrogen JWT, 403 `path_not_allowed`, 404 proxy disabled or no stored row, 409 `idp_session_expired`, 502 upstream error or `upstream_response_too_large`, 504 upstream timeout. `Cache-Control: no-store`. Never returns an IdP token.
- Refresh failure: `invalid_grant` or no refresh token deletes the row (#203) and returns 409 `{"error":"idp_session_expired"}`. A transient error leaves the lease until `refresh_until` and returns 502/504. There is no lease-release QueryRef. If #201 affects 0 rows, the caller rereads #199 once: a newer version with fresh access is used; a missing row is 409.
- `H.idp.request(method, path [, opts])`: S5.1, error codes `unbound_session`, `not_configured`, `path_not_allowed`, `no_idp_token`, `idp_session_expired`, `upstream_timeout`, `upstream_too_large`, `upstream_error`.
- Renew rekeys (#202) before revoking the old JWT. The same UPDATE reseals `payload_enc` under the new hash. Open or seal failure returns 500 and does not move the row. Logout and end-session call `delete_jwt_from_storage`, which deletes the IdP row for that JWT (#203) and best-effort revokes the refresh token (3 s). #204 is not called on that path. #020 has no C caller. #205 is SQL only until P6. Expiry sweep #206 runs at most once a minute.

**Logging.** Never log tokens. Log provider, account id, `token_version`, claim won/lost, and upstream status only.

**Consumer walkthrough [amanapada].** Add to the live config, after the keys are shared in the secret: `IdpTokens.Store: true`, `IdpTokens.EncryptionKey: "${env.HYDROGEN_IDP_TOKEN_KEY}"`, `RefreshSkewSeconds: 30`, `RefreshLockSeconds: 15`, and `AccountProxy` as in S9.1 with the single allowed path `GET /realms/amanapada/account/credentials`. Garnet adds `HYDROGEN_IDP_TOKEN_KEY` to the shared secret and confirms the `amanapada` web client's access token can call the Account API (`account` role `view-profile` or `manage-account`). Apply 1546 and 1554–1562, then roll.

**Tests.** Unity `test_oidc_rp_idp_tokens.c` and `test_oidc_rp_account_proxy.c` (S8.1 items 3–4), plus: a loser never calls the token endpoint; a lease that expires is reclaimable; feature off leaves the callback unchanged. Integration `test_42_oidc_rp.sh`: allowlist traversal 403; two simultaneous proxy calls at expiry give two 200 and exactly one Keycloak refresh; `invalid_grant` gives 409 and deletes; renew preserves tokens; logout deletes and revokes. Leak test 11 clean.

**Exit gate.** Those tests pass; live, a signed-in user gets 200 from the proxy with credentials JSON; with `Store` off on another deployment, nothing changes.

**Hydrogen (2026-12-30).** The store, claim-before-refresh, account proxy, and `H.idp.request` are in the tree. They stay inert unless `IdpTokens.Store` is set, and the proxy also needs `AccountProxy.Enabled` plus at least one `AllowedPaths` entry. `acuranzo_1546.lua` and `acuranzo_1554.lua`–`acuranzo_1562.lua` passed luacheck, and the rendered SQL on all eight engines has no unsubstituted macros. #202's UPDATE assigns `payload_enc = :PAYLOAD_ENC` uncast. The packet is not applied. SchemaTool was not run. Unity `oidc_rp_idp_test_store` is 12/12 and `oidc_rp_account_test_proxy` is 8/8. The dead-code count stayed 359. Test 91 reported no issues. `test_42_oidc_rp.sh` was not run. Section D step 7's apply and the live Account API check are still open. Step 4 stays open for B3, B5, and B6.

#### A.2 P6 — Back-channel logout [Hydrogen; Operator/Garnet routes and client setting]

Specification: A3, S1.2, S2.2 item 4, S3.3, S4.5, S6.4, S8.

**Config.** `OIDC_RP.Providers[].BackchannelLogout.Enabled` (default `false`; true requires `OIDC_RP.Database`), `Path` (default `"/api/auth/oidc/backchannel-logout"`), `JtiTtlSeconds` (default `3600`, 60..86400), `MaxClockSkewSeconds` (default `60`, 0..300).

**Migrations.** Table `oidc_rp_logout_jtis`: `acuranzo_1547.lua` (reserved). `acuranzo_1563.lua` #207 Record Logout JTI; `acuranzo_1564.lua` #208 Sweep Logout JTIs. If P4 shifted file numbers, continue after them.

**sid storage.** `sid` lives in `oidc_rp_idp_tokens.idp_sid`. When back-channel logout is on and `IdpTokens.Store` is off, the callback still writes a row with `payload_enc` NULL. P6 therefore depends on P4's table and #198/#205.

**Contract.** S4.5: form body `logout_token=<jws>`; all 9 validations; failure 400 `{"error":"invalid_request","error_description":"..."}`; replayed `jti` 400 `replayed_jti`; `sid` present: #205 then #019 and #203 per row; only `sub`: resolve account by `(iss, sub)`, #020 and #204; success 200 empty with `Cache-Control: no-store`; database down 503. A valid token for a session Hydrogen never stored: 200 (nothing to end). Endpoint disabled: 404.

**Operator/Garnet.** Route `POST /amanapada/api/auth/oidc/backchannel-logout` to Hydrogen port 7000 without oauth2-proxy, reachable from Keycloak. On the `amanapada` client set the Backchannel Logout URL to `http://amanapada-hydrogen-web:7000/api/auth/oidc/backchannel-logout` (in-cluster service; use the unified service after step D10) and leave "Backchannel Logout Session Required" on so `sid` is sent. Rate limit as C1.

**Tests.** Unity `test_oidc_rp_backchannel.c` (S8.1 item 6). `test_42_oidc_rp.sh`: console sign-out makes the Hydrogen JWT 401 on Conduit and the account proxy; replay gives 400; the same `jti` sent to two pods succeeds once.

**Exit gate.** Those pass live; MCP clients are unaffected except through the short token lifetime (R4.7).

#### A.3 P7b — Security badges, sticky-cookie removal, 5 unified pods [amanapada; Operator/Garnet]

R7 defines P7b as: Security UI badges, remove the `same-origin` handoff workaround after P0 is verified, and 5 unified pods (Garnet).

1. **Security badges [amanapada].** In `src/security.js`, replace the "unknown" credential status by calling `POST /api/auth/oidc/account` with the Hydrogen JWT and `{"method":"GET","path":"/realms/amanapada/account/credentials"}`. Map `otp` to Authenticator app, `webauthn` and `webauthn-passwordless` to Passkeys, `recovery-authn-codes` to Recovery codes; show "Set up (N)" with the count of `userCredentialMetadatas`, or "Not set up". On 409 `idp_session_expired`: "Sign in again to view status". On 404 (no stored tokens, for example a password login) or any other error: "Status unavailable", never a guessed value. Do not call the proxy for signed-out visitors.
2. **Sticky cookie [amanapada].** Step D6.
3. **5 unified pods [Operator/Garnet].** Step D10, S9.5.

**Tests.** Signed in with TOTP set: badge "Set up (1)". Without: "Not set up". After Keycloak session ends: 409 message. Cross-pod login without the sticky cookie. 5 pods serve web and MCP.

**Exit gate.** Badges show real status; workaround removed; 5 unified pods pass the P0 checks.

#### A.4 P7c — Grok Bot directory submission prep [amanapada; Andrew approves submission]

Q8: prepare after the zero-touch test passes; submitting needs Andrew's approval. Nothing is submitted by the dev team.

Prepare `amanapada/docs/directory-submission/` containing:

- `SUBMISSION.md`: organization name and handle, MCP URL `https://www.500nodes.com/amanapada/mcp`, website, short and long description, privacy policy URL (`/amanapada/privacy`), terms URL (`/amanapada/terms`), support contact, testing instructions.
- A square logo, SVG or PNG, on a background plate, light and dark checked.
- Reviewer test instructions: how to connect, that sign-up needs a verified email, and a reviewer test account. **Andrew supplies or approves any test credentials; do not put real credentials in the repo.**
- `CHECKLIST.md`: zero-touch test passed with CIMD and DCR; every tool has `annotations.title` and `readOnlyHint` or `destructiveHint`; discovery bodies as decided in B2/B3; 401 challenge; part C protections Andrew approved are live.

**Exit gate.** Packet complete and handed to Andrew. Submission itself is Andrew's action.

#### A.5 P8 — Docs and archive [Hydrogen]

Update:

- `docs/H/core/configuration.md`: every new `MCP`, `OIDC_RP`, provider and `API` key from P0–P6 and parts B and C, with type, default, validation and inert behaviour.
- OIDC RP docs under `docs/H/api/oidc/`: database stores, post-login hook, IdP tokens and claim-before-refresh, account proxy, back-channel logout, normalized email and provisioning limits.
- MCP docs under `docs/H/api/mcp/` and `docs/H/tests/test_47_mcp.md`: stateless sessions, discovery, CORS, binding, first-use provisioning, connection policy, 429 limits and overload status.
- Lua docs (`LUA_GUIDE.md`): `H.idp.request` and the post-login hook params.
- `docs/H/tests/test_42_oidc_rp.md`.

Run `tests/test_00_all.sh`, `tests/test_10_unity.sh`, `tests/test_11_leaks_like_a_sieve.sh` and `tests/test_90_markdownlint.sh` with zero errors. Then archive as D15.

**Exit gate.** Docs list every key; full regression and markdownlint pass; plan archived.

### B. Live deviations found during the P7a rollout

#### B1. Overload answers HTTP 200 with JSON-RPC "Overloaded" [Hydrogen + amanapada config]

**Observed.** Five parallel PAT calls: 2 succeeded, 3 returned HTTP 200 with a JSON-RPC "Overloaded" error.

**Cause.** This is not the D6 per-connection limit. `mcp_dispatch_submit_protocol()` (`src/mcp/mcp_dispatch.c:279–283`) refuses when `mcp_stats_get_rpc_in_flight() >= mcp_dispatch_worker_cap()`, and `mcp_dispatch_worker_cap()` returns `Scripting.WorkerCount`, or 2 when unset (`mcp_dispatch.c:111–116`). Live `Scripting.WorkerCount` is 2, so the worker cap trips before `ConnectionMaxInFlight: 4` can. `mcp_dispatch_queue_error()` (`:247–257`) sends it as HTTP 200, code `-32000`.

**Fix.**

1. **[Hydrogen]** Add `MCP.OverloadStatus` (int, default `200`, allowed `200` or `429`). At `200` the response is exactly today's: HTTP 200, JSON-RPC error `-32000`, message `"Overloaded"`. At `429` the same request returns HTTP `429 Too Many Requests`, `Retry-After: 1`, no `WWW-Authenticate`, and body `{"error":"rate_limited","reason":"overloaded","retry_after":1}`, with the D5 CORS expose headers (including `retry-after`) when CORS is on. The in-flight slot reserved by `mcp_limit_reserve()` is released through `mcp_auth_result_cleanup()` on this path, as on every other early return; add a Unity check that it is.
2. **[amanapada]** Set `MCP.OverloadStatus: 429` and `Scripting.WorkerCount: 8`. **Proposed — Andrew to decide:** WorkerCount 8 (above `ConnectionMaxInFlight` 4, so the per-connection limit is the one clients meet first, with room for other connections on the same pod). Check the pod memory limit before raising it.
3. Log at `LOG_LEVEL_WARNING`, at most once per 10 seconds per pod: `MCP overloaded: in_flight=<n> cap=<n>`.

**Tests.** Unity: `OverloadStatus` absent keeps 200 and `-32000`; `429` returns 429, `Retry-After: 1` and the body above; an invalid value is refused at config load. Live (D7 item 15 restated): with WorkerCount 8, five parallel calls on one connection give four 200 and one 429 `reason: "concurrency"` with `Retry-After`; more parallel calls than WorkerCount give 429 `reason: "overloaded"`, never HTTP 200 "Overloaded".

**Hydrogen (2026-12-30).** `MCP.OverloadStatus` is on `MCPConfig`, default 200, and load refuses any other value except 429. 429 uses the rate-limit JSON path (CORS expose headers when CORS is on, no `WWW-Authenticate`). The D6 slot is still released by `mcp_auth_result_cleanup` after dispatch returns. The throttled line is `LOG_LEVEL_ALERT`: Hydrogen has no `LOG_LEVEL_WARNING`. Amanapada still sets `OverloadStatus: 429` and `Scripting.WorkerCount: 8`. That live check was not run.

#### B2. 401 `WWW-Authenticate` scope [plan text]

**Observed.** `scope="amanapada:mcp offline_access"`. R6 discovery check 1 and R3 step 1 expect exactly `scope="amanapada:mcp"`. The packet's `ChallengeScopes` matches live.

**Ambiguity.** Q3 (D0) decided clients request `amanapada:mcp offline_access`, and the MCP spec says servers SHOULD put the scopes a client needs in the challenge. R6 predates that reading.

**Recommended resolution.** Keep live `MCP.ChallengeScopes: ["amanapada:mcp","offline_access"]`. Change R6 discovery check 1 and the R3 step 1 example to expect `WWW-Authenticate: Bearer realm="hydrogen-mcp", resource_metadata="https://www.500nodes.com/.well-known/oauth-protected-resource/amanapada/mcp", scope="amanapada:mcp offline_access"`. No code or config change.

**Plan text (2026-12-30).** R3 step 1 and R6 discovery check 1 now expect `scope="amanapada:mcp offline_access"`. No code or config change.

#### B3. PRM `scopes_supported` lists openid/profile/email [amanapada config]

**Observed.** Live PRM lists `["openid","profile","email","amanapada:mcp","offline_access"]`. R3 step 2 expects `["amanapada:mcp","offline_access"]`. S4.1 and S9.1 show the older list with openid/profile/email.

**Recommended resolution.** Trim live `MCP.ScopesSupported` to `["amanapada:mcp","offline_access"]`, matching R3 step 2 and Q3. Clients still learn openid/profile/email from Keycloak discovery, and asking for them is harmless, but the resource should advertise only its own scopes. Update S4.1 and S9.1 examples to match. Config-only; roll the pods.

#### B4. Anonymous DCR is effectively open [Operator/Garnet]

**Observed.** The Keycloak anonymous Trusted Hosts client-registration policy has no host list, so any anonymous caller can register a client.

**Constrained-DCR policy (precise), on the anonymous client-registration policy set of the `amanapada` realm:**

| Policy | Setting |
| --- | --- |
| Trusted Hosts | Hosts: `*.claude.ai`, `*.claude.com`, `*.chatgpt.com`, `*.openai.com`, `*.cursor.com`, `*.grok.com`, `*.x.ai`, `*.vscode.dev`, `*.code.visualstudio.com`, `localhost`, `127.0.0.1`. Client URIs Must Match: ON (checks `redirect_uris`, and `client_uri`/`logo_uri` when present). Host Sending Registration Request Must Match: **OFF**, so desktop and server-side clients can register. No bare `*`. |
| Allowed Client Scopes | `openid`, `profile`, `email`, `offline_access`, `amanapada:mcp`. |
| Consent Required | ON. |
| Client type and grants | Public clients only (`token_endpoint_auth_method: none`); grant types `authorization_code` and `refresh_token` only. |
| PKCE | `S256` required for these clients. |

Native clients that register a loopback redirect pass because `localhost` and `127.0.0.1` are listed. A client whose redirect host is not listed is refused; if a legitimate directory client is refused, add its `*.domain`. Clients that cannot be listed in advance should use CIMD, which is already constrained by `cimd-profile`. Per-IP DCR limits and cleanup are in C3.

**Checks.** DCR with `redirect_uris: ["https://claude.ai/api/mcp/auth_callback"]` returns 201. DCR with `redirect_uris: ["https://evil.example/cb"]` is refused. DCR with `http://127.0.0.1:33333/callback` returns 201. DCR asking for `client_credentials` or a secret-based method is refused.

#### B5. `verify-mcp-live.mjs` fixtures and leftovers [amanapada]

**Observed.** The temporary curator 9997 fails with `connection_denied` / `no_membership`. Connection rows 101/102 remain for deleted test accounts 9998/9999.

**Cause.** 9997 is created with admin role 3 but no `tree_members` row and no researcher row. `amanapada.mcp_connection_decide` (020) accepts an enabled researcher of the tree, a `tree_members` row, or an account whose `collection.amanapada.tree_id` is that tree. A site admin alone is not membership. The `finally` block deletes accounts 9997–9999 but never `mcp_connections`, and `mcp_connections.account_id` has no foreign key.

**Fix.**

1. In the fixture insert for 9997, add `INSERT INTO amanapada.tree_members (tree_id, account_id, role, display_name) VALUES (1, 9997, 'curator', 'MCP Curator Temp') ON CONFLICT (tree_id, account_id) DO NOTHING;`. Also give researcher 999 (`TMP_AID` 9999) `tree_id = 1` explicitly, as 998 already has.
2. In `finally`, before deleting the accounts, add `DELETE FROM amanapada.mcp_connections WHERE account_id IN (9997, 9998, 9999);` and `DELETE FROM amanapada.tree_members WHERE account_id IN (9997, 9998, 9999);`, plus `DELETE FROM amanapada.account_active_tree WHERE account_id IN (9997, 9998, 9999);` if that table exists.
3. At the end of `finally`, assert `SELECT COUNT(*) FROM amanapada.mcp_connections WHERE account_id IN (9997, 9998, 9999)` is 0 and fail the run otherwise.
4. One-time cleanup, after confirming the accounts are gone: `DELETE FROM amanapada.mcp_connections WHERE connection_id IN (101, 102) AND account_id IN (9998, 9999) AND NOT EXISTS (SELECT 1 FROM amanapada.accounts a WHERE a.account_id = amanapada.mcp_connections.account_id);`

**Tests.** `verify-mcp-live.mjs` passes every check, including the curator checks; afterwards no `mcp_connections`, `tree_members` or account rows exist for 9997–9999.

#### B6. `deploy-mcp.sh` must never run migrations [amanapada]

**Observed.** The old script re-applied migrations 001, 005–010, 012 and 013, which would have reverted 44 QueryRefs (4600–4644) to their pre-018 versions and restored the hard-coded `account_id = 1074` in 4634. It is fixed in `e650ddd`: scripts-only, with a header note.

**Rule.** `mcp/deploy-mcp.sh` upserts the Lua scripts in `mcp/lua/manifest.json` and runs read-only verification SELECTs. It never pipes a file from `mcp/migrations/` to psql, never contains `INSERT INTO amanapada.queries`, and never applies DDL. Each migration is applied once, by hand, by number.

**Regression test.** Add `scripts/test-deploy-mcp-no-migrations.mjs` (Node, no Python), run by `npm test` or alongside isolation:

1. Read `mcp/deploy-mcp.sh` and strip comment lines.
2. Fail if any non-comment line matches `migrations/`, `\.sql\b`, `INSERT\s+INTO\s+amanapada\.queries`, `CREATE\s+(OR\s+REPLACE\s+)?(TABLE|FUNCTION)`, `ALTER\s+TABLE` or `DROP\s+`.
3. Fail unless the header still says migrations are never run by this script.
4. Fail if any file in `mcp/migrations/` is referenced by `deploy.sh` outside an explicit, numbered, manual apply step.

Also record a fingerprint after each migration: `SELECT md5(string_agg(query_ref || ':' || md5(code), ',' ORDER BY query_ref)) FROM amanapada.queries WHERE query_ref BETWEEN 4600 AND 4654;`. Store it in the deploy notes and compare it after every `deploy-mcp.sh` run; a change means a migration or QueryRef was rewritten.

### C. Sign-up abuse and email uniqueness

Zero-touch MCP sign-up lets any MCP client start a Keycloak registration. Keycloak requires a verified email (`RequireEmailVerified: true`), so each account costs a working inbox and a click, but that alone does not stop bulk sign-ups. The layers below are independent; each is tagged by owner. Every number is a proposal until Andrew decides.

#### C1. Edge rate limits [Operator/Garnet] (Traefik; CrowdSec is already in front)

> **Note, 2026 Dec 31:** The edge limits in this archived section were not applied. Live Keycloak registration is limited to 30/min per IP per Traefik pod (burst 30) and 10 in flight per IP per Traefik pod; the 30/min rule was kept. Amanapada routes have CrowdSec but no Traefik rate limits. Hydrogen limits MCP to 120 requests/min per connection per pod. An optional `/amanapada/mcp` Traefik limit of 600/min with burst 200 per Traefik pod is pending Garnet. Current limits: [LIMITS.md](https://github.com/500Foods/Andrew-Ancestry/blob/main/amanapada/docs/LIMITS.md).


Traefik `rateLimit` middlewares, keyed by client IP (`sourceCriterion.ipStrategy`), answering 429. **Decided (Andrew, 2026 Dec 30 06:17 PCT):** double the first proposal; tighten later only if abuse shows up.

| Route | Average | Burst | Period |
| --- | --- | --- | --- |
| Keycloak `/realms/amanapada/login-actions/registration` and `/realms/amanapada/protocol/openid-connect/registrations` | 10 | 20 | 1 minute |
| Keycloak DCR `/realms/amanapada/clients-registrations/openid-connect` | 10 | 20 | 1 hour |
| Keycloak token `/realms/amanapada/protocol/openid-connect/token` | 120 | 240 | 1 minute |
| `/amanapada/mcp` | 600 | 1200 | 1 minute |
| PRM `/.well-known/oauth-protected-resource/amanapada/mcp` | 120 | 240 | 1 minute |
| `/amanapada/api/auth/oidc/account` (P4) and `/amanapada/api/auth/oidc/backchannel-logout` (P6) | 60 | 120 | 1 minute |

**Measured capacity (Garnet, 2026 Dec 30 06:22–06:38 PCT, report `/workspace/garnet-amanapada-registration-capacity-2026-12-30.md`).** Keycloak registration sustains about 120 per minute (7,200 per hour); the clean ceiling is about 210 per minute one at a time (p50 0.20 s, p95 0.32 s). The bottleneck is YugabyteDB conflicts on overlapping creates ("Restart read required", surfaced by Keycloak as HTTP 400 password-policy failures: 4.4% at 2 concurrent, 8.7% at 4), not Keycloak CPU or memory. Consequences for implementation:

- **Traefik rate limits are per Traefik pod.** With 3 Traefik replicas, a per-IP `average` of N allows up to 3N from one IP. Configure the middleware with each table value divided by the replica count (rounded up), or the effective limits are triple the decided ones. Record the replica count used in the manifest comment.
- **Global registration guard.** Add one more middleware on the registration POST routes only, keyed on a constant (`sourceCriterion.requestHeaderName` on a header every request carries, such as `Host`), at 120 per minute total (40 per Traefik pod with 3 replicas), burst equal to the per-minute value. This keeps bursts under the measured sustainable rate. Together with the C4 brake (7,200 per hour, the same capacity), this only protects Keycloak and YugabyteDB from a flood. **Andrew's rule (2026 Dec 30 06:40 PCT): admit as much traffic as the stack can handle; limits exist only to stop floods and abuse, never to ration real customers.** Re-measure and raise these when capacity grows.
- **Expect some 400s under concurrent registration** until YugabyteDB retry behaviour improves. The Keycloak theme's registration error should read as a plain "Something went wrong, please try again" rather than a password-policy message when the cause is a database conflict, if the theme can tell them apart; if not, leave it.
- The existing Traefik rule (30 per minute per IP per pod) is replaced by the C1 values above.

The `/amanapada/mcp` limit is per IP and far above one connection's 120 per minute, so it only stops floods. Make sure Traefik sees the real client IP (trusted forwarded headers), or every request looks like one IP.

**Checks.** The 21st registration request in a burst from one IP gets 429; normal sign-in, token refresh and MCP calls are unaffected at normal rates.

#### C2. Captcha [dropped]

**Decided (Andrew, 2026 Dec 30 06:17 PCT):** no captcha anywhere: not on registration, not on sign-in, not as a fallback when the C4 brake trips. Do not add any captcha execution to the Keycloak flows or theme. Abuse control is C1 rate limits, C3 DCR limits, the C4 brake and C5 cleanup.

#### C3. DCR limits per IP and cleanup of unused clients [Operator/Garnet]

- Per-IP DCR limit as in C1.
- **Decided (Andrew, doubled):** a realm cap of 20,000 dynamically registered clients. Above it, anonymous DCR is refused until cleanup runs.
- Cleanup: once a day, delete anonymous dynamically registered clients that have no client session and were created more than 24 hours ago. Never delete the `amanapada` web client, CIMD clients still in use, or any client on an allowlist kept in the run notes. Log client id, creation time and deletion.
- amanapada `mcp_connections` rows for deleted clients stay; they are harmless, and a revoked row must stay revoked.

**Checks.** A DCR client that never signs in is gone after the next daily run past 24 hours; one that signed in remains.

#### C4. Global brake on new accounts and trees [Hydrogen, generic; amanapada configures]

New optional block under `OIDC_RP.Providers[]`:

| JSON Key | Type | Default | Validation | When absent (inert) |
| --- | --- | --- | --- | --- |
| `ProvisioningLimit.MaxNewAccountsPerHour` | int | `0` | `0..1000000`; `0` disables. | No cap. |
| `ProvisioningLimit.CounterQueryRef` | int | `0` | `> 0` required when the max is `> 0`; must exist in `OIDC_RP.Database`. | No cap. |
| `ProvisioningLimit.RetryAfterSeconds` | int | `900` | `1..86400`. | 900. |

**Contract.** `CounterQueryRef` receives INTEGER `WINDOW_SECONDS` (always 3600) and returns one row `new_accounts` (int): accounts provisioned in the last hour, counted in database time. Hydrogen calls it only when the linker is about to **create** an account (web callback or MCP first use), never for an existing `(iss, sub)` or an email link. If `new_accounts >= MaxNewAccountsPerHour`:

- Web callback: redirect with `oidc_error=signup_paused`.
- MCP first use: HTTP `503`, `Retry-After: <RetryAfterSeconds>`, no `WWW-Authenticate`, body `{"error":"signup_paused","reason":"try_again_later","retry_after":<RetryAfterSeconds>}`.
- Log `LOG_LEVEL_ALERT`: `OIDC provisioning paused: new_accounts=<n> limit=<n> provider=<name>`, at most once per minute per pod. Garnet routes that ALERT to Andrew.
- Counter query error: fail closed with the same response, and log ERROR.

The existing off switch stays: `MCP.OidcProvisionOnFirstUse: false` stops MCP first-use provisioning at once, and `ProvisionDefaults.Enabled: false` stops account creation on both paths.

**amanapada.** Migration 024 adds the brake counter query, returning `new_accounts` = the count of `account_oidc_identities` rows created in the last hour (use the identity row's creation timestamp). Amaranth assigns its QueryRef from the next free number at or after 4665, because 4655–4664 are used. Hydrogen reads that number from `ProvisioningLimit.CounterQueryRef` and does not compile it in. Because each new account gets one Free tree, the account cap is also the tree cap. **Decided (Andrew, 2026 Dec 30 06:40 PCT):** the goal is to admit as many real sign-ups as the stack can handle and never turn customers away without good reason, so the brake sits at measured capacity, not below it: `MaxNewAccountsPerHour: 7200` (Garnet's sustainable 120 per minute), `RetryAfterSeconds: 300`. It is a safety net against a flood, not a growth limit. Raise it whenever capacity is re-measured higher.

#### C5. Cheap free accounts [Hydrogen generic + amanapada + Operator]

1. **Trees only on first use.** Already true: `Amanapada.provision_tree` runs in the post-login hook and on MCP first use, and is idempotent. No change.
2. **Free caps.** Free accounts are capped at 50 people and 500 MB by the existing plan and blob quota (4651). Confirm both are enforced for trees created through MCP.
3. **Delete unverified or never-used accounts.** [Operator/Garnet] Keycloak: delete users whose email is still unverified after N days. [amanapada] A daily job deletes amanapada accounts that were auto-provisioned, never signed in to the web app, never made an MCP call, and whose tree still holds only its starting record, after N days. Deletion removes the account, identity, tree, memberships and connections in one transaction, and writes a log line per account. **Decided (Andrew, 2026 Dec 30 06:46 PCT):** N = 1 day for unverified Keycloak users; N = 3 days for never-used amanapada accounts. Measure both from account creation. Run the job in dry-run mode first (list candidates, delete nothing) for at least one daily cycle, then enable deletion.
4. **Disposable-email blocklist [dropped].** **Decided (Andrew, 2026 Dec 30 06:17 PCT):** do not block disposable or throwaway email domains. Do not build `BlockedEmailDomains` / `BlockedEmailDomainsFile` in Hydrogen for this plan, and do not configure any blocklist for amanapada. Email uniqueness (C6) still applies to every address.

#### C6. Email uniqueness [Hydrogen generic + amanapada migration 023 + Operator/Garnet]

**Today.**

- `account_oidc_identities` has `email`, `email_verified`, `issuer`, `subject`; the only unique index is `(issuer, subject)`.
- Email matching (#082) compares `LOWER(account_contacts.contact) = LOWER(:EMAIL)` with `contact_type_a18 = 1`. It does not look at `account_oidc_identities.email`.
- Provisioning (#083) creates the `accounts` row and #081 links the identity, but nothing writes `account_contacts`. A later sign-in with a different `sub` but the same email therefore may not find the provisioned account, and provisions a second one.
- `accounts` has no email column or uniqueness. Two identities arriving together with the same email can both provision.
- `andrew+1@gmail.com`, `andrew+2@…` and dotted Gmail variants all reach one inbox.

**Normalization (one definition, used everywhere).** `normalized_email(e)`:

1. Trim spaces; lowercase.
2. Split at the last `@`. No `@`, empty local part or empty domain: return NULL (never matched, never stored).
3. Remove `+` and everything after it from the local part, for every domain.
4. If the domain is `googlemail.com`, change it to `gmail.com`.
5. If the domain is `gmail.com`, remove all `.` from the local part.
6. If the local part is now empty, return NULL.

Implement it once in SQL (PostgreSQL function `amanapada.normalized_email(text)` in 023) and once in Hydrogen C (`oidc_rp_normalize_email()`), with the same test vectors: `Andrew+x@Example.COM` -> `andrew@example.com`; `a.b+c@gmail.com` -> `ab@gmail.com`; `A.B@googlemail.com` -> `ab@gmail.com`; `a.b@example.com` -> `a.b@example.com`; `+x@example.com` -> NULL.

**Storage [amanapada migration 023].** A mapping table, so one normalized email maps to one account across both sources:

```sql
CREATE TABLE IF NOT EXISTS amanapada.account_email_keys (
  normalized_email TEXT PRIMARY KEY,
  account_id       INT  NOT NULL,          -- 0 = provisioning in progress (placeholder)
  claim_token      TEXT,                   -- UUID of the request that holds a placeholder
  source           TEXT NOT NULL CHECK (source IN ('contact', 'oidc_identity', 'provision')),
  created_at       TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
CREATE INDEX IF NOT EXISTS idx_account_email_keys_acct ON amanapada.account_email_keys (account_id);

CREATE TABLE IF NOT EXISTS amanapada.account_email_key_conflicts (
  normalized_email TEXT NOT NULL,
  account_ids      INT[] NOT NULL,
  sources          TEXT[] NOT NULL,
  noted_at         TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
```

**Backfill and conflict report (023).**

1. Collect candidates: `account_contacts` rows with `contact_type_a18 = 1`, and `account_oidc_identities` rows with a non-empty `email` and `email_verified = 1`.
2. Compute `normalized_email`; drop NULLs.
3. A normalized email claimed by exactly one `account_id`: insert it.
4. A normalized email claimed by more than one `account_id`: insert nothing for it, and write it to `account_email_key_conflicts`. Report the conflicts to Andrew; do not merge accounts automatically.
5. Print counts: candidates, inserted, conflicts.

**Keep the mapping current (023).** Triggers on `account_contacts` (insert/update of an email contact) and `account_oidc_identities` (insert/update of `email`) insert the normalized key with `ON CONFLICT (normalized_email) DO NOTHING`; if the existing row belongs to another account, write a conflict row instead. Deleting an account deletes its keys.

**Race-safe provisioning [Hydrogen].** New optional provider keys:

| JSON Key | Type | Default | When absent (inert) |
| --- | --- | --- | --- |
| `AccountLinking.NormalizedEmailLookupQueryRef` | int | `0` | Email lookup stays #082 as today. |
| `AccountLinking.EmailKeyClaimQueryRef` | int | `0` | Provisioning stays #083 then #081 as today. |
| `AccountLinking.EmailKeyFinishQueryRef` | int | `0` | Required when the claim ref is `> 0`. |
| `AccountLinking.ProvisionContactQueryRef` | int | `0` | Provisioning writes no contact row. |

- **Lookup.** When `NormalizedEmailLookupQueryRef > 0`, the linker looks up the normalized email there instead of #082. amanapada's query returns the `account_id` from `account_email_keys` where `account_id > 0`, so both `account_contacts` and `account_oidc_identities.email` are covered. It also falls back to the old #082 comparison and to the normalized `account_oidc_identities.email` for keys missing from the mapping.
- **Claim before create.** When `EmailKeyClaimQueryRef > 0`, before #083 the linker generates a UUID `CLAIM_TOKEN` and calls the claim query with `EMAIL_KEY` and `CLAIM_TOKEN`. The query first deletes a placeholder (`account_id = 0`) older than 60 seconds, then runs `INSERT INTO account_email_keys (normalized_email, account_id, claim_token, source) VALUES (:EMAIL_KEY, 0, :CLAIM_TOKEN, 'provision') ON CONFLICT (normalized_email) DO NOTHING`, then returns the row's `account_id`, `claim_token` and an `inserted` flag (1 only if this statement inserted).
  - `inserted = 1`: this request won. Run #083, then the finish query (`EmailKeyFinishQueryRef`) `UPDATE account_email_keys SET account_id = :ACCOUNTID, claim_token = NULL WHERE normalized_email = :EMAIL_KEY AND claim_token = :CLAIM_TOKEN`, then #081, then the contact query.
  - Row exists with `account_id > 0`: link to that account instead of provisioning.
  - Row exists with `account_id = 0` and another token: another request is provisioning. Wait and reread, 50/100/200/400/800 ms, stopping before the waits would pass 2 s. Then link to the finished account; if still a placeholder, fail closed (below).
  - If #083 fails after winning, call the finish query with `ACCOUNTID` 0. That deletes the placeholder held by this `CLAIM_TOKEN`. The web result stays `no_account` (`DB_ERROR`).
- **Contact row (#083 fix).** When `ProvisionContactQueryRef > 0`, after #081 the linker inserts the verified email into `account_contacts` (`contact_type_a18 = 1`) for the new account if it has none, so later email matching finds provisioned accounts.
- Query error in any of these: fail closed (web `oidc_error=link_failed`; MCP 503 `auth_backend_unavailable`).

**Queries [amanapada 023 and 024].** Amaranth assigns five QueryRefs, starting at the next free number from 4665, because 4655–4664 are used. The brake counter is migration 024 (`ProvisioningLimit.CounterQueryRef`). Normalized lookup, email-key claim, finish claim, and the provision contact insert are migration 023 (the four `AccountLinking` email QueryRefs). Hydrogen does not ship these queries and does not compile the numbers. The C binds these names, and also accepts the uppercase column aliases `ACCOUNT_ID`, `NEW_ACCOUNTS`, `INSERTED`, and `CLAIM_TOKEN`:

| Role | Config key | Bound parameters | Returns | Hydrogen behaviour |
| --- | --- | --- | --- | --- |
| Brake counter | `ProvisioningLimit.CounterQueryRef` | INTEGER `WINDOW_SECONDS`, always 3600 | one row `new_accounts` | Called only when a new account is about to be created and `MaxNewAccountsPerHour > 0`. `new_accounts >= max` or any query error: web `oidc_error=signup_paused`; MCP HTTP 503, `Retry-After`, no `WWW-Authenticate`, body `{"error":"signup_paused","reason":"try_again_later","retry_after":N}`. Closed brake logs `OIDC provisioning paused: new_accounts=%d limit=%d provider=%s` at most once a minute. A counter error logs `OIDC provisioning counter failed provider=%s` every time. |
| Normalized lookup | `AccountLinking.NormalizedEmailLookupQueryRef` | STRING `EMAIL_KEY` (normalized) | rows of `account_id` | Replaces #082 when the ref is `> 0`. Only `account_id > 0` counts. Zero such rows: miss. Two or more: `email_ambiguous`. Query error or a non-integer id: `link_failed`. Do not fall through to #082. A NULL normalization is a miss and does not call the query. |
| Email-key claim | `AccountLinking.EmailKeyClaimQueryRef` | STRING `EMAIL_KEY`, STRING `CLAIM_TOKEN` | one row `account_id`, `claim_token`, `inserted` | `inserted` is 1 only when this statement inserted. `account_id > 0`: link that account with #081 and #084, and do not brake, do not call #083, and do not write a contact. `inserted = 1`, or `account_id <= 0` with this `claim_token`: this request won. Anything else: wait and reread with the same token. |
| Finish claim | `AccountLinking.EmailKeyFinishQueryRef` | STRING `EMAIL_KEY`, STRING `CLAIM_TOKEN`, INTEGER `ACCOUNTID` | success or failure | `ACCOUNTID > 0` sets the account and clears `claim_token`. `ACCOUNTID` 0 deletes the placeholder held by this token. There is no fifth QueryRef for the delete. Finish failure after a successful #083 is `link_failed`, and Hydrogen then calls this same QueryRef again with `ACCOUNTID` 0. |
| Provision contact | `AccountLinking.ProvisionContactQueryRef` | INTEGER `ACCOUNTID`, STRING `EMAIL` | success or failure | `EMAIL` is the original verified address, not the normalized key. Insert `contact_type_a18 = 1` when the new account has none. Ref 0 skips the call. Failure after a successful link is `link_failed`. |

A claim that cannot be normalized fails closed with `link_failed` and does not create an account. With the claim ref at 0, the brake (when set) runs and then today's #083 / #081 path runs, including for an address that does not normalize.

**Keycloak [Operator/Garnet].** Confirm `duplicateEmailsAllowed = false` and `loginWithEmailAllowed = true` in the `amanapada` realm, and that email is required at registration. Report the values; change nothing without Andrew's OK.

**Tests.**

- Unity: normalization vectors above; lookup uses the configured ref; claim lost links to the owner; a concurrent placeholder waits and then links; claim won provisions once; contact row written; keys absent means today's behaviour.
- Database: two concurrent provisions with `andrew+1@gmail.com` and `andrew.2@googlemail.com` give one account. Backfill on a copy reports conflicts and inserts nothing for them.
- Live: sign up on the web, then connect MCP with a plus-alias of the same Gmail address: same account, no new tree.

#### C7. Decisions needed from Andrew

| Item | Proposed — Andrew to decide |
| --- | --- |
| C1 registration limit | **Decided:** 10 per minute, burst 20, per IP |
| C1 DCR limit | **Decided:** 10 per hour, burst 20, per IP |
| C1 token limit | **Decided:** 120 per minute, burst 240, per IP |
| C1 MCP limit | **Decided:** 600 per minute, burst 1200, per IP |
| C1 PRM limit | **Decided:** 120 per minute, burst 240, per IP |
| C1 account proxy and back-channel limits | **Decided:** 60 per minute, burst 120, per IP |
| C2 captcha | **Decided:** none, anywhere |
| C3 DCR client cap | **Decided:** 20,000 |
| C3 unused DCR cleanup | 24 hours, daily |
| C4 new accounts per hour | **Decided:** 7,200 (measured capacity); retry after 300 seconds |
| C5 unverified Keycloak users | **Decided:** delete after 1 day |
| C5 never-used amanapada accounts | **Decided:** delete after 3 days, dry run first |
| C5 disposable domains | **Decided:** not blocked; feature not built |
| B1 WorkerCount | 8 |

### D. Ordered checklist: now to "plan complete and archived"

Do these in order. Each step names its owner.

**Status at 2026 Dec 30 06:47 PCT:** steps 1, 2, 3 and 6 are done. P0 stores are live (amanapada migration 021, `StoreBackend: "database"`, key in `t-amanapada-secrets`). The cross-pod checks passed 18/18 (3 state, 10 handoff, stateless MCP on 4 pods with 0 404s), and 13/13 after the deploy (`scripts/check-p0-crosspod.mjs`). amanapada 0.21.83 (`84a3168`) dropped the `credentials: 'same-origin'` workaround, and Garnet removed the `amanapada_web` ingress sticky cookie at 06:21 PCT. Still open from step 3: one real browser sign-in, and the DB-down 503 check in a window Andrew approves. All C7 decisions are made. **Dev (Hydrogen) starts at step 4.**

**Status at 2026 Dec 30 (Hydrogen build 2816):** step 4 (B1, build 2814) and step 7's Hydrogen half (P4, build 2815) are in the tree. Step 9's Hydrogen half (P6) is in the tree and stays off unless `BackchannelLogout.Enabled` is set. Acuranzo `acuranzo_1547.lua`, `acuranzo_1563.lua`, and `acuranzo_1564.lua` (QueryRefs #207 and #208) are written and not applied. The operator route and the Keycloak back-channel URL are still open, so step 9 is not closed. Steps 3 (browser sign-in and the DB-down 503 check), 5, 8, 10, 12, and 13 stay open. P4 stays off on amanapada (`IdpTokens.Store` unset). Acuranzo 1544, 1545, 1546, and 1548–1562 are still not applied.

**Status at 2026 Dec 30 (Hydrogen build 2817):** step 11's Hydrogen half is in the tree and stays off at the defaults (`ProvisioningLimit.MaxNewAccountsPerHour` 0, `RetryAfterSeconds` 900, and the four AccountLinking email QueryRefs 0). No new Acuranzo files. amanapada supplies the five QueryRefs from the next free number at or after 4665, because 4655–4664 are used. Amaranth assigns them for migrations 023 and 024. Hydrogen reads `CounterQueryRef` and the four AccountLinking email QueryRefs from config. The brake, when amanapada sets it, is 7200 / 300. Per-IP limits, the cleanup jobs, and Keycloak stay with the operator, so step 11 is not closed. Steps 3, 5, 8, 9 (the operator route), 10, 12, and 13 stay open.

**Status at 2026 Dec 30 (Hydrogen P8):** step 14's Hydrogen half is the configuration inventory, the OIDC and MCP pages, the Lua `H.idp.request` contract, and the callback split that keeps `oidc_rp_callback.c` under 1000 lines. Andrew's commit `60a29b119` is the 1819th hydrogen-path commit. The suite run that day finished every test through Test 70 with zero failures, and Tests 72–75 also passed. Test 71 was stopped and is held out of the default suite. Tests 89–99 were not reached. That run is accepted as the P8 regression. The plan stays here. Steps 3, 5, 8, 9 (the operator route), 10, 11 (the amanapada migrations), 12, 13, and 15 stay open. Do not archive.

1. **[Operator] Apply the P0 store packet.** Apply `acuranzo_1544.lua`, `acuranzo_1545.lua` and `acuranzo_1548.lua`–`acuranzo_1553.lua`. Do not apply 1546 or 1547 yet. Confirm the Acuranzo APPLY marker.
2. **[Operator/Garnet] Turn on the database store.** Back up the live config. Add `OIDC_RP.StoreBackend: "database"` and `OIDC_RP.StoreEncryptionKey: "${env.HYDROGEN_OIDC_STORE_KEY}"`, with `HYDROGEN_OIDC_STORE_KEY` (32 bytes) in the shared secret on every pod. Confirm `JWT_SECRET` is set and identical on all pods; set `API.RequireStrongJWTSecret: true`. Roll all 4 pods. Exit: every pod starts with no No-Go, and `/amanapada/` returns 200.
3. **[Operator] Live P0 cross-pod checks** (A10.7, S8.2 item 3, R6 stateless items 4 and 6):
   - 10 or more web logins with the sticky cookie stripped, where the redeem lands on a different pod than the callback (prove it from a pod-name header or VictoriaLogs). All succeed.
   - Replay a consumed handoff on any pod: 401 `handoff_invalid`. Expired handoff: 401.
   - Restart the callback pod before the redeem: the redeem still succeeds elsewhere.
   - Database unreachable: start, callback and handoff fail closed (503 / `auth_store_unavailable`), with no memory fallback. Only in a controlled window Andrew approves.
   - 50 MCP requests across pods, PAT, with and without a random `Mcp-Session-Id`: zero 404.
4. **[Hydrogen + amanapada] Part B deviations B1, B3, B5 and B6.** Overload answers 429 when configured; `Scripting.WorkerCount: 8` (proposed); trim `ScopesSupported`; fix `verify-mcp-live.mjs` and clean up rows 101/102; add the `deploy-mcp.sh` regression test. B2 is a plan-text fix only.
5. **[Operator/Garnet] B4** constrained DCR host list, and the part C operator steps that Andrew approves.
6. **[amanapada] Remove the sticky-cookie workaround.** Only after step 3 passes on all pods: remove the `credentials: 'same-origin'` line and its comment in `src/auth.js`. Build, deploy, and repeat the cross-pod login check in a normal browser.
7. **[Hydrogen] P4** (A.1): IdP token store, claim-before-refresh, account proxy, `H.idp.request`. Apply 1546 and 1554–1562.
8. **[amanapada] P7b Security badges** (A.3), after P4 is live and the Account API check passes.
9. **[Hydrogen + Operator/Garnet] P6** back-channel logout (A.2). Apply 1547, 1563, 1564.
10. **[Operator/Garnet] Move to 5 unified Hydrogen pods** (web plus MCP) once steps 3 and 6 are verified: one Deployment, 5 replicas, ports 7000 and 7002, identical config and secrets, readiness on both ports; routes for `/amanapada/mcp`, the PRM paths and the back-channel path target the unified service. Re-run step 3 on the 5 pods.
11. **[Hydrogen + amanapada] Part C**, in this order: email uniqueness (023, #083 contact fix, normalized matching), then the global brake (024) and cheap-account rules, then the operator items Andrew approves.
12. **[Andrew + Operator] Zero-touch test.** Run R6 zero-touch items 1–10 and D7 items 1–13 and 15 live, with a CIMD client and a DCR client, including one real connection from an AI app that Andrew adds (`https://www.500nodes.com/amanapada/mcp`). Run `npm run test:isolation` and `verify-mcp-live.mjs`.
13. **[amanapada] P7c** directory submission packet (A.4). Andrew approves before anything is submitted.
14. **[Hydrogen] P8** docs and full regression (A.5).
15. **Archive.** Move the plan to `docs/H/plans/complete/OAUTH_21_PLAN_COMPLETE.md`, update both plan READMEs, and commit with the work, as earlier plans were. Do not archive while any exit gate above is open.

### Ambiguities and recommended resolutions

| Ambiguity | Recommended resolution |
| --- | --- |
| 401 challenge scope: live `amanapada:mcp offline_access` vs R6 `amanapada:mcp` | Keep live; fix R6 and R3 step 1 (B2). |
| PRM `scopes_supported`: live includes openid/profile/email; R3 step 2 does not | Trim live `ScopesSupported` to `["amanapada:mcp","offline_access"]` (B3). |
| Worker overload status is not specified by the plan | Add `MCP.OverloadStatus`, default 200; amanapada sets 429; `Scripting.WorkerCount: 8` (B1). |
| P7b contents are only listed in R7 | Use A.3. |
| Migration numbering if part C needs Acuranzo files | Part C is amanapada-only (023/024); 022 is the P4 IdP token store mirror; P4/P6 keep 1546/1547 and 1554–1564. |
| `replaced_by` stays null on revoke (P7a) | Accept; the replacement page does not know the new client. |

### Working Log

- 2026-12-30: Hydrogen B1 added `MCP.OverloadStatus` (default 200; 429 is `Retry-After: 1` and `reason: "overloaded"`). B2 updated the R3 step 1 and R6 discovery check 1 examples to `scope="amanapada:mcp offline_access"`. Amanapada `OverloadStatus`, `WorkerCount`, B3, B5, and B6 were not changed.
- 2026-12-30: Hydrogen P4 added the IdP token store (`acuranzo_1546.lua`, `acuranzo_1554.lua`–`acuranzo_1562.lua`, QueryRefs #198–#206), claim-before-refresh, the account proxy, and `H.idp.request`. #202 reseals `payload_enc` under the new `jwt_hash`. Not applied. `test_42_oidc_rp.sh` was not run.
- 2026-12-30: Hydrogen P6 (build 2816) added back-channel logout, off unless `BackchannelLogout.Enabled`. Acuranzo 1547 (table `oidc_rp_logout_jtis`), 1563 (#207 Record Logout JTI), and 1564 (#208 Sweep Logout JTIs) are written and not applied. Defaults: Path `/api/auth/oidc/backchannel-logout`, `JtiTtlSeconds` 3600, `MaxClockSkewSeconds` 60. A login with the feature on and `IdpTokens.Store` off stores `sid` with an empty payload. `test_42_oidc_rp.sh` was not run.
- 2026-12-30: Hydrogen Part C (build 2817) added the provisioning brake and the normalized-email claim. Both stay off unless configured. No new Acuranzo files. amanapada's five QueryRefs are assigned by Amaranth from 4665 upward, because 4655–4664 are used. The binds are `WINDOW_SECONDS`, `EMAIL_KEY`, `CLAIM_TOKEN`, `ACCOUNTID`, and `EMAIL` (the original address on the contact query). Hydrogen reads the numbers from config. `RetryAfterSeconds` defaults to 900. `test_42_oidc_rp.sh` was not run.
- 2026-12-30: Corrected the Part C QueryRef note. 4655–4664 are used on amanapada. Amaranth assigns the next free numbers from 4665. The Hydrogen code already reads `ProvisioningLimit.CounterQueryRef` and the four `AccountLinking` email QueryRefs from config.
- 2026-12-30: Hydrogen build 2818 rewrote the email trim with indexes. The addresses are unchanged, and Test 91 is clean.
- 2026-12-30: Hydrogen P8 wrote the OAuth 2.1 key inventory and moved the post-login hook to `oidc_rp_callback_hook.c`. The plan is not archived.
- 2026-12-30: The suite finished Tests 01–70 and 72–75 with zero failures (Unity 1,450/1,450, leaks clean, `test_42` 88/88). Test 71 was stopped. It is held out of the default suite until diagram generation walks each engine once. Tests 89–99 were not reached. The run is the accepted P8 regression. The plan is not archived.
