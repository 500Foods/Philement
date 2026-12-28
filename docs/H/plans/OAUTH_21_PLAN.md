<!-- markdownlint-disable MD024 -->

# OAuth 2.1 for Hydrogen MCP (RFC 9728 + Keycloak)

**Date:** 2026-12-27 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Draft specification — ready for review.
**Target:** Hydrogen MCP server (`/mcp`), Keycloak (`500Passwords`), and tenant apps such as `amanapada`.
**Related:** [`AUTH_FINALE.md`](/docs/H/plans/AUTH_FINALE.md)

## Goal

Enable true one-click **"Connect to MCP"** (e.g. Grok Bot, Cursor, Claude Desktop) against any Hydrogen-hosted MCP endpoint such as `https://www.500nodes.com/amanapada/mcp` using the **MCP 2025-06-18 Authorization specification** (OAuth 2.1 + PKCE + RFC 9728 Protected Resource Metadata), backed by the existing Keycloak realm — while keeping existing `pat_` personal access tokens working unchanged for automated bots and scripts.

## Why This Is Small

Hydrogen already validates Keycloak JWTs for Conduit (`auth_query`) and Keycloak already acts as a full OAuth 2.0 / OIDC authorization server with PKCE (`S256`). We are **not** building an OAuth server in Hydrogen — only adding the MCP discovery glue, Keycloak client registration policy, and dual-mode token dispatch in Hydrogen's MCP `Gate`.

## Phases

| Phase | Scope | Effort |
| --- | --- | --- |
| 1 | Hydrogen Protected Resource Metadata endpoint (`/.well-known/oauth-protected-resource`) & `401` `WWW-Authenticate` header | Easy |
| 2 | Keycloak realm configuration (`amanapada:mcp` scope/audience mapper + constrained Dynamic Client Registration policy) | Easy |
| 3 | Hydrogen MCP `Gate` dual-mode auth (`pat_*` tokens + Keycloak JWT verification & Lua claim handoff) | Medium |
| 4 | Tenant Lua `Gate` integration (map verified JWT user to `account_id`, `tree_id`, and role; `403` on insufficient role) | Easy |
| 5 | End-to-end verification (curl, Grok Bot / Cursor one-click sign-in, `pat_` regression check) | Easy |

---

## Phase 1 — Hydrogen Discovery Metadata & `401` Trigger

### 1.1 Protected Resource Metadata (RFC 9728)

Serve a public, unauthenticated JSON endpoint (configurable per Hydrogen instance / MCP mount):

- **Path:** `GET <app_prefix>/.well-known/oauth-protected-resource` (for `amanapada`: `GET /amanapada/.well-known/oauth-protected-resource`)
- **Optional alias:** `GET /.well-known/oauth-protected-resource<mcp_path>` (per RFC 9728 path-insertion rule) if the host root is routed to Hydrogen.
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

---

## Phase 2 — Keycloak Configuration (`500Passwords`)

1. **Verify OAuth 2.1 / PKCE discovery:** Confirm `GET https://<keycloak-host>/realms/<realm>/.well-known/openid-configuration` (and `/.well-known/oauth-authorization-server`) advertises `code_challenge_methods_supported` including `"S256"`.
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
