<!-- markdownlint-disable MD024 -->

# OAuth 2.1 for Hydrogen MCP (RFC 9728 + Keycloak)

**Date:** 2026-12-27 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Draft specification — ready for review.
**Target:** Hydrogen MCP server (`/mcp`), Keycloak (`500Passwords`), and tenant apps such as `amanapada`.
**Related:** [`AUTH_FINALE.md`](/docs/H/plans/AUTH_FINALE.md)
**Additions:** 2026-12-29 (PCT), Amaranth. See [Additions (2026-12-29, Amaranth)](#additions-2026-12-29-amaranth). Related since then: [`SESSION_CLAIMS_COMPLETE.md`](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md), [`BLOB_AUTH_PLAN.md`](/docs/H/plans/BLOB_AUTH_PLAN.md).

## Goal

Enable true one-click **"Connect to MCP"** (e.g. Grok Bot, Cursor, Claude Desktop) against any Hydrogen-hosted MCP endpoint such as `https://www.500nodes.com/amanapada/mcp` using the **MCP 2025-06-18 Authorization specification** (OAuth 2.1 + PKCE + RFC 9728 Protected Resource Metadata), backed by the existing Keycloak realm — while keeping existing `pat_` personal access tokens working unchanged for automated bots and scripts.

## Why This Is Small

Hydrogen already validates Keycloak JWTs for Conduit (`auth_query`) and Keycloak already acts as a full OAuth 2.0 / OIDC authorization server with PKCE (`S256`). We are **not** building an OAuth server in Hydrogen — only adding the MCP discovery glue, Keycloak client registration policy, and dual-mode token dispatch in Hydrogen's MCP `Gate`.

> **Note (2026-12-29, Amaranth).** Much of the discovery glue already exists in Hydrogen (see the checks at the start of the additions). The additions widen the scope beyond MCP glue: server-side IdP tokens, a post-login hook, back-channel logout, and session-claims alignment for MCP.

## Phases

| Phase | Scope | Effort |
| --- | --- | --- |
| 1 | Hydrogen Protected Resource Metadata endpoint (`/.well-known/oauth-protected-resource`) & `401` `WWW-Authenticate` header | Easy |
| 2 | Keycloak realm configuration (`amanapada:mcp` scope/audience mapper + constrained Dynamic Client Registration policy) | Easy |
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
  > **Note (2026-12-29, Amaranth).** Live check: the host-root path `/.well-known/oauth-protected-resource/amanapada/mcp` answers `302` to the `oauth2-proxy` sign-in (festival realm), and `/amanapada/.well-known/oauth-protected-resource` returns `{"error":"not found"}` from the static web root. Whichever path is chosen must be routed to Hydrogen without `oauth2-proxy`.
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

---

## Phase 3 — Hydrogen MCP `Gate` Dual-Mode Auth

Keep existing `pat_` tokens 100% intact and add JWT verification for non-`pat_` Bearer tokens:

1. **Dispatch by token prefix:**
   - If `Authorization: Bearer <token>` starts with `pat_` → route through the existing `Gate` PAT path unchanged.
  > **Note (2026-12-29, Amaranth).** This dispatch already exists (`mcp_try_pat`). But `mcp_try_pat` sets `user_id = 0` and no `session`, while the job is still bound as a Hydrogen JWT, so once `ClaimParams` is configured for the database, PAT tool queries would fail the claim check unless PATs are handled deliberately. See [A4](#a4-session-claims-across-every-token-path) and [A5](#a5-mcp-oauth-clients-scoped-bound-tokens).
   - Otherwise, if `OAuth.Enabled == true` → treat `<token>` as a Keycloak OAuth 2.1 JWT.
2. **JWT verification in Hydrogen C core** (reusing existing OIDC/JWKS verifier):
   - Verify signature against cached `JwksUrl` (refresh JWKS on unknown `kid`, rate-limited).
   - Verify `iss == OAuth.Issuer`.
   - Verify `exp` (not expired, small clock skew tolerance) and `nbf` if present.
   - Verify `aud` contains `OAuth.ExpectedAudience` (or matches `OAuth.Resource`).
   - On failure → return **`HTTP 401`** with `WWW-Authenticate: Bearer resource_metadata="..."`.
3. **Pass verified claims to Lua `Gate`:**
   - Expose a read-only `oauth` table (or `ctx.oauth`) to the Lua `Gate` script with verified claims:
     - `sub` (string)
     - `email` (string)
     - `preferred_username` (string)
     - `name` (string)
     - `scope` (string)
     - `auth_mode = "oauth"` (vs `"pat"`)
   > **Note (2026-12-29, Amaranth).** MCP already injects `params._hydrogen` with `sub`, `iss`, `roles`, `scopes`, `database`, `session` and `auth_kind`. Extend that object rather than adding a second claims table.
4. **Status code distinction:**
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
| MCP with a `pat_` token | `user_id = 0`, `session` NULL, but bound as a Hydrogen JWT | With `ClaimParams` configured, these calls would fail the claim check (claim `0` is the security error). Either keep PATs exempt by explicit configuration, or give them the PAT's account id and run #184 for it. See A5. |
| MCP with a Keycloak token (`AcceptOidcRp`) | Not bound to a session | Must be mapped to a Hydrogen account and given session claims before any tool query runs (A5). |
| Blob API | Cell from the validated `session` | Unchanged (A6). |

Renewal re-runs #184, which is how a tree switch takes effect: the app stores the new active tree, then renews. Nothing in the OAuth flows should copy an old `session` object forward.

### A5. MCP OAuth clients: scoped, bound tokens

Bring-your-own AI agents will connect to `/amanapada/mcp`. Today they use `pat_` tokens.

- **Map to an account.** After Hydrogen verifies a Keycloak token for MCP (Phase 3), a configured `MCP.OAuth.AccountQueryRef` maps the verified `iss` + `sub` (or verified email) to a Hydrogen `account_id` in `MCP.Database`. No match means `403`. Hydrogen then runs #184 for that account when `ClaimParams` is set, and binds the Lua job with that `user_id` and `session`, exactly as for a Hydrogen JWT. The tenant `Gate` then sees the same claims as the web app, and `RequiredAuthParams` applies.
- **Tree choice.** Phase 4 lets a tool take an optional `tree_id` argument. Under `RequiredAuthParams`, a `TREE_ID` that differs from `session.tree_id` is refused. Keep the token bound to one tree (the account's active tree), and change trees by changing the stored active tree, not by a tool argument.
- **Audience.** Require `aud` to contain `MCP.Resource`, so a token issued for the web client cannot be replayed at MCP.
- **Connections, expiry and limits by configuration.** Add an optional `MCP.ConnectionPolicyQueryRef`. Before accepting a `pat_` or OAuth MCP request, Hydrogen calls it with the account id, the token kind, and the PAT id or OAuth client id. The query returns whether the connection is allowed, and Hydrogen refuses with `403` otherwise. Expiry, per-account connection limits and plan rules (for amanapada: Free gets one MCP connection with a 7-day trial, paid tiers get permanent connections) live in that query, not in Hydrogen. Revoking a connection is the project deleting or disabling its row; PATs are already revoked through `auth/tokens/revoke`.
- **PAT exemption.** Decide whether PATs stay exempt from claims or receive session claims (A4). Research PATs in amanapada derive their tree from `amanapada.researchers`, which the policy query can express.

### A6. Blob Auth alignment

Blob Auth ([BLOB_AUTH_PLAN.md](/docs/H/plans/BLOB_AUTH_PLAN.md), in progress) authorizes by the cell in the validated `session` claim, and signs the database and cell into the upload `Blob-Token` when `BlobCell` is set. There is no separate blob access token. The OAuth work keeps it that way:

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
- **Consent.** Show a consent screen for dynamically registered MCP clients, naming the client and the requested scopes.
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
| 5 | Phase 3 and A5: MCP OAuth mapped to an account with session claims; PAT decision; connection policy query | Session claims (done); amanapada session-claims adoption |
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

2. **`oidc_rp_handoffs` (`acuranzo_1545.lua`)**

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

3. **`oidc_rp_idp_tokens` (`acuranzo_1546.lua`)**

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

4. **`oidc_rp_logout_jtis` (`acuranzo_1547.lua`)**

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
   - **Expected row:** 1 row with `allowed` (int/bool: `1` = allow, `0` = deny) and optional `reason` (str, e.g. `"trial_expired"`, `"connection_limit"`, `"revoked"`, `"no_membership"`).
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
  - Body: `{"error":"connection_denied","reason":"<account_not_found|account_disabled|session_claims_unavailable|trial_expired|connection_limit|revoked|policy_denied>"}`.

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
5. Client registers dynamically at `registration_endpoint` (public client, `token_endpoint_auth_method: "none"`, `S256` required, localhost/HTTPS allowlisted redirect URI) or uses a preregistered client ID.
6. Client opens user's browser to Keycloak authorization endpoint with `code_challenge_method=S256`, `scope=openid profile email amanapada:mcp`, and `resource=https://www.500nodes.com/amanapada/mcp` (RFC 8707).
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
   - Valid token for user with denied `ConnectionPolicyQueryRef` -> `403` `{"error":"connection_denied","reason":"trial_expired"}` (no `WWW-Authenticate`).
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
    "ConnectionPolicyQueryRef": 4650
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

**Rollout gate on `AccountLinking.Strategy`:** Keep `match_email_only` until `amanapada` session claims (migration `018`) and `npm run test:isolation` pass 100%, then flip to `match_email_then_provision` with `ProvisionDefaults.Enabled: true`.

#### S9.2 amanapada Migrations and QueryRefs

Existing state on 2026-12-29: migrations up to `017_auto_provision_free_tree.sql`; QueryRefs up to `4649` (next free is `4650`).

- **Migration `018_session_claims.sql`:** Enables `#184` (`SessionClaimsQueryRef`) returning `{ "tree_id": <active_tree_id> }` from `amanapada.accounts` / `amanapada.tree_members`, removes hardcoded account `1074` shortcuts (for example in QueryRef `4634` / `012_tree_plans.sql`), and adds `#020` revocation calls on role/membership removal.

- **Migration `020_mcp_connections.sql` (shifted from 019 after Blob Auth P5 took `019_blob_cells.sql` and QueryRef `4651`):**
  - Creates `amanapada.mcp_connections (connection_id BIGSERIAL PK, tree_id INT NOT NULL, account_id INT NOT NULL, token_kind TEXT NOT NULL, client_id TEXT NOT NULL, label TEXT, created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(), expires_at TIMESTAMPTZ, revoked_at TIMESTAMPTZ, last_seen_at TIMESTAMPTZ, UNIQUE (tree_id, account_id, token_kind, client_id))`.
  - **QueryRef `4652` (`MCP.ConnectionPolicyQueryRef`):** Receives `ACCOUNT_ID`, `TOKEN_KIND`, `CLIENT_ID`, `SESSION_JSON`:
    1. Extracts `tree_id = (SESSION_JSON::jsonb ->> 'tree_id')::int`. Verifies active `amanapada.tree_members` row (`tree_id, account_id`) -> if missing, returns `allowed = 0, reason = 'no_membership'`.
    2. Reads `trees.plan` (`'free'` vs `'family_intro'` / paid) and `(trees.addons ->> 'agents')::int` (`012_tree_plans.sql`).
    3. Computes connection limit and expiry:
       - **`plan = 'free'`:** Base limit = `1` connection + `addons.agents`, with a **7-day trial** (`expires_at = created_at + INTERVAL '7 days'`).
       - **Paid (`plan <> 'free'`):** Permanent connections (`expires_at = NULL`), base limit `1` permanent connection for the Family Intro Package (`family_intro`, per Andrew's pricing) + `addons.agents` ($10 add-ons stack). Keep the base per plan in a lookup, not hardcoded, so future tiers can differ.
    4. Checks `amanapada.mcp_connections` for `(tree_id, account_id, token_kind, client_id)`:
       - If existing row is revoked (`revoked_at IS NOT NULL`) -> `allowed = 0, reason = 'revoked'`.
       - If existing row is expired (`expires_at IS NOT NULL AND expires_at <= NOW()`) -> `allowed = 0, reason = 'trial_expired'`.
       - If no row exists and active non-expired connections for `tree_id` >= limit -> `allowed = 0, reason = 'connection_limit'`.
       - Otherwise inserts/updates `last_seen_at = NOW()` and returns `allowed = 1, reason = 'ok'`.
  - **QueryRef `4653`:** List active MCP connections for `(ACCOUNT_ID, TREE_ID)` (for Family drawer UI).
  - **QueryRef `4654`:** Revoke one MCP connection (`SET revoked_at = NOW()`) for Curators / owners.

#### S9.3 amanapada Lua Changes

- **`mcp/lua/provision_tree.lua` (`Amanapada.provision_tree`):** Already exists and is idempotent under `SERIALIZABLE` + `trees.auto_provisioned_for` unique constraint. Update it to read `params.given_name or params.first_name` and `params.family_name` so it works identically whether called by Hydrogen's `PostLoginHook` (S5.2) or by the browser fallback.

- **`mcp/lua/Gate.lua`:**
  - Read `user_id = params._hydrogen.user_id`, `tree_id = params._hydrogen.session.tree_id`, and `auth_kind = params._hydrogen.auth_kind` (`"oidc_rp"`, `"pat"`, `"hydrogen_jwt"`).
  - Remove any tool-supplied `tree_id` override; reject if a tool argument passes a `tree_id` that differs from `params._hydrogen.session.tree_id`.
  - Look up role in `amanapada.tree_members` for `(tree_id, user_id)` (no hardcoded account shortcuts). Enforce Viewer (read-only), Member (contribute/propose), Curator (full tree management); return `403` on insufficient role.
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

- **Keycloak `amanapada` realm:** Disable PKCE `plain`, `implicit`, and `password` grants; create `amanapada:mcp` scope with `oidc-audience-mapper` -> `https://www.500nodes.com/amanapada/mcp`; configure constrained DCR policy (public clients, `S256`, localhost/HTTPS redirect allowlist, client cap + cleanup); enable consent screen for MCP clients; set MCP access-token TTL to 5 min and refresh-token rotation with max reuse `0`; confirm the `amanapada` client's access token has `account` / `view-profile` (or `manage-account`) audience/role for `GET /realms/amanapada/account/credentials`; configure Backchannel Logout URL on the `amanapada` client.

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

- **Phase 5 (`amanapada` Migration & Isolation):** `amanapada` should complete Blob Auth P5 and `npm run test:isolation` (including cross-family blob 404 checks) **before** flipping `OIDC_RP.Providers[0].AccountLinking.Strategy` from `match_email_only` to `match_email_then_provision`.

- **Acuranzo migration numbering:** Blob Auth P1–P3 used `acuranzo_1535`–`acuranzo_1543` and QueryRefs `#185`–`#191`. Check `elements/002-helium/acuranzo/migrations/` after Blob Auth P4 finishes and start OAuth 2.1's tables/queries at the next free numbers (`acuranzo_1544+`, `#192+` if P4 adds none).

---

### S11. Updated Ordering, Phase Table, and Definition of Done

| Phase | Scope | Depends On | Size | Exit Gate / Definition of Done |
| --- | --- | --- | --- | --- |
| **P0** | **Multi-Pod Readiness (A10.1, A10.2, A10.5):** `oidc_rp_crypto` (`HOD1`), `acuranzo_1544`–`1545` + `#192`–`#197` (7 engines), `OIDC_RP.StoreBackend: "database"`, `MCP.StatelessSessions: true`, `API.RequireStrongJWTSecret` | — | Medium | Unity (`test_10_unity.sh`, `test_11_leaks_like_a_sieve.sh`), `test_42_oidc_rp.sh`, `test_47_mcp.sh`; 10/10 cross-pod handoff redeems without sticky cookie, replay -> `401`, DB-down -> `503` (no memory fallback), stateless MCP across pods with zero `404`. |
| **P1** | **RFC 9728 PRM & 401 Discovery (Phase 1):** Fix `mcp_prm_metadata_url` to use `Resource` path, add `MetadataUrl`/`MetadataPath`/`ScopesSupported` to `config_mcp`, serve PRM on resource path, Traefik bypass of `oauth2-proxy` | — | Small | `curl POST /amanapada/mcp` -> `401` with exact `resource_metadata`; `curl GET /.well-known/oauth-protected-resource/amanapada/mcp` -> `200` JSON with `scopes_supported`. |
| **P2** | **Keycloak Realm & OAuth 2.1 Hygiene (Phase 2 + A7):** Disable `plain`/implicit/password, add `amanapada:mcp` scope + audience mapper, constrained DCR policy, consent screen, 5-min MCP TTL, refresh rotation max-reuse `0`, Account API role check | — | Small | Discovery doc shows `S256` only; test token carries `aud: https://www.500nodes.com/amanapada/mcp` and `scope: amanapada:mcp`; Account API responds `200` with user access token. |
| **P3** | **Post-Login Hook (A2):** `PostLoginHook` config (`QueryRef` / `Script`, `RequireEmailVerified`, `OnFailure`, `TimeoutSeconds`), execution in `oidc_rp_callback.c` between `oidc_rp_link_resolve` and `generate_jwt_with_oidc` | P0 | Small | Unity + `test_42_oidc_rp.sh`: hook runs before `#184`, unverified email skipped, `OnFailure: "deny"` mints no JWT, idempotent on repeat login. |
| **P4** | **Server-Side IdP Tokens, CAS Refresh, Account Proxy & `H.idp.request` (A1):** `acuranzo_1546` + `#198`–`#206`, surface `access_token`/`refresh_token`/`sid` in `oidc_rp_token.c`, renew re-key (`#202`), logout/end-session/`#020` cleanup + RFC 7009 revoke, `POST /api/auth/oidc/account`, `H.idp.request` Lua API | P0 | Medium | Unity + `test_42_oidc_rp.sh`: allowlist enforcement (`403` on traversal), concurrent 2-pod refresh triggers 1 Keycloak refresh and 2x `200`, `invalid_grant` -> `409` + delete, renew preserves tokens. |
| **P5** | **MCP OAuth Account Binding, PAT Claims & Connection Policy (Phase 3 + A4 + A5 + A6):** Fix `mcp_auth_aud_contains` (`RequireAudience`), `OidcAccountQueryRef` / built-in linker, `#184` binding for OIDC and PAT (`ExemptPatFromClaims: false`), surface PAT `token_id`, `ConnectionPolicyQueryRef` (`403` without `WWW-Authenticate`) | P0, P1, P2, Session Claims | Medium | Unity + `test_47_mcp.sh` + `test_73_argent_mcp.sh`: empty `aud` -> `401`, unmapped/denied -> `403`, PAT and OAuth both run with bound `user_id` + `session` + `BlobCell`. |
| **P6** | **Back-Channel Logout (A3):** `acuranzo_1547` + `#207`–`#208`, `POST /api/auth/oidc/backchannel-logout`, all 9 OIDC Back-Channel Logout 1.0 checks, multi-pod `jti` replay guard, `sid` + `sub` revocation, Traefik route + Keycloak client config | P4 | Small | Unity + `test_42_oidc_rp.sh`: Keycloak console sign-out invalidates Hydrogen JWT immediately; replayed `logout_token` -> `400`. |
| **P7** | **Consumer Rollout (`amanapada` — Phase 4 + S9):** Migrations `018`–`020` (OAuth 2.1 adds `020` / QueryRefs `4652`–`4654`; `018` took `4650`, `019` took `4651`), `Gate.lua` + `provision_tree.lua` updates, Security UI live credential badges, remove `auth.js` sticky-cookie workaround, Garnet 5-pod unified deployment, flip `match_email_then_provision` after isolation + Blob Auth P5 pass | P0–P6, Blob Auth P5 | Medium | `npm run test:isolation` 100% pass; `verify-mcp-live.mjs` `44/44`; one-click Grok Bot / Cursor OAuth sign-in works across 5 pods; Security UI shows real TOTP/Passkey/Recovery status. |
| **P8** | **Docs and Full Regression (Phase 5):** Update `docs/H/core/configuration.md`, OIDC RP & MCP docs, Lua docs, and run full Hydrogen regression suite | P0–P6 | Small | `tests/test_00_all.sh` and `tests/test_90_markdownlint.sh` pass with zero errors. |
