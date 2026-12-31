# Agent-Driven Registration Plan (amanapada sign-up started by an AI assistant)

Status: **Design decisions D1–D7 approved by Andrew** on 2026 Dec 30 at 22:41–22:44 PCT (section 15). Written 2026 Dec 30 by Amaranth. Not implemented. Enabling the feature still needs Andrew's OK. Left uncommitted in Philement for Andrew.

Owner tags used throughout: **[Hydrogen]**, **[amanapada]**, **[Operator/Garnet]**, **[Andrew decisions]**.

Related archived plans: [complete/OAUTH_21_PLAN_COMPLETE.md](complete/OAUTH_21_PLAN_COMPLETE.md) (PRM and zero-touch, DCR and CIMD, PAT handling, AccountLinking and normalized email 4665–4668, ProvisioningLimit brake 4669, P4 IdP tokens) and [complete/MCP_UPLOADS_PLAN_COMPLETE.md](complete/MCP_UPLOADS_PLAN_COMPLETE.md) (`H.mcp.elicit_url`).

---

## 1. Goal

Andrew wants to tell an AI assistant (Grok Bot, or any MCP client) "let's start working on my family tree with amanapada". The assistant asks only for his name and email. After that, everything happens without human interaction except one click on one confirmation email. When the click is done, the assistant holds a credential for the new account, the account has its own Free tree with the person as curator and first person, and the assistant's first tool call works.

Andrew's request (2026 Dec 30): create the tree for MCP users too, and make that flow work with the confirmation email as the only confirmation.

Standing sign-up rules from Andrew that this plan keeps:

- No captcha anywhere.
- Do not block disposable email addresses.
- Delete unverified accounts after 1 day, and never-used accounts after 3 days.
- Admit as much traffic as the stack can handle. Limits exist only to stop floods and abuse, never to ration real customers.

## 2. Verified starting point (read-only checks, 2026 Dec 30)

| Fact | Evidence |
| --- | --- |
| MCP refuses requests without a token. | `POST https://www.500nodes.com/amanapada/mcp` with no `Authorization` header returned `401`. Live `MCP.RequireJWT: true`. |
| Paths under `/amanapada/mcp/` already reach the MCP pod, with no oauth2-proxy in front. | IngressRoute `t-amanapada/amanapada` sends `PathPrefix(/amanapada/mcp)` to `amanapada-hydrogen-mcp:7002` through middlewares `crowdsec`, `amanapada-noindex`, `amanapada-strip` (strips `/amanapada`). `POST /amanapada/mcp-register`, `POST /amanapada/mcp/register` and `GET /amanapada/mcp/register/confirm` all returned `404 {"error":"not found"}` from Hydrogen, not a sign-in redirect. |
| One MCP pod. | `deployment.apps/amanapada-hydrogen-mcp`, 1 replica. Registration state must still live in the database, because pods are rolled and the count may grow. |
| Live MCP config. | `AcceptOidcRp: true`, `OidcProvisionOnFirstUse: true`, `OidcRequireEmailVerified: true`, `ConnectionPolicyQueryRef: 4652`, `StatelessSessions: true`, `RequiredScopes: ["amanapada:mcp"]`. |
| Live linking and brake. | `AccountLinking.Strategy: match_email_then_provision`, `RequireEmailVerified: true`, `NormalizedEmailLookupQueryRef: 4665`, `EmailKeyClaimQueryRef: 4666`, `EmailKeyFinishQueryRef: 4667`, `ProvisionContactQueryRef: 4668`. `ProvisioningLimit: { MaxNewAccountsPerHour: 7200, CounterQueryRef: 4669, RetryAfterSeconds: 300 }`. |
| Keycloak. | `https://www.500passwords.com/realms/amanapada`, Keycloak 26.8.2. Discovery advertises `urn:ietf:params:oauth:grant-type:device_code`, token exchange, CIBA, `registration_endpoint`, and `client_id_metadata_document_supported: true`. |
| Mail from the MCP pods. | The live config has no `MailRelay` section, so `H.mail` is very likely disabled there (`MAILRELAY_DISABLED` when `MailRelay.Enabled` is false). **Inference, not tested.** The confirmation mail therefore goes through Keycloak's SMTP, which already sends verification mail. |
| Client IP in Lua. | `params._hydrogen` carries `sub`, `user_id`, `iss`, `roles`, `scopes`, `database`, `token_id`, `client_id`, `session_id`, `protocol_version`, `auth_kind`, `session`. There is **no client IP**. Hydrogen's MCP code does not read `X-Forwarded-For`. |
| PATs. | Format `pat_<database>_<body>`. Created only by `POST /api/auth/tokens`, which requires a signed-in JWT. Lifetimes are 1 day, 30 days or 1 year. Stored hashed (`compute_token_hash`). Accepted directly on MCP by `mcp_try_pat`, which binds `user_id` from `sub`, loads #184 session claims, and runs connection policy 4652 with `token_kind = 'pat'` and `client_id = token_id`. PATs have no refresh token. |
| Free tree. | `amanapada.provision_free_tree(account_id, first, last)` (migration 017) returns `unverified` unless the account has an `account_oidc_identities` row with `email_verified = 1`. It names the first person from its parameters, else the account name, else the email local part. It is idempotent (`trees.auto_provisioned_for` is UNIQUE). |
| Login theme. | A public, read-only authorization request with an unknown client id in the amanapada realm already returned the amanapada login theme (2026 Dec 30). See section 9 and T16. |
| Numbering. | Latest amanapada migration is `035_tree_plan_limits.sql`; latest amanapada QueryRef is 4670. **Next: migration 036, QueryRefs from 4671.** |
| Renumbering (2026 Dec 31). | `amanapada/mcp/migrations/036_query_timeouts_ms.sql` now uses 036. Every amanapada migration number in this plan moves up by one: 036 becomes 037 and 037 becomes 038. The rest of this plan keeps its original numbers. Both this plan and the Stripe checkout plan now start at 037; use the next unused number when implementing, whichever lands first. |

## 3. What the MCP specification says about calls before auth

- [MCP authorization, 2025-11-25](https://modelcontextprotocol.io/specification/2025-11-25/basic/authorization) and [MCP authorization, 2026-07-28](https://modelcontextprotocol.io/specification/2026-07-28/basic/authorization) (the current revision, per [versioning](https://modelcontextprotocol.io/specification/versioning)) both say: "Authorization is OPTIONAL for MCP implementations." For HTTP transports, implementations SHOULD conform to the authorization specification when they support authorization.
- The same pages describe the protected flow: a request without a token gets "HTTP 401 Unauthorized", and the client discovers the authorization server from the `WWW-Authenticate` `resource_metadata` or the well-known metadata.
- Neither page defines a way to mark some tools as callable without a token on an endpoint that requires authorization. A server may run an endpoint with no authorization at all, because authorization is optional, but mixing public and protected tools on one protected endpoint is not specified. **Conclusion:** do not weaken the 401 on `/amanapada/mcp`. Put the registration tools on a separate endpoint that requires no authorization.

Consequence for clients: an MCP client that is configured with the protected URL `/amanapada/mcp` and receives 401 will normally start OAuth. It has no standard way to learn about the registration endpoint. The registration endpoint must therefore be advertised outside the protocol: the Agents help page, `llms.txt`, the directory listing text, and the assistant's own instructions. See section 12.

## 4. Chosen design

### 4.1 Entry point: a separate anonymous endpoint under `/amanapada/mcp/`

Three options were considered.

| Option | Verdict |
| --- | --- |
| Pre-auth tool allowlist on the protected `/amanapada/mcp` | **Rejected.** A client that gets 401 on `initialize` starts OAuth and never lists tools. Answering `initialize` without a token would change the 401 that zero-touch OAuth depends on, and mixed public/protected tools are not in the spec. One mistake in the allowlist would expose a protected tool. |
| Separate small HTTP JSON endpoint only | Workable for agents that can send HTTP, but agents that only speak MCP could not use it. Kept as a second face of the same feature. |
| **Separate anonymous MCP endpoint plus a plain JSON face, both under `/amanapada/mcp/register`** | **Chosen.** The protected endpoint keeps its 401 unchanged. The anonymous endpoint exposes only the registration tools, enforced in C by an explicit tool list, not by Lua. No new Traefik route is needed, because `PathPrefix(/amanapada/mcp)` already routes there. |

Public URLs (served by the MCP pod; Hydrogen sees them without the `/amanapada` prefix):

| Public URL | Hydrogen path | Purpose |
| --- | --- | --- |
| `POST https://www.500nodes.com/amanapada/mcp/register` | `/mcp/register` | Anonymous MCP endpoint (Streamable HTTP). Tools: `start_registration`, `get_registration_status`, `refresh_registration_token`. |
| `POST https://www.500nodes.com/amanapada/mcp/register/start` | `/mcp/register/start` | Plain JSON face of `start_registration`. |
| `POST https://www.500nodes.com/amanapada/mcp/register/status` | `/mcp/register/status` | Plain JSON face of `get_registration_status`. |
| `POST https://www.500nodes.com/amanapada/mcp/register/refresh` | `/mcp/register/refresh` | Plain JSON face of `refresh_registration_token`. |
| `GET https://www.500nodes.com/amanapada/mcp/register/confirm/<nonce>` | `/mcp/register/confirm/<nonce>` | Confirmation landing page. Shows one button. Changes nothing. |
| `POST https://www.500nodes.com/amanapada/mcp/register/confirm/<nonce>` | same | The button press. Confirms this registration. |
| `POST https://www.500nodes.com/amanapada/mcp/register/signin/<setup_token>` | `/mcp/register/signin/<setup_token>` | Optional web sign-in setup after confirmation (section 17.4). Browser only. |

The nonce is in the path, not the query string, so the Keycloak `redirect_uri` can be matched with a trailing `*` wildcard (section 9).

### 4.2 Account creation and confirmation email

1. `start_registration` records a registration row and checks whether the normalized email already belongs to an amanapada account or a Keycloak user.
2. If it is new, the registration script creates the Keycloak user through the Admin REST API with `emailVerified: false`, no password, and attributes naming the registration and the requesting client. It uses a narrowly scoped service account (section 9).
3. It asks Keycloak to send the verification email with `PUT /admin/realms/amanapada/users/{id}/execute-actions-email?client_id=amanapada-agent-registration&redirect_uri=<confirm URL with nonce>&lifespan=86400` and body `["VERIFY_EMAIL"]`. Keycloak sends it through its own SMTP. The email template names the requesting client from the user attribute.
4. The person clicks the link in the email. Keycloak verifies the action token, sets `emailVerified: true`, and redirects the browser to the confirm URL carrying the nonce.
5. The confirm page shows the client product name and an editable agent-name field (section 17.3). It has two buttons: Confirm, and "This wasn't me" (section 17.2). The buttons send a POST. A GET never confirms, so mail scanners and link previewers that open links cannot confirm a registration. The confirmation email shows only the client product name, never the agent name.
6. On POST, Hydrogen checks the nonce (single-use, bound to this registration, not expired) and checks with the Admin API that this Keycloak user now has `emailVerified: true`. Both must hold.

Why the button: automatic confirmation on page load would let a mail security scanner confirm on the person's behalf. **Decided (Andrew, D2, 2026 Dec 30 22:41 PCT):** keep the Confirm button page.

### 4.3 Token for the agent

Chosen: an **amanapada MCP connection token in the existing PAT format**, minted by a new generic Hydrogen function, plus a **rotating refresh secret**.

Why not the OAuth device-code grant: the device flow makes the person open a verification page and sign in to Keycloak. That is more human interaction than one email click, and it needs a browser. Device code stays available for clients that want it through normal OAuth.

Why not token exchange or impersonation: a service account that can mint tokens for any user could mint one for an existing user. That is exactly the power the safety rule forbids. A PAT-like token is minted only by the registration flow, only for the account that registration created.

Model:

- **Decided (Andrew, D1, 2026 Dec 30 22:41 PCT):** 30-day access token and 365-day sliding refresh secret, rotated on every use.
- **Access token:** `pat_amanapada_<43 chars>`, accepted by MCP exactly as today's PATs are (`mcp_try_pat`). Lifetime **30 days** (the existing PAT lifetime "30 days"). It is stored hashed by the existing token store.
- **Refresh secret:** `regr_<43 chars base64url>`, stored as SHA-256 hex in the registration tables. Lifetime **365 days from the last refresh** (sliding). Each refresh issues a new access token and a new refresh secret, and revokes the previous access token. Presenting a refresh secret that was already rotated revokes the whole registration credential (access token and refresh chain), the same reuse rule Keycloak applies to refresh tokens.
- **Delivery:** the token pair is returned **once**, to the poll that presents the correct `poll_secret` after confirmation. Later polls return `confirmed` with `tokens_delivered: true` and no tokens. If the agent loses the response, it must start normal OAuth sign-in, which the person can do because they own the email.
- **Connection count:** the token is a `pat` connection. Its `mcp_connections` row uses `client_id = <token_id>`, so it counts as the Free tier's **1 permanent MCP connection**. On refresh, the connection row's `client_id` is updated from the old `token_id` to the new one in the same transaction, so a refresh never uses a second slot and never trips `replace_required`.
- **Expiry:** if the access token expires and the agent does not refresh, MCP answers 401. If the refresh secret lapses after 365 days unused, the person reconnects the agent with normal OAuth sign-in.
- **Revocation:** the person can revoke the connection in the amanapada connections page (4654 sets `revoked_at`; policy 4652 then returns `revoked`). Revoking also revokes the PAT and the refresh chain (section 7.6).

### 4.4 Existing email: never grant access

If the normalized email already belongs to an amanapada account (QueryRef 4665 lookup, which covers contacts and verified identities) or to any Keycloak user in the realm (Admin API `GET /users?email=<email>&exact=true`, and the same for the normalized form when it differs):

- No Keycloak user is created or changed. No email verification is sent. No token can ever be issued for this registration.
- The registration row is stored with `outcome = 'existing'`.
- The `start_registration` response is **identical** to the response for a new email: same fields, same message, same HTTP status.
- `get_registration_status` returns `pending` until the registration expires, then `expired`. It never returns `refused` for this case and never returns tokens.
- Response timing is equalized: the existing-email path performs the same number of database calls and one Admin API read, and the new-email path performs the Admin API create and send. Both paths sleep until at least `MinResponseMs` (default 800 ms) has passed, so timing does not reveal which path ran. This reduces, but cannot perfectly remove, timing differences. **Uncertainty:** measure it in the acceptance test.
- The owner gets an **in-app notification** in amanapada, shown at their next web sign-in (section 17.1). No email is sent for this case. **Decided (Andrew, D3, 2026 Dec 30 22:41 PCT).**
- The message returned to the agent always says that if the person already has an amanapada account, they should connect with the normal sign-in. It says this for every registration, so it reveals nothing.

Also treated as existing: a normalized email that already has a pending, unexpired registration. The second request gets the same response, sends no second confirmation email, and the first registration stays the only one that can be confirmed. This stops two agents racing for one new address.

Also treated as existing: a Keycloak user that exists but is unverified, unless that user was created by an earlier agent registration that expired (attribute `agent_registration_id` present and that registration expired). In that case the expired Keycloak user is reused: update its attributes to the new registration and send a new confirmation email. Otherwise an abandoned web sign-up could be taken over by an agent.

After a "This wasn't me" block ends, the Keycloak user created by that declined registration may also be reused if its `agent_registration_id` matches the declined registration, it has no amanapada account, and it has no credentials. Re-enable it, update its attributes, set `emailVerified: false`, and send a new confirmation email. Otherwise treat it as existing.

### 4.5 Free tree on confirmation

On the confirm POST, after the nonce and `emailVerified` checks pass, in one database transaction:

1. Create the amanapada account and link the Keycloak identity `(iss, sub)` with `email_verified = 1`, using the same account creation and email-key claim the OIDC linker uses (4666 claim, #083 create, 4667 finish, #081 link identity, 4668 contact). If the email key was claimed by someone else between start and confirm (for example the person signed up on the web meanwhile), **do not link**. Mark the registration `existing` and issue nothing.
2. Store the registration name on the account (`first_name`, `last_name`).
3. Call `amanapada.provision_free_tree(account_id, first, last)`. The identity is verified by now, so it creates the Free tree, makes the account curator, and makes the person the first person.
4. Mint the access token and refresh secret, insert the `mcp_connections` row for the token with `agent_name` set to the name approved on the confirm page, and store the encrypted token pair for one-time delivery.
5. Mark the registration `confirmed`, and store a separate single-use web sign-in setup token hash valid for 15 minutes. Show the optional setup choice only to the browser that confirmed (section 17.4).

The account creation in step 1 runs inside the registration script, not through the Hydrogen OIDC linker, because there is no browser callback and no Keycloak token. The script calls the same SQL functions and QueryRefs, so the email-key race rules stay the same. The global brake (4669) is checked before creating the Keycloak user at start, and again before creating the account at confirm.

The agent's next poll returns the tokens. Its first call to `/amanapada/mcp` with the access token is bound to the new account and tree.

## 5. Sequence diagram

~~~mermaid
sequenceDiagram
    autonumber
    actor P as Person
    participant A as AI assistant (MCP client)
    participant R as Anonymous registration endpoint<br/>/amanapada/mcp/register
    participant DB as amanapada database
    participant K as Keycloak (amanapada realm)
    participant M as Protected MCP endpoint<br/>/amanapada/mcp

    P->>A: Let's start working on my family tree with amanapada
    A->>P: What name and email should I use?
    P->>A: Name and email
    A->>R: start_registration(name, email, client_name, agent_name)
    R->>DB: brake, per-IP, per-email limits; lookup normalized email (4665) and pending rows
    R->>K: service account: find user by email
    alt email already belongs to an account or Keycloak user
        R->>DB: store registration outcome=existing
        R->>DB: in-app notice for the owner (4683), no email
    else new email
        R->>DB: store registration outcome=new, poll_secret hash, nonce hash, expiry 24 h
        R->>K: create user emailVerified=false, attributes registration_id, client_name
        R->>K: execute-actions-email VERIFY_EMAIL, redirect_uri = confirm URL with nonce
        K-->>P: confirmation email showing only the client product name
    end
    R-->>A: registration_id, poll_secret, poll_interval, expires_at, same message either way
    loop every poll_interval seconds
        A->>R: get_registration_status(registration_id, poll_secret)
        R-->>A: pending
    end
    P->>K: clicks link in email
    K->>K: verify action token, set emailVerified=true
    P->>R: redirected to confirm page with nonce (GET shows editable agent name, changes nothing)
    P->>R: POST confirm (approved agent name)
    R->>DB: check nonce single-use, bound, unexpired
    R->>K: read user emailVerified
    R->>DB: create account, link verified identity, email key, contact
    R->>DB: provision_free_tree(account, first, last)
    R->>DB: mint PAT (30 days), refresh secret, mcp_connections row, store encrypted tokens
    R-->>P: Confirmed. Optional web sign-in setup, or skip
    opt person chooses a web sign-in method
        P->>R: POST sign-in setup (passkey, password, or password and authenticator)
        R->>K: request single-use execute-actions link for this new user
        R-->>P: 303 to Keycloak action link (browser only; never given to the agent)
        P->>K: set up passkey, password, or password plus authenticator app (1Password or another)
        K-->>P: redirect to amanapada home
    end
    A->>R: get_registration_status(registration_id, poll_secret)
    R->>DB: mark tokens delivered
    R-->>A: confirmed, access_token, refresh_token, expires_in
    A->>M: tools/call search_people, Authorization: Bearer pat_...
    M->>DB: mcp_try_pat, #184 session claims, policy 4652
    M-->>A: results from the new Free tree
    Note over A,R: Before the 30-day access token expires
    A->>R: refresh_registration_token(refresh_token)
    R->>DB: rotate refresh secret, new PAT, move connection row to new token_id
    R-->>A: new access_token, new refresh_token
~~~

## 6. Hydrogen: generic PreAuth registration feature [Hydrogen]

Hydrogen stays generic and project-agnostic. No amanapada name, URL, realm or QueryRef is compiled in. Everything is configuration. With the block absent or `Enabled: false`, no route is registered and behaviour is exactly as today.

### 6.1 Configuration: `MCP.PreAuthRegistration`

| Key | Type | Default | Validation | When absent or disabled |
| --- | --- | --- | --- | --- |
| `Enabled` | bool | `false` | If true, requires `MCP.Enabled`, `MCP.Database`, `Path`, `Script`, `TokenDatabase`, `EncryptionKey`. | No routes. |
| `Path` | string | `""` | Must start with `MCP.Path` + `/`, no trailing slash, not equal to `MCP.Path`. | — |
| `Script` | string | `""` | `Group.Name` of a Lua script in the script registry. The script is **not** an MCP tool (`mcp_access = 0`). | — |
| `ConfirmPathSuffix` | string | `"/confirm"` | Starts with `/`. | — |
| `TokenDatabase` | string | `""` | `[A-Za-z0-9_-]{1,64}`; the database name inside minted `pat_` secrets. | — |
| `TokenLifetime` | string | `"30d"` | `"1d"`, `"30d"` or `"1y"`. | — |
| `TokenRoles` | string | `""` | Comma-separated role ids used as the PAT role ceiling. Empty means the account's roles at mint time. Implementation must confirm the token store accepts an empty ceiling; otherwise configure the ids. | — |
| `RefreshLifetimeDays` | int | `365` | `1..3650`, sliding from last refresh. | — |
| `RegistrationTtlSeconds` | int | `86400` | `600..86400`. Never longer than the 1-day unverified deletion. | — |
| `PollIntervalSeconds` | int | `5` | `2..60`. | — |
| `PollMinIntervalSeconds` | int | `3` | `1..60`. Polls faster than this get `slow_down`. | — |
| `EncryptionKey` | string | `""` | `${env.NAME}` allowed; must decode to 32 bytes when enabled. Encrypts the token pair held for one-time delivery (HOD1, purpose `"preauth_registration"`). | — |
| `TrustedProxyHops` | int | `0` | `0..5`. `0`: client IP is the socket peer. `N`: client IP is the Nth address from the right of `X-Forwarded-For`. | Socket peer. |
| `MinResponseMs` | int | `800` | `0..5000`. | — |
| `MaxBodyBytes` | int | `8192` | `1024..65536`. | — |
| `AllowedOrigins` | array of strings | `[]` | Browser origins allowed by CORS. Empty: no CORS headers. | — |
| `ConfirmPageTitle` | string | `"Confirm registration"` | 1..120 chars. | — |
| `ServiceName` | string | `""` | Shown on the confirm page, 0..80 chars. | — |
| `EditableAgentName` | bool | `false` | Adds the editable `agent_name` field to the confirm form. amanapada: `true`. | No editable field. |
| `DeclineEnabled` | bool | `false` | Adds the decline button to the confirm form. amanapada: `true`. | No decline button. |
| `SignInSetupEnabled` | bool | `false` | Adds `POST <Path>/signin/<setup_token>` and the setup choice on the confirmed page. amanapada: `true`. | No sign-in setup route. |
| `SignInSetupRedirectOrigin` | string | `""` | Required when `SignInSetupEnabled`. Exact `https://` origin; a redirect returned by the script must start with this origin plus `/realms/`. amanapada: `"https://www.500passwords.com"`. | — |

New `MCP.TrustedProxyHops`: int, default `0`, `0..5`, same meaning, for calls on the protected MCP endpoint.

amanapada values: `Enabled: true`, `Path: "/mcp/register"`, `Script: "Amanapada.registration"`, `TokenDatabase: "amanapada"`, `TokenLifetime: "30d"`, `RefreshLifetimeDays: 365`, `RegistrationTtlSeconds: 86400`, `PollIntervalSeconds: 5`, `PollMinIntervalSeconds: 3`, `EncryptionKey: "${env.HYDROGEN_REGISTRATION_KEY}"`, `ServiceName: "amanapada"`. `TrustedProxyHops`: **[Operator/Garnet]** set to the number of trusted proxies in front of the MCP pod (expected 1 for Traefik; verify from the pod's view before enabling).

### 6.2 `_hydrogen.client_ip` [Hydrogen]

- Add `client_ip` (string) to `params._hydrogen` for every MCP tool call, including calls on the anonymous registration endpoint, and to the registration script invocation.
- Source as configured above. Normalize IPv4-mapped IPv6 to IPv4. Invalid or missing: `""`.
- Existing deployments see one new field and no behaviour change.

### 6.3 Anonymous MCP endpoint behaviour [Hydrogen]

- Accepts `POST <Path>` with JSON-RPC. Supports `initialize`, `notifications/initialized`, `ping`, `tools/list`, `tools/call`. Stateless: no server-side session.
- To carry the client name from `initialize` to a later `tools/call`, `initialize` returns an `Mcp-Session-Id` when `params.clientInfo.name` is present. Its value is `base64url({"n":<clientInfo.name truncated to 120 characters>,"e":<unix time + 86400>})`, a dot, and a base64url HMAC-SHA256 under a key derived from `EncryptionKey` with purpose `"preauth_client_name"`. It grants no access, and any pod can verify it. A missing, invalid, or expired value is ignored. Hydrogen passes the name as `_hydrogen.client_info_name`. If the current request carries `params._meta["io.modelcontextprotocol/clientInfo"].name`, that value takes precedence.
- `tools/list` returns exactly the three registration tools, with the schemas in section 8. No other script is reachable. A `tools/call` naming any other tool returns JSON-RPC error `-32602` "Unknown tool".
- An `Authorization` header, if present, is ignored. The endpoint never returns 401.
- `GET <Path>` returns 405. `OPTIONS` returns 204 with CORS headers only when `AllowedOrigins` is non-empty.
- Protocol versions: the same list the protected endpoint supports.
- Each tool call invokes `Script` with `params = { action: "start" | "status" | "refresh", arguments: {...}, _hydrogen: { client_ip, protocol_version, registration_endpoint: true } }`. The script returns `{ http_status, body }`. For MCP, `body` becomes the tool result (`structuredContent` = body, `content[0].text` = compact JSON), with `isError: true` when `http_status >= 400`. Transport-level limits (429, 503) are returned as HTTP status codes with `Retry-After` on both faces.
- The plain JSON faces accept the tool arguments as the request body and return `body` with `http_status`. `Content-Type: application/json` is required; otherwise 415. Bodies over `MaxBodyBytes`: 413.

### 6.4 Confirmation pages [Hydrogen]

- `GET <Path><ConfirmPathSuffix>/<nonce>`: nonce must match `[A-Za-z0-9_-]{43}`, else a 404 page. Calls `Script` with `action: "confirm_view"`, `arguments: { nonce }`. Renders a minimal HTML page with no external resources and headers `Cache-Control: no-store`, `Referrer-Policy: no-referrer`, `X-Frame-Options: DENY`, `Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'`. The page shows the client name and a form with one button that POSTs to the same URL. It does not change state.
- The confirm page has one `application/x-www-form-urlencoded` form with an editable text input `agent_name` (`required`, `maxlength="40"`, prefilled with the requested name, HTML-escaped) and two submit buttons: `name="intent" value="confirm"` and `name="intent" value="decline"`.
- `POST` same URL: `intent=confirm` (or absent) calls `action: "confirm"` with `arguments: { nonce, agent_name }`; `intent=decline` calls `action: "decline"` with `arguments: { nonce }`; any other value returns 400. Decline must be enabled to be accepted. Hydrogen rejects other or duplicate form fields. Renders the returned state: `confirmed`, `already_confirmed`, `expired`, `invalid`, `not_verified`, `existing`, `declined`, `invalid_agent_name`. For `invalid_agent_name`, the form is shown again with the error and the nonce remains unused.
- `POST <Path>/signin/<setup_token>`: only when `SignInSetupEnabled`. Accepts one form field `method`: `passkey`, `password`, `password_totp`, or `skip`. Calls `action: "signin_setup"`. The script returns an HTML state or `{ redirect: "<url>" }`. Hydrogen answers a redirect with HTTP 303 only if the URL matches `SignInSetupRedirectOrigin`, and sends `Cache-Control: no-store` and `Referrer-Policy: no-referrer`. Apply the same Origin/Referer check as the confirm POST. Never log the setup token or redirect URL.
- The confirmed page renders the sign-in setup form when the script returns `setup_token`. This token never appears in any MCP or JSON tool response.
- `not_verified`: the nonce is valid but Keycloak says the email is not verified (the confirm URL was opened without the email link). Show "Open the link in the confirmation email first." Do not consume the nonce.
- `existing`: the email became an account between start and confirm. Show "This email already has an amanapada account. Connect your assistant with the normal sign-in." Only the mailbox owner sees this page, so it may say this.
- The POST must carry `Origin` or `Referer` of the same site when either header is present; otherwise 403. This blocks cross-site form posts.

### 6.5 Token functions [Hydrogen]

New internal functions, used only by the registration feature:

- `registration_token_mint(database, account_id, name, lifetime, roles, &secret, &token_id)`: uses the existing PAT secret generation, hashing and insert, without a JWT session. Name `agent-registration-<registration_id>`.
- `registration_token_revoke(database, token_id)`: same effect as `POST /api/auth/tokens/revoke` for that token.
- Refresh secrets, poll secrets and nonces: 32 random bytes, base64url without padding (43 chars), stored as lowercase SHA-256 hex. Compare in constant time.
- Token pair held for delivery: encrypted with `EncryptionKey`, deleted when delivered or when the registration expires.
- Lua access: the registration script needs to mint and revoke. Expose `H.registration.mint_token(account_id, name)` and `H.registration.revoke_token(token_id)`, callable **only** while the registration script runs (any other script gets `not_allowed`). `mint_token` returns `{ token, token_id, expires_in }`.

### 6.6 Logging [Hydrogen]

Never log poll secrets, nonces, sign-in setup tokens, action-token URLs, tokens, refresh secrets, or full email addresses. Log registration id, outcome, action, client IP hash (first 16 hex chars of SHA-256 of the IP), and Keycloak HTTP status. Log `LOG_LEVEL_ALERT` when the global brake refuses a registration, at most once per minute per pod.

## 7. amanapada database: migration 036 [amanapada]

File: `amanapada/mcp/migrations/036_agent_registration.sql`. Idempotent and additive. QueryRefs **4671–4692**. Section 17 defines the additional tables and QueryRefs 4683–4692. Database time for every comparison.

### 7.1 Tables

```sql
CREATE TABLE IF NOT EXISTS amanapada.agent_registrations (
  registration_id     TEXT PRIMARY KEY,              -- 'reg_' + 22 chars base64url, random
  poll_secret_hash    TEXT NOT NULL,                 -- sha256 hex of the poll secret
  nonce_hash          TEXT UNIQUE,                   -- sha256 hex of the confirm nonce; NULL for outcome 'existing'
  outcome             TEXT NOT NULL CHECK (outcome IN ('new', 'existing')),
  status              TEXT NOT NULL CHECK (status IN ('pending', 'confirmed', 'expired', 'refused', 'existing')),
  email               TEXT NOT NULL,                 -- as entered, trimmed
  normalized_email    TEXT NOT NULL,
  first_name          TEXT NOT NULL,
  last_name           TEXT NOT NULL DEFAULT '',
  client_name         TEXT NOT NULL DEFAULT '',      -- sanitized requesting client name
  agent_name          TEXT NOT NULL DEFAULT 'Assistant', -- requested agent name; never put in the email
  approved_agent_name TEXT,                          -- set on confirmation; history reads mcp_connections.agent_name instead
  connection_id       BIGINT,                        -- stable amanapada.mcp_connections.connection_id
  setup_token_hash    TEXT UNIQUE,                   -- web sign-in setup, browser only
  setup_expires_at    TIMESTAMPTZ,
  signin_setup_method TEXT CHECK (signin_setup_method IN ('passkey', 'password', 'password_totp', 'skip')),
  client_ip_hash      TEXT NOT NULL DEFAULT '',
  keycloak_user_id    TEXT,                          -- set for outcome 'new'
  account_id          INT,
  tree_id             INT,
  access_token_id     INT,                           -- current PAT token_id
  tokens_enc          TEXT,                          -- encrypted token pair until delivered
  tokens_delivered_at TIMESTAMPTZ,
  refresh_expires_at  TIMESTAMPTZ,
  credential_revoked_at TIMESTAMPTZ,
  last_poll_at        TIMESTAMPTZ,
  poll_count          INT NOT NULL DEFAULT 0,
  created_at          TIMESTAMPTZ NOT NULL DEFAULT NOW(),
  expires_at          TIMESTAMPTZ NOT NULL,
  confirmed_at        TIMESTAMPTZ
);
CREATE INDEX IF NOT EXISTS idx_agent_reg_norm_email ON amanapada.agent_registrations (normalized_email, created_at);
CREATE INDEX IF NOT EXISTS idx_agent_reg_ip ON amanapada.agent_registrations (client_ip_hash, created_at);
CREATE INDEX IF NOT EXISTS idx_agent_reg_expires ON amanapada.agent_registrations (expires_at) WHERE status = 'pending';

CREATE TABLE IF NOT EXISTS amanapada.agent_registration_refresh (
  refresh_hash     TEXT PRIMARY KEY,                 -- sha256 hex
  registration_id  TEXT NOT NULL REFERENCES amanapada.agent_registrations (registration_id) ON DELETE CASCADE,
  issued_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
  rotated_at       TIMESTAMPTZ,                      -- set when replaced; reuse of a rotated secret revokes the chain
  revoked_at       TIMESTAMPTZ
);
CREATE INDEX IF NOT EXISTS idx_agent_reg_refresh_reg ON amanapada.agent_registration_refresh (registration_id);

CREATE TABLE IF NOT EXISTS amanapada.agent_registration_ip_counters (
  client_ip_hash  TEXT NOT NULL,
  window_start    TIMESTAMPTZ NOT NULL,              -- start of the hour, database time
  starts          INT NOT NULL DEFAULT 0,
  PRIMARY KEY (client_ip_hash, window_start)
);
```

`status = 'existing'` is internal. It is never returned to the agent; the status tool maps it to `pending` before expiry and `expired` after.

### 7.2 QueryRefs

| Ref | Name | Parameters | Returns / effect |
| --- | --- | --- | --- |
| 4671 | Registration start | `REGISTRATION_ID`, `POLL_HASH`, `NONCE_HASH`, `OUTCOME`, `EMAIL`, `EMAIL_KEY`, `FIRST`, `LAST`, `CLIENT_NAME`, `AGENT_NAME`, `IP_HASH`, `TTL_SECONDS` | Takes a transaction lock on `EMAIL_KEY` (the same lock as 4686) and refuses with `blocked = 1` if 4687 would find an active block. Inserts the row with `expires_at = NOW() + TTL`. Returns `registration_id`, `expires_at`. For `OUTCOME = 'existing'`, `NONCE_HASH` is NULL. |
| 4672 | Pending registration for email | `EMAIL_KEY` | `registration_id` of a `pending` row with the same normalized email and `expires_at > NOW()`, if any. |
| 4673 | Set Keycloak user | `REGISTRATION_ID`, `KC_USER_ID` | Stores the Keycloak user id after creation. |
| 4674 | Registration status for poll | `REGISTRATION_ID`, `POLL_HASH`, `POLL_MIN_SECONDS` | Checks id and poll hash (returns `found = 0` otherwise). Updates `last_poll_at`, `poll_count`. Returns `found`, `status`, `too_fast` (1 when the previous poll was less than `POLL_MIN_SECONDS` ago), `expires_at`, `tokens_enc`, `tokens_delivered_at`, `client_name`, `approved_agent_name`, `connection_id`, `tree_id`. Marks an overdue `pending` row `expired`. |
| 4675 | Mark tokens delivered | `REGISTRATION_ID` | Sets `tokens_delivered_at = NOW()`, `tokens_enc = NULL` only if `tokens_delivered_at IS NULL`; returns `delivered_now` (1 for the winner). Two simultaneous polls deliver once. |
| 4676 | Confirm view | `NONCE_HASH` | Returns `status`, `outcome`, `client_name`, `agent_name`, `keycloak_user_id`, `expires_at`. Changes nothing. |
| 4677 | Confirm claim | `NONCE_HASH` | Locks the row (`FOR UPDATE`). Returns `registration_id`, `status`, `outcome`, `email`, `normalized_email`, `first_name`, `last_name`, `keycloak_user_id`, `expires_at`, and sets an internal `confirming` marker by `confirmed_at` left NULL and status unchanged; a second concurrent confirm waits and then sees `confirmed`. |
| 4678 | Confirm finish | `REGISTRATION_ID`, `ACCOUNT_ID`, `TREE_ID`, `TOKEN_ID`, `TOKENS_ENC`, `REFRESH_HASH`, `REFRESH_DAYS`, `APPROVED_AGENT_NAME`, `SETUP_HASH` | Sets `status = 'confirmed'`, account, tree, token id, encrypted tokens, `confirmed_at = NOW()`, `nonce_hash = NULL` (single use), inserts the refresh row, sets `refresh_expires_at`. Stores `approved_agent_name`, `setup_token_hash = SETUP_HASH`, `setup_expires_at = NOW() + INTERVAL '15 minutes'`. Inserts `mcp_connections` with `token_kind = 'pat'`, `client_id = TOKEN_ID::text`, `tree_id = TREE_ID`, `label = APPROVED_AGENT_NAME`, and `agent_name = APPROVED_AGENT_NAME`; stores the new `connection_id` on the registration. |
| 4679 | Confirm existing | `REGISTRATION_ID` | Sets `status = 'existing'`, `nonce_hash = NULL`. Used when the email key belongs to another account at confirm time. The script then calls 4683 to notify that account. |
| 4680 | Refresh rotate | `REFRESH_HASH`, `NEW_REFRESH_HASH`, `NEW_TOKEN_ID`, `REFRESH_DAYS` | If the hash is current and not revoked and not expired: marks it rotated, inserts the new hash, revokes nothing else, updates `access_token_id`, moves the `mcp_connections` row `client_id` from old to new token id, extends `refresh_expires_at`. Returns `result` = `ok` with `registration_id`, `account_id`, `old_token_id`; or `reused`; or `invalid`. On `reused`, sets `credential_revoked_at` and revokes all refresh rows of that registration, and returns `account_id`, `access_token_id` so the caller revokes the PAT and sets `mcp_connections.revoked_at`. |
| 4681 | Per-IP start counter | `IP_HASH`, `WINDOW_SECONDS` (3600) | Increments and returns `starts` for this IP in the current hour. |
| 4682 | Registration brake counter | `WINDOW_SECONDS` (3600) | `new_accounts`: rows in `account_oidc_identities` created in the window (same as 4669) **plus** `pending` agent registrations with `outcome = 'new'` created in the window. Used so unconfirmed registrations count against the global brake. |

Email limits use existing data: count `agent_registrations` rows for the normalized email in the last 24 hours inside 4671's caller (the script reads 4672 and counts with a plain query through `H.altquery_sync`, as other amanapada scripts do). In-app notices are throttled by 4683 (section 17.1).

Cleanup, run by the daily job: delete `agent_registrations` rows 7 days after `expires_at` when not confirmed; keep confirmed rows (they hold the refresh chain) until `credential_revoked_at` or `refresh_expires_at` is more than 30 days past; delete IP counter rows older than 2 days; delete expired rows from `agent_registration_blocks`; delete in-app notices 90 days after creation, or when the recipient account is deleted. Keep `mcp_connections` rows that history refers to, including revoked ones.

### 7.3 Account creation from the script

The script creates the account with the same SQL the linker uses: 4666 claim on the normalized email, #083 create account, 4667 finish, #081 link identity with `email_verified = 1`, 4668 contact. Then `provision_free_tree`. If the claim shows the key belongs to an existing account, call 4679 and stop. The identity row must carry `issuer = https://www.500passwords.com/realms/amanapada` and `subject = <keycloak user id>`, so a later normal OAuth sign-in by the same person maps to this account.

### 7.4 Roles

The minted PAT's role ceiling is the account's roles at mint time, the same as a PAT the person creates. New owners are curators of their Free tree.

### 7.5 Name

`name` from registration is split on the last space: the last word is `last_name`, the rest is `first_name`. A single word gives `first_name` only. Trim, remove control characters, max 60 characters each. The name is display text only.

### 7.6 Revocation from the connections page

When 4654 revokes a `pat` connection whose `client_id` is the `access_token_id` of a confirmed registration, also revoke that PAT and set `credential_revoked_at`. Implement this in migration 036 by extending the 4654 query, keeping its current behaviour for every other row.

## 8. Tool contracts [amanapada Lua, schemas served by Hydrogen]

Script: `mcp/lua/registration.lua`, registered as `Amanapada.registration`, `mcp_access: 0`, `invokable: 0`. It is reached only through the registration feature.

### 8.1 `start_registration`

Description for `tools/list`: "Start a new amanapada archive for a person who does not have one yet. Ask the person for their name and email first. You may also suggest an agent name. A confirmation email is sent to that address. Poll get_registration_status until it returns confirmed. If the person already has an amanapada account, connect with the normal amanapada sign-in instead."

Annotations: `title: "Start registration"`, `readOnlyHint: false`, `destructiveHint: false`, `idempotentHint: false`, `openWorldHint: true`.

Input schema:

```json
{
  "type": "object",
  "additionalProperties": false,
  "required": ["name", "email"],
  "properties": {
    "name": { "type": "string", "minLength": 1, "maxLength": 120, "description": "The person's name, as they want it shown." },
    "email": { "type": "string", "minLength": 3, "maxLength": 254, "description": "The person's email address. The confirmation email goes here." },
    "client_name": { "type": "string", "maxLength": 60, "description": "Name of the app asking, for example Grok Bot. Shown in the confirmation email." },
    "client_id": { "type": "string", "minLength": 1, "maxLength": 255, "description": "Optional OAuth client id of this app in the amanapada realm, from DCR or CIMD. Used only to read the registered client name; it grants nothing." },
    "agent_name": { "type": "string", "minLength": 1, "maxLength": 40, "description": "Optional name shown in change history to tell this agent's edits from the person's own edits. Defaults to the client name. The person can change it when confirming." }
  }
}
```

`client_name` resolution is in section 17.3: the registered name of `client_id` if one was supplied and found, else the supplied `client_name`, else `_hydrogen.client_info_name`, else "An AI assistant". Sanitize: letters, digits, spaces, and `. _ - '`, collapse spaces, max 60. Escape every value placed in HTML or email. The agent name uses the separate rules in section 17.3.

Output (`structuredContent`), HTTP 200:

```json
{
  "registration_id": "reg_8fK2mQ0xV7pL3nT9sB1cYw",
  "poll_secret": "rps_<43 chars>",
  "status": "pending",
  "poll_interval_seconds": 5,
  "expires_at": "2026-12-31T22:30:00Z",
  "message": "If this address can receive a new amanapada confirmation, an email has been sent. Ask the person to open it and confirm. If they already have an amanapada account, connect with the normal amanapada sign-in instead. Keep poll_secret private and poll get_registration_status every poll_interval_seconds."
}
```

The poll secret is returned with prefix `rps_`. `expires_at` is UTC ISO 8601 in the protocol; docs shown to people use PCT.

Errors (tool result `isError: true`, or HTTP status on the JSON face):

| Code | HTTP | When |
| --- | --- | --- |
| `invalid_name` | 400 | Missing, empty after trim, or too long. |
| `invalid_agent_name` | 400 | `agent_name` supplied but empty after trimming, longer than 40 characters, or containing a character not allowed by section 17.3. |
| `registration_blocked` | 403 | The email owner declined an earlier agent registration for this normalized email, and the block is still active. `Retry-After` and `retry_after_seconds` give the remaining time. No email is sent. |
| `invalid_email` | 400 | Not a syntactically valid address, or `normalized_email` is NULL. |
| `rate_limited` | 429 | Per-IP start limit or per-email send limit. `Retry-After` and `retry_after_seconds`. Does not say which limit. |
| `signup_paused` | 503 | Global brake (4682) at or above 7200, or brake query error. `Retry-After: 300`. |
| `registration_unavailable` | 503 | Keycloak Admin API or database error. Nothing is left half-created: if the Keycloak user was created but the email failed, keep the row pending; the person can ask again after expiry. |
| `invalid_request` | 400 | Unknown field or wrong type. |

### 8.2 `get_registration_status`

Description: "Check a registration started with start_registration. Returns pending, confirmed, expired, or refused. When confirmed, the access token and refresh token are returned once. Send the access token as a Bearer token to the amanapada MCP endpoint."

Annotations: `title: "Registration status"`, `readOnlyHint: false` (it records delivery), `idempotentHint: false`.

Input schema:

```json
{
  "type": "object",
  "additionalProperties": false,
  "required": ["registration_id", "poll_secret"],
  "properties": {
    "registration_id": { "type": "string", "pattern": "^reg_[A-Za-z0-9_-]{22}$" },
    "poll_secret": { "type": "string", "pattern": "^rps_[A-Za-z0-9_-]{43}$" }
  }
}
```

Outputs, HTTP 200:

```json
{ "status": "pending", "poll_interval_seconds": 5, "expires_at": "2026-12-31T22:30:00Z" }
```

```json
{
  "status": "confirmed",
  "tokens_delivered": false,
  "token_type": "Bearer",
  "access_token": "pat_amanapada_<43 chars>",
  "expires_in": 2592000,
  "refresh_token": "regr_<43 chars>",
  "refresh_expires_in": 31536000,
  "mcp_url": "https://www.500nodes.com/amanapada/mcp",
  "tree_id": 123,
  "connection_id": 456,
  "agent_name": "Grok Bot",
  "message": "Confirmed. Store both tokens securely. Use refresh_registration_token on the registration endpoint before the access token expires."
}
```

```json
{ "status": "confirmed", "tokens_delivered": true, "message": "The tokens for this registration were already delivered. If they were lost, connect with the normal amanapada sign-in." }
```

```json
{ "status": "expired", "message": "This registration expired. Start again with start_registration, or connect with the normal amanapada sign-in." }
```

```json
{ "status": "refused", "message": "This registration was cancelled." }
```

`refused` is used only when the mailbox owner pressed "This wasn't me" on the confirm page (section 10.3) or an operator cancelled it. It is never used for an existing email.

Errors:

| Code | HTTP | When |
| --- | --- | --- |
| `registration_not_found` | 404 | Unknown id **or** wrong poll secret. Same response for both. |
| `slow_down` | 429 | Polled sooner than `PollMinIntervalSeconds`. `poll_interval_seconds` increases by 5 for that client. |
| `invalid_request` | 400 | Bad format. |

### 8.3 `refresh_registration_token`

Description: "Exchange a registration refresh token for a new access token and a new refresh token. The old tokens stop working. If a refresh token is used twice, the connection is revoked."

Input schema:

```json
{
  "type": "object",
  "additionalProperties": false,
  "required": ["refresh_token"],
  "properties": { "refresh_token": { "type": "string", "pattern": "^regr_[A-Za-z0-9_-]{43}$" } }
}
```

Output, HTTP 200:

```json
{
  "token_type": "Bearer",
  "access_token": "pat_amanapada_<43 chars>",
  "expires_in": 2592000,
  "refresh_token": "regr_<43 chars>",
  "refresh_expires_in": 31536000
}
```

Errors:

| Code | HTTP | When |
| --- | --- | --- |
| `invalid_grant` | 400 | Unknown, expired, or revoked refresh token. |
| `invalid_grant` | 400 | Reused (already rotated) refresh token. The credential is revoked. Same response, so reuse is not distinguishable. |
| `rate_limited` | 429 | More than 30 refresh calls per hour per registration. |

### 8.4 Script actions for the confirm pages

- `confirm_view`: returns `{ state: "ready" | "already_confirmed" | "expired" | "invalid", client_name, agent_name }`.
- `confirm`: validates `agent_name` first (an omitted field, only possible if `EditableAgentName` is false, uses the requested name; an empty submitted field is `invalid_agent_name`). Then performs section 4.5 and returns `{ state: "confirmed" | "already_confirmed" | "expired" | "invalid" | "not_verified" | "existing" | "invalid_agent_name", setup_token? }`.
- `decline`: required. Performs section 17.2 and returns `{ state: "declined" | "already_confirmed" | "expired" | "invalid" | "not_verified" }`.
- `signin_setup`: performs section 17.4 and returns `{ redirect }` or `{ state: "skipped" | "setup_expired" | "setup_email_sent" | "registration_unavailable" }`.

## 9. Keycloak setup [Operator/Garnet]

Do not change realm settings without Andrew's OK. Report current values first.

1. **Service account client** `amanapada-registration-service`: confidential, service accounts enabled, standard flow off, direct access grants off, implicit off. Client credentials only.
2. **Roles:** give its service account only `realm-management` roles `manage-users`, `view-users`, and `query-users`. Add `view-clients` only to read the registered name of an optional `client_id`; the script must not list or change clients otherwise. No `realm-admin`, no impersonation, no `manage-clients`. `manage-users` can edit any user, which is more than this flow needs; the script must only create users, set attributes on users it created (identified by attribute `agent_registration_id`), send execute-actions-email, and read users. **Uncertainty:** whether Keycloak fine-grained admin permissions can narrow this further in 26.8.2. Report what is possible.
3. **Secret:** store the client secret in the MCP pod secret as `AMANAPADA_KC_REG_CLIENT_SECRET`. The script reads it from the environment only if Hydrogen Lua can read environment variables; **uncertainty**, check. If not, Garnet mounts it as a file the script cannot read and Hydrogen needs a generic secret injection. Resolve before building; do not put the secret in the config file or the repository.
4. **Redirect client** `amanapada-agent-registration`: public client, no flows enabled except what Keycloak requires to accept it as the `client_id` of an action-token redirect. Valid redirect URIs: `https://www.500nodes.com/amanapada/mcp/register/confirm/*` and `https://www.500nodes.com/amanapada/` (return address after web sign-in setup). Confirm that Keycloak accepts the trailing wildcard and keeps the nonce path when redirecting. If it does not, stop and report; do not loosen the redirect to the whole site.
5. **Action token lifespan:** pass `lifespan=86400` so the email link lasts 24 hours, matching registration expiry. Check the realm's default action token lifespan for email verification and report it.
6. **Email theme:** add the templates in section 10 to the amanapada email theme. If the realm has no custom email theme, report that before adding one.
7. **Unverified cleanup:** the existing 1-day deletion of unverified Keycloak users also removes users created by agent registration that were never confirmed. Registrations expire at 24 hours, so the two agree.
8. **Existing email settings:** report `duplicateEmailsAllowed` and `loginWithEmailAllowed` (already an open follow-up). The existing-email check relies on Keycloak treating one email as one user.
9. **Routing:** confirm `/amanapada/mcp/register` and subpaths reach the MCP pod (they returned Hydrogen 404 today) and are not behind oauth2-proxy. Add Traefik limits in section 11.
10. **Login theme:** the Keycloak login theme already applies to unknown clients. A public, read-only authorization request to the amanapada realm with `client_id=no-such-client-xyz` returned the amanapada login theme (2026 Dec 30). Keep the theme at realm level (`loginTheme = amanapada`); T16 verifies it read-only.
11. **Web sign-in (D7):** set up the Keycloak options and the direct action-link provider in section 17.4. Report current values before changing any realm setting.

Keycloak calls made by the script (`H.http`):

| Step | Call |
| --- | --- |
| Service token | `POST /realms/amanapada/protocol/openid-connect/token`, `grant_type=client_credentials`. Cache in the database or per pod until 30 s before expiry. |
| Find user | `GET /admin/realms/amanapada/users?email=<urlencoded>&exact=true` |
| Create user | `POST /admin/realms/amanapada/users` body `{"username":"<email>","email":"<email>","firstName":"<first>","lastName":"<last>","enabled":true,"emailVerified":false,"agent_registration_id":["<id>"],"agent_client_name":["<client>"]}}`. 409 means the user exists: treat as existing. |
| Send confirmation | `PUT /admin/realms/amanapada/users/{id}/execute-actions-email?client_id=amanapada-agent-registration&redirect_uri=<urlencoded confirm URL>&lifespan=86400` body `["VERIFY_EMAIL"]` |
| Check verified | `GET /admin/realms/amanapada/users/{id}`, read `emailVerified` |

## 10. Email text [Operator/Garnet theme, Andrew approves wording]

### 10.1 Confirmation email (Keycloak verify-email template, agent registration variant)

Use the variant only when the user attribute `agent_registration_id` is present, so ordinary web sign-ups keep the current email.

Subject: `${agent_client_name} asked to start an amanapada archive for you`

The email contains only the client product name. **Never put `agent_name` in the email** (subject, text, or HTML), so a stranger cannot use this feature to deliver arbitrary text to someone's inbox (Andrew, D6, 2026 Dec 30 22:44 PCT). Do not store the agent name as a Keycloak user attribute.

Text:

```text
Hello ${first_name},

${agent_client_name} asked to start an amanapada archive for you.

If you asked for this, open the link below and press Confirm. This confirms your email address and lets ${agent_client_name} work in your new archive.

${link}

The link works once and expires in 24 hours.

If you did not ask for this, ignore this email. Nothing will be created, and the request expires on its own.

amanapada
```

HTML: the same words, with the link as a button labelled "Review and confirm".

### 10.2 Notice to an existing owner

**Decided (D3):** no email. The notice is an in-app notification specified in section 17.1.

### 10.3 Confirm page text

- Ready: "${client_name} asked to start an amanapada archive for you." Show the editable field **Agent name**, prefilled with ${agent_name}, and the help text "This name tells your own edits apart from this agent's edits in change history." Buttons: "Confirm" and "This wasn't me".
- Invalid agent name: "Use 1 to 40 characters: letters, numbers, spaces, and . , ' - _ ( ) &. Your registration has not been confirmed yet."
- Declined: "This request was cancelled. No archive was created and no access was given. Agent requests for this email address are blocked for 7 days."
- Confirmed: "Confirmed. Return to your assistant; it will continue on its own." Below it, the section **Set up web sign-in now** with the choices and the skip button in section 17.4.
- Already confirmed: "This registration was already confirmed."
- Expired: "This link has expired. Ask your assistant to start again."
- Invalid: "This link is not valid."
- Not verified: "Open the link in the confirmation email first."
- Existing: "This email already has an amanapada account. Connect your assistant with the normal sign-in."

## 11. Anti-abuse without captcha [Hydrogen generic limits enforced by amanapada data; Operator/Garnet edge]

Andrew's rule: limits stop floods and abuse, never ration real customers. **Decided (Andrew, D5, 2026 Dec 30 22:41 PCT):** use the numbers below.

| Layer | Limit | Where |
| --- | --- | --- |
| Edge, per IP | `POST /amanapada/mcp/register*`: 30 per minute, burst 60. Confirm pages: 60 per minute, burst 120. | Traefik, per Traefik pod; divide by replica count as in the OAuth plan C1. |
| Per IP starts | 20 `start_registration` per hour per client IP (4681). Over: `rate_limited`, `Retry-After` to the end of the hour. | Script. |
| Per email sends | At most 3 confirmation emails per normalized email per 24 hours. Over: same `pending` response, no email sent. | Script. |
| Global brake | 4682 at or above the limit per hour: `signup_paused`, `Retry-After: 300`. Counts new identities plus pending new registrations. | Script. Migration 036 adds `amanapada.agent_registration_settings (setting TEXT PRIMARY KEY, value INT NOT NULL)` seeded with `('max_new_per_hour', 7200)`, the same number as `ProvisioningLimit.MaxNewAccountsPerHour`, so the limit is not written into Lua. |
| Registration expiry | 24 hours, aligned with the 1-day unverified deletion. | 4671. |
| Poll secret | Returned only in the start response. Stored hashed. Status needs both id and secret. | Script. |
| Poll rate | Faster than every 3 s: `slow_down`. | 4674. |
| Confirmation link | Single-use (`nonce_hash` cleared on confirm), bound to one registration, expires with the registration, and only works after Keycloak reports the email verified. A nonce from registration A cannot confirm registration B because the hash identifies one row. | 4677, 4678. |
| Keycloak email link | Keycloak action tokens are single-use. Replaying the Keycloak link after use shows Keycloak's "already used" page and does not reach confirm again with a valid nonce once consumed. | Keycloak. |

| Block after "This wasn't me" | 7 days for the normalized email, including aliases that normalize to it (4686, 4687). | Script and database. |
| In-app notices | One open notice per owner per normalized email within 24 hours; repeated attempts update its count. | 4683. |
| Web sign-in setup emails | At most 3 per account per hour (4692). | Account settings script. |

No captcha. No disposable-domain block.

## 12. Coexistence with zero-touch OAuth, and clients that cannot call tools before auth [amanapada docs]

- **Both paths stay.** Zero-touch OAuth on `/amanapada/mcp` is unchanged: 401 with `resource_metadata`, PRM, Keycloak sign-in or sign-up, consent, token, first-use provisioning. Agent registration is an additional door for assistants that can reach the anonymous endpoint.
- **Existing accounts** always use normal OAuth sign-in. Agent registration never signs anyone in to an existing account.
- **Clients that cannot call tools before auth.** Many MCP clients are added by URL and immediately try the protected endpoint; on 401 they start OAuth, and they cannot be pointed at a second URL for registration only. For those clients, zero-touch OAuth remains the sign-up path. The assistant can still use the plain JSON face (`/amanapada/mcp/register/start` and `/status`) if it can send HTTPS requests, then use the returned access token on the protected endpoint. Whether Grok Bot can add a second MCP URL without auth, or send plain HTTPS requests, is **unverified**; test it in acceptance test T1.
- **Discovery outside the protocol.** Document the registration endpoint and the flow on the Agents help page, in the Grok Bot guide, and in `llms.txt` if one is published. Directory listings describe both paths. The protected endpoint's 401 and PRM are not changed, because the spec gives no field for a registration endpoint there.
- **Later sign-in.** A person registered by an agent can later sign in on the web or connect another assistant with normal OAuth, because the Keycloak user owns the email and the identity is linked. The Keycloak user starts with no password. Section 17.4 specifies how the person sets up web sign-in.
- **Connection slots.** The registration token uses the Free tier's 1 permanent connection. A second assistant connecting through OAuth gets `replace_required` until the person replaces a connection, as today.

## 13. Acceptance tests

Run against a staging copy first, then live with Andrew's OK for any test that creates accounts. Test accounts use addresses Andrew controls. Delete test accounts afterwards and list what was deleted.

| # | Test | Pass condition |
| --- | --- | --- |
| T1 | **End to end with a real MCP client.** Connect a real MCP client (Grok Bot if it can use an unauthenticated MCP URL; otherwise MCP Inspector or another client that can) to `/amanapada/mcp/register`. `tools/list` shows exactly the three registration tools. Call `start_registration` with a new name and email. Receive the email, which names the client. Click the link, press Confirm. Poll `get_registration_status`. Call `search_people` on `/amanapada/mcp` with the access token. | Tokens returned once; `search_people` succeeds on the new Free tree; the tree has the person as curator and first person with the registration name; `mcp_connections` has one `pat` row for the account. Record whether Grok Bot could use the anonymous endpoint or needed the JSON face. |
| T2 | **Existing email, no enumeration.** Start registration with Andrew's existing email, and with a plus-alias or dotted Gmail variant of it. Compare with a new email. | Responses have the same fields, status and message. Status stays `pending` until expiry, then `expired`. No token is ever issued. No Keycloak user is changed. Response times are within the `MinResponseMs` floor. The owner receives an in-app notice at the next web sign-in, and no notice email. A later normal OAuth sign-in still reaches the original account. |
| T3 | **Replayed link.** After T1, open the same Keycloak email link again, and POST the confirm URL again. | No second account, tree, or token. Page shows already confirmed or Keycloak's used-link page. A nonce from one registration cannot confirm another. |
| T4 | **Expired registration.** Start a registration and let it pass `expires_at` (or set `expires_at` in the past on staging). Poll, and open the confirm link. | Status `expired`; confirm page shows expired; no account or token. The unverified Keycloak user is removed by the 1-day cleanup. |
| T5 | **Confirm URL without the email link.** Open the confirm URL directly before clicking the email. | `not_verified`; nonce not consumed; the real email link still works. |
| T6 | **GET does not confirm.** GET the confirm URL after verification, several times, as a link scanner would. | Registration stays pending until the POST. |
| T7 | **Flood / brake.** From one IP, send starts above the per-IP hourly limit; send more than 3 starts for one email in 24 hours; on staging, set the brake limit low and exceed it. | Per-IP and per-email limits return `rate_limited` or the same pending response without extra email; brake returns 503 `signup_paused` with `Retry-After: 300` and an ALERT log. Protected MCP calls are unaffected. |
| T8 | **Poll secret.** Poll with the right id and a wrong secret, and with an unknown id. Poll faster than every 3 seconds. | Both wrong cases return `registration_not_found`. Fast polling returns `slow_down`. |
| T9 | **Token refresh.** Refresh with the current refresh token. Use the old access token. Use the old refresh token again. | New access token works; old access token gets 401; reuse returns `invalid_grant` and revokes the credential; the connection count stays 1 throughout. |
| T10 | **One-time delivery.** Poll twice after confirmation, including two polls at the same time. | Exactly one response contains tokens. |
| T11 | **Protected endpoint unchanged.** `tools/list` and `tools/call` on `/amanapada/mcp` without a token; call `search_people` on the registration endpoint. | 401 with the same `WWW-Authenticate` as before; registration endpoint returns "Unknown tool". |
| T12 | **Feature off.** With `MCP.PreAuthRegistration` absent on another deployment. | All registration paths return 404; nothing else changes. |
| T13 | **Race with web sign-up.** Start agent registration for a new email, then sign up on the web with the same email before confirming. | Confirm does not link to or create a second account; page shows existing; no token. |
| T14 | **Revocation.** Revoke the connection from the connections page. | Next MCP call gets 403 `revoked`; refresh returns `invalid_grant`. |
| T15 | **Logs.** Search logs from T1–T14. | No poll secret, nonce, token, refresh secret, or full email address. |
| T16 | **Login theme for DCR and CIMD clients.** Read-only. Register nothing new if an existing DCR client and a CIMD client are already available; otherwise use clients created by earlier tests and delete only those this test created, with Andrew's OK. Open the Keycloak authorization page for one client created through DCR and one through CIMD in the `amanapada` realm. Then, read-only, confirm the theme is set at the realm level (`loginTheme`), not only as a per-client `login_theme` override on the `amanapada` web client. Change nothing in Keycloak. | Both pages load the amanapada login theme (`resources/.../login/amanapada/...`, title "Sign in to amanapada"). The realm representation shows `loginTheme` = `amanapada`. If the realm value is empty and only the web client has the override, DCR and CIMD clients fall back to the default theme, and that is reported as a failure. |
| T17 | **In-app notice.** [D3] Start a registration with an existing owner's email, twice within 24 hours, then sign in to the web app as that owner. | No email is sent. One information window shows the time (24-hour PCT), agent name, client name, coarse IP, and an attempt count of 2. The same item is in Account → Notifications. Press **Dismiss**: the item disappears and stays dismissed on another browser. Another account cannot dismiss or read that item through 4684 or 4685. No full IP is stored. |
| T18 | **"This wasn't me".** [D4] Open a valid confirm link and press "This wasn't me". Try to confirm with the same link. Start again with the same email and, for Gmail, a dotted or plus alias. Repeat after moving `blocked_until` into the past on staging. | Registration is `refused`; no account, tree, or token. Starts during the block return `registration_blocked` and send no email. One `declined` event is stored and logged without the email or nonce. A GET does not decline. After the block ends, a new registration works. |
| T19 | **Agent name validation and defaults.** [D6] Supply a 1-character name, a 40-character name, `  Zoë & Co.  `, 41 characters, only spaces, `<b>x</b>`, a newline inside the name, and an emoji. Omit `agent_name` and try each default: MCP `clientInfo.name`, a DCR `client_id`, plain JSON with no client information. | The first three are accepted (the third trimmed); the invalid ones return `invalid_agent_name` before any Keycloak user or email is created. Defaults are the MCP client name, then the DCR client name, then `Assistant`. No name is rejected for its wording. |
| T20 | **Agent name in email and on confirm page.** [D6] Start with client product `Grok Bot` and agent name `Family Helper`. | The email subject, text, and HTML contain `Grok Bot` and do not contain `Family Helper`. The confirm page shows `Family Helper` in an editable field. |
| T21 | **Edit and rename; history follows the id.** [D6] Change the agent name on the confirm page to `Research Helper` and confirm. Make an MCP edit on a person and an event. Then rename the agent to `Archive Helper` on Family → Agents & MCP. | The delivered token response and `mcp_connections` show `Research Helper` before the rename. After it, the earlier edits show `Archive Helper` in History (4614), revisions (4642 and `get_revisions`), "Last edited by" (4649), and MCP `get_change_history`. The stored `actions` and `revisions` rows refer to the connection id and contain no copied agent name. A refresh keeps the same connection id and name. A non-curator, or a curator of another tree, cannot rename it. |
| T22 | **Set up web sign-in now.** [D7] Run three new registrations, one per choice: passkey, password, and password plus authenticator app (1Password or another). Run a fourth and press **Skip for now**. | Each of the first three goes directly to Keycloak and creates the chosen credentials; the person can then sign in on the web with them. The skipped person returns to the agent, and the agent works in all four cases. Reusing the setup token, or using it after 15 minutes, fails. No temporary or chosen password, setup token, or Keycloak action URL appears in any agent response or log. |
| T23 | **Web sign-in fallback.** [D7] For a skipped account, use Keycloak's "Forgot password" link. For a signed-in account created by agent registration, use Account → Security → **Set up web sign-in**. | Both send a Keycloak email only to that account's verified address. The settings call uses `manage-users`, lifespan 900, and redirects to `https://www.500nodes.com/amanapada/`. Passing another account id has no effect. The fourth request in an hour returns `rate_limited`. |

Read-only check, 2026 Dec 30: an authorization request for a client id that does not exist in the `amanapada` realm (`client_id=no-such-client-xyz`) returned the error page with the amanapada login theme (`resources/pvwt3/login/amanapada/...`, classes `ama-theme`, title "Sign in to amanapada"). A client that does not exist cannot carry a per-client override, so this points to the theme being set at the realm level, which matches Andrew's statement that the realm is already themed. The realm setting `loginTheme` itself was not read, because that needs admin access. T16 still checks it directly, read-only. The theme file comment that says the theme is "selected per client only" dates from 2026 Dec 24 and describes the earlier setup.

Hydrogen unit tests: config validation and inert default; route registration; tool list fixed to three; client IP from socket and from trusted `X-Forwarded-For` hops; nonce format; constant-time hash compare; encryption of held tokens; `H.registration.*` refused outside the registration script.

## 14. Order of work

1. **Done:** Andrew decided D1–D7 (section 15). Resolve any remaining implementation points in section 15 before enabling the feature.
2. **[Hydrogen]** `MCP.PreAuthRegistration`, anonymous MCP endpoint and JSON faces, confirm pages, `client_ip`, token mint and revoke, `H.registration.*`, unit tests. Inert by default.
3. **[amanapada]** Migration 036, `registration.lua`, history attribution and rename, in-app notices, web sign-in settings button, manifest entries, docs for agents.
4. **[Operator/Garnet]** Keycloak service account, redirect client, email theme, secret, proxy hops, Traefik limits, encryption key.
5. **[amanapada]** Acceptance tests T1–T23, report to Andrew.
6. Enable `MCP.PreAuthRegistration` only after tests pass on staging and Andrew agrees.

## 15. Decisions [Andrew decisions]

Andrew decided all seven items on 2026 Dec 30, between 22:41 and 22:44 PCT.

| # | Decision | Decided |
| --- | --- | --- |
| D1 | Token lifetimes. | Access token 30 days; refresh secret 365 days sliding; refresh rotates on each use; reuse revokes. |
| D2 | Confirm button after the email link. | Keep the Confirm button page. |
| D3 | Notice to an existing owner. | Inside amanapada, as an in-app notification at the next sign-in. No email. Section 17.1. |
| D4 | "This wasn't me" button. | Add it. It cancels the request, blocks retries for that email for a period, and logs the event. Section 17.2. |
| D5 | Anti-abuse numbers. | Use the numbers in section 11. |
| D6 | Agent name. | Optional agent name with default and length and character checks; editable on the confirm page; renamable on Family → Agents & MCP, with the rename applying to past history. No blocklist: amanapada does not police agent names. The email shows only the client product name. Section 17.3. |
| D7 | Web sign-in for an account without a password. | Offer setup after confirming, with passkey, password, or password plus authenticator app (1Password or another), and a skip option. Never pass a temporary password through the agent. Section 17.4. |

Implementation defaults chosen for items Andrew did not set a number for, to confirm before enabling:

- **Block period after "This wasn't me":** 7 days (`agent_registration_settings.decline_block_days`).
- **Agent record:** new self-registered agents are stored on `mcp_connections`, not in `amanapada.researchers`, for the reasons in section 17.3.
- **Direct web sign-in setup:** needs a small Keycloak extension (section 17.4). If it cannot be deployed, the confirm page offers to send a setup email instead.

## 16. Owner split

- **[Hydrogen] (dev):** section 6 in full: config block and validation, anonymous endpoint and JSON faces, confirm pages, `_hydrogen.client_ip` and trusted proxy hops, token mint and revoke, `H.registration.*`, confirm form with editable agent name and decline, sign-in setup route, signed client-name header, Unicode name validation, logging rules, unit tests. Generic and inert unless configured.
- **[amanapada] (Amaranth):** migration 036 and QueryRefs 4671–4692, `registration.lua`, in-app notices, agent rename and history attribution, web sign-in settings button, the Keycloak direct action-link provider (shared with dev), manifest entries, agent documentation (Agents help page, Grok Bot guide), acceptance tests T1–T23, report.
- **[Operator/Garnet]:** Keycloak service account and roles, redirect client and wildcard check, action-token lifespan, email theme templates, service-account secret delivery, `HYDROGEN_REGISTRATION_KEY`, `TrustedProxyHops`, Traefik rate limits, routing confirmation, unverified-user cleanup covering agent registrations, Keycloak passkey and required-action settings, deployment of the Keycloak direct action-link provider.
- **[Andrew decisions]:** the defaults noted in section 15, approval of email wording, and the OK to enable the feature and to run live tests that create accounts.

## 17. Decided additions: notices, decline, agent name, web sign-in

### 17.1 In-app notice to an existing owner [amanapada] (D3)

Use a dedicated table. `amanapada.family_messages` (migration 003) holds conversations between family members and is not suitable for account-security notices.

~~~sql
CREATE TABLE IF NOT EXISTS amanapada.agent_registration_notices (
  notice_id         BIGSERIAL PRIMARY KEY,
  account_id        INT,                        -- NULL until a Keycloak-only user has an amanapada account
  keycloak_issuer   TEXT,
  keycloak_subject  TEXT,
  normalized_email  TEXT NOT NULL,
  occurred_at       TIMESTAMPTZ NOT NULL DEFAULT NOW(), -- latest attempt
  first_occurred_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),
  attempt_count     INT NOT NULL DEFAULT 1,
  agent_name        TEXT NOT NULL,
  client_name       TEXT NOT NULL,
  coarse_ip         TEXT NOT NULL,              -- IPv4 /24, e.g. 203.0.113.0/24; IPv6 /48
  dismissed_at      TIMESTAMPTZ,
  CHECK (account_id IS NOT NULL OR (keycloak_issuer IS NOT NULL AND keycloak_subject IS NOT NULL))
);
CREATE INDEX IF NOT EXISTS idx_agent_notices_account
  ON amanapada.agent_registration_notices (account_id, occurred_at DESC)
  WHERE dismissed_at IS NULL;
~~~

Payload:

~~~json
{
  "time": "2026-12-31T05:41:00Z",
  "agent_name": "Family Helper",
  "client_name": "Grok Bot",
  "coarse_ip": "203.0.113.0/24",
  "attempt_count": 1
}
~~~

- `time` comes from `occurred_at`; the UI shows it as `YYYY MMM DD, HH:MM PCT`.
- Hydrogen adds generic `H.registration.coarse_ip(ip)`, returning the /24 for IPv4, the /48 for IPv6, or `unknown`. Store only that value.
- Recipient: the `account_id` found by the normalized-email lookup (4665 or `account_email_keys`). If only a Keycloak user exists, store its issuer and subject; 4684 attaches the notice to the account when that identity signs in. If the email only duplicates another pending registration and no account or Keycloak user exists yet, store no notice.
- Repeated attempts: if the same recipient and normalized email already have an undismissed notice whose `first_occurred_at` is within the last 24 hours, increment `attempt_count` and replace `occurred_at`, `agent_name`, `client_name`, and `coarse_ip` with the latest values. Otherwise insert a new row.

| Ref | Type | Name | Parameters | Returns / effect |
| --- | --- | --- | --- | --- |
| 4683 | internal (0) | Create or update notice | `ACCOUNT_ID` (0 if none), `KC_ISSUER`, `KC_SUBJECT`, `EMAIL_KEY`, `AGENT_NAME`, `CLIENT_NAME`, `COARSE_IP` | One row `notice_id`. Applies the 24-hour grouping rule under an advisory lock. |
| 4684 | Conduit (1) | List my notices | `ACCOUNT_ID` | First attaches unassigned notices where `keycloak_issuer` and `keycloak_subject` match one of the caller's `account_oidc_identities`. Returns up to 50 undismissed notices of the caller, newest first: `notice_id`, `occurred_at`, `agent_name`, `client_name`, `coarse_ip`, `attempt_count`. |
| 4685 | Conduit (1) | Dismiss my notice | `ACCOUNT_ID`, `NOTICE_ID` | Sets `dismissed_at = NOW()` where `notice_id = NOTICE_ID`, `account_id = ACCOUNT_ID`, and `dismissed_at IS NULL`. Returns `notice_id`. `NOTICE_ID = 0` dismisses all of the caller's undismissed notices. No matching row: zero rows; the UI treats this as `notice_not_found` and reloads the list. |

UI:

- After verified web sign-in, the app calls 4684. If there are notices, show an information window titled **Registration attempts with your email**. Each item reads: "On <time>, an assistant using <client_name> tried to start a new amanapada archive with your email. Agent name given: <agent_name>. Approximate network: <coarse_ip>. Nothing was created and no access was given." Render all values as text, never as HTML.
- Show this window before the sign-in usage warning in `src/plan-limits.js`, not on top of it; open the usage warning after this one closes. Show it once per web sign-in.
- The same items stay available under **Account → Notifications** (`src/account-modal.js`, tab `notifications`).
- Each item has a **Dismiss** button (4685 with its `notice_id`); the window also has **Dismiss all** (4685 with `NOTICE_ID = 0`). Dismissal is stored on the server, so it applies on every device. **Later** closes the window and keeps the items.
- Only the signed-in web app reads these notices. No MCP tool returns them. The front end binds `ACCOUNT_ID` from the verified JWT (`bindAuthParams` in `src/api.js`, QueryRefs 4600–4699); also set the server-side `RequiredAuthParams` of 4684 and 4685 so a caller cannot supply another account.
- If writing the notice fails, log an error and still return the normal start response.

### 17.2 "This wasn't me" [amanapada, Hydrogen] (D4)

~~~sql
CREATE TABLE IF NOT EXISTS amanapada.agent_registration_blocks (
  normalized_email TEXT PRIMARY KEY,
  blocked_until    TIMESTAMPTZ NOT NULL,
  registration_id  TEXT NOT NULL,
  created_at       TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS amanapada.agent_registration_events (
  event_id        BIGSERIAL PRIMARY KEY,
  registration_id TEXT NOT NULL,
  event           TEXT NOT NULL CHECK (event IN ('declined', 'blocked_retry', 'signin_setup_started', 'signin_setup_skipped')),
  email_key_hash  TEXT NOT NULL,                -- sha256 hex of normalized email
  coarse_ip       TEXT NOT NULL DEFAULT '',
  created_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
~~~

Seed `amanapada.agent_registration_settings` with `('decline_block_days', 7)`.

| Ref | Type | Name | Parameters | Returns / effect |
| --- | --- | --- | --- | --- |
| 4686 | internal (0) | Decline registration | `NONCE_HASH`, `COARSE_IP`, `BLOCK_DAYS` | In one transaction: lock the row by nonce; require `outcome = 'new'`, `status = 'pending'`, and `expires_at > NOW()`; take the same email-key lock as 4671; set `status = 'refused'`, `nonce_hash = NULL`; upsert the block for `BLOCK_DAYS`; insert a `declined` event. Returns `result` (`declined`, `already_confirmed`, `expired`, `invalid`), `registration_id`, `keycloak_user_id`, `blocked_until`. |
| 4687 | internal (0) | Check registration block | `EMAIL_KEY` | Returns `blocked` (0 or 1) and `blocked_until`. |

Flow:

1. Before calling 4686, the script checks that the Keycloak user's email is verified, so only the mailbox owner who opened the email can decline. If not verified, show `not_verified` and change nothing.
2. Call 4686 with `BLOCK_DAYS` from settings.
3. Disable the Keycloak user created by this registration: read the user, check that its `agent_registration_id` equals this registration, merge `enabled: false` into the user representation, and send `PUT /admin/realms/amanapada/users/{id}`. Preserve the existing attributes. If disabling fails, the registration is still refused; log the error and retry in the daily job.
4. Write a Hydrogen log line: `agent registration declined registration_id=<id> blocked_until=<time>`. No email address, nonce, or full IP.
5. The polling agent gets `{"status":"refused","message":"This registration was cancelled."}`.
6. `start_registration` calls 4687 after validating input and before any other email lookup. If blocked, it writes a `blocked_retry` event, creates no Keycloak user, sends no email, and returns `registration_blocked` (HTTP 403). The block is created only by the mailbox owner.
7. The block affects only agent registration. The person can still sign up through the amanapada web app or normal OAuth.
8. If confirm and decline race on the same registration, the row lock lets exactly one win.
9. Delete event rows 90 days after creation in the daily job.

### 17.3 Agent name and change history [amanapada, Hydrogen] (D6)

The agent name exists so the account holder and their family can tell the person's own edits from the agent's edits in change history. There is no blocklist and no content filtering of agent names.

**Validation (basic sanity checks only).**

- Normalize to Unicode NFC and trim whitespace.
- Length 1–40 Unicode code points after trimming.
- Allowed: Unicode letters (`\p{L}`), combining marks (`\p{M}`) following a letter, Unicode decimal digits (`\p{Nd}`), space, and these punctuation characters: `. , ' - _ ( ) &`. At least one letter or digit. Collapse repeated spaces to one.
- Reject invalid UTF-8, control characters, bidirectional controls, and emoji.
- A supplied value that fails returns `invalid_agent_name` (HTTP 400). It is checked before looking up the email, so the response is the same for existing and new emails.
- Hydrogen provides generic `H.registration.check_display_name(text, max_chars)`, returning `{ ok, value, error }`. Use it for start, confirm, and rename. The web app applies the same rules for immediate feedback; the server check is authoritative.

**Default and client product name.**

1. If `client_id` is supplied, look it up with `GET /admin/realms/amanapada/clients?clientId=<urlencoded>`. Use that client's `name` if it exists. An unknown id is ignored. This is a label only and never authenticates the caller.
2. `agent_name`: the supplied value; else `_hydrogen.client_info_name`; else the `client_id`'s registered name (DCR `client_name`); else the supplied `client_name`; else `Assistant`. For a default, remove disallowed characters, collapse spaces, trim, and cut to 40 code points; if nothing remains, continue to the next default.

Store the resolved `client_name` in Keycloak attribute `agent_client_name`. **The confirmation email shows only this client product name. The agent name appears first on the confirm page.**

**Confirm page.** Show "Agent name" in an editable field prefilled with the requested name. The person may leave it or change it before pressing Confirm. The submitted value is checked with the same rules.

**Where the approved name is stored.**

- Manually created agents such as "Agent Amaranth" are separate accounts in `amanapada.researchers`: the name is `researchers.display_name`, and the owner is `researchers.claimed_by` (migrations 001, 005, 006, 008; queries 4620–4625). Their tokens are in `amanapada.access_tokens`, with the token name in `access_tokens.name`.
- Do **not** create a `researchers` row for a self-registered agent. Query 4621 allocates researcher accounts only from 9101–9999 (899 accounts in total), and `Gate.authenticate()` treats any account that has a researcher row as that restricted researcher. Adding a researcher row to the new owner's account would change the owner's own MCP access.
- Store the approved name on the connection: add `agent_name` to `amanapada.mcp_connections`. `connection_id` stays the same across token refreshes, while 4680 moves `client_id` to each new PAT.

~~~sql
ALTER TABLE amanapada.mcp_connections
  ADD COLUMN IF NOT EXISTS agent_name TEXT;

ALTER TABLE amanapada.revisions
  ADD COLUMN IF NOT EXISTS agent_connection_id BIGINT;
ALTER TABLE amanapada.revisions
  ADD COLUMN IF NOT EXISTS agent_researcher_id INTEGER;
~~~

- 4678 writes the approved name to both `mcp_connections.agent_name` and `mcp_connections.label`. `agent_name` is authoritative for self-registered agents.
- Keep `access_tokens.name` as the internal name `agent-registration-<registration_id>`; do not use it for display.
- Display the approved name prefixed with "Agent " unless it already starts with "Agent ", matching `src/history-panel.js`.

**Agents page and rename.**

- Family → **Agents & MCP** (`src/family-drawer.js`, the unified Agents list rendered by `McpResearchersPanel`) lists these connections as agent cards next to the manual `researchers` cards. Each card shows the agent name, client product name, created and last-used times, status, **Rename**, and **Revoke**. The separate `?mcp_connections=1` page (`src/mcp-connections.js`) shows the same name.
- The tree's curators can rename an agent of that tree. The connection's own account holder can also rename it.

| Ref | Type | Name | Parameters | Returns / effect |
| --- | --- | --- | --- | --- |
| 4688 | Conduit (1) | List named agent connections | `ACCOUNT_ID`, `TREE_ID` | Connections where `agent_name IS NOT NULL`, `tree_id = TREE_ID`, and the caller is a member of that tree. Returns `connection_id`, `agent_name`, `client_name` (from `agent_registrations` by `connection_id`), `created_at`, `last_seen_at`, `revoked_at`, and `can_rename` (1 for a curator of the tree or the connection owner). Include revoked connections so history can still resolve them. |
| 4689 | internal (0) | Rename named agent connection | `ACCOUNT_ID`, `TREE_ID`, `CONNECTION_ID`, `AGENT_NAME` | Updates `mcp_connections.agent_name` and `label` where `connection_id = CONNECTION_ID`, `tree_id = TREE_ID`, and `agent_name IS NOT NULL`, only if `ACCOUNT_ID` owns the connection or has `tree_members.role = 'curator'` on `TREE_ID`. Returns `connection_id`, `agent_name`; zero rows means `agent_not_found`. |

- Rename is a new Conduit script `Amanapada.rename_agent` (`mcp/lua/rename_agent.lua`, `mcp_access: 0`, `invokable: 1`). Input: `{ connection_id, agent_name }`. The account and tree come from the verified JWT, never from the request. It validates with `H.registration.check_display_name`, calls 4689, and returns `{ ok: true, connection_id, agent_name }` or one of `invalid_agent_name`, `agent_not_found`, `unauthorized`. The browser reloads 4688 and the history views after success.
- Manual agents keep using 4622 to rename `researchers.display_name`. Do not rewrite 4620–4622 in migration 036, because `mcp/deploy-mcp.sh` re-applies older migrations that redefine them (migration 008 notes this).
- Refresh (4680) preserves `agent_name` and `label`.

**History refers to the agent by id.**

- A token minted by this flow belongs to the owner's account. Without more information, `G.log_action` and `G.record_revision` would record the owner as the actor.
- When `G.authenticate()` resolves a PAT caller, look up `mcp_connections` by `account_id = caller.account_id`, `token_kind = 'pat'`, `client_id` = `params._hydrogen.token_id` as text, and `agent_name IS NOT NULL`. If found, set `caller.agent_connection_id` to that `connection_id`. Take the token id only from the verified `_hydrogen` context.
- `G.log_action` writes to `amanapada.actions`: `created_id` and `actorAccountId` remain the owner account; add `actorKind: "agent_connection"`, `agentConnectionId: <connection_id>`, and `actorKey: "mcp-connection-<connection_id>"`. Remove `actorName` from this payload, including any `actorName` the tool passed in. Apply the same rule to manual researcher agents: store `actorKind: "researcher"` and `researcherId`, and omit `actorName`.
- `G.record_revision` writes `revisions.agent_connection_id`, or `revisions.agent_researcher_id` for a manual researcher. For both kinds of agent, write `revisions.actor_name` as an empty string. `actor_id` remains the account that made the change.
- Any other MCP writer that stores an author or editor name (claims, review items, stories, last-editor fields) stores the same id and leaves the copied name empty. Before release, search `mcp/lua` for writes of `display_name`, `actorName`, `actor_name`, and `ACTOR_NAME` and convert each MCP write path.
- Read paths resolve the current name at read time:
  - `agent_connection`: `amanapada.mcp_connections.agent_name` by `connection_id`.
  - manual researcher: `amanapada.researchers.display_name` by `researcherId` or researcher account id.
  - older rows without an agent id: if `created_id` is a researcher, resolve that researcher's current name; otherwise keep the existing fallback.
- Update these readers: History feed 4614, revisions 4642, "Last edited by" 4649, MCP `get_change_history`, MCP `get_revisions`, `src/history-panel.js` (`_researcherActor`, `_systemActor`, `_resolveActor`), `src/review-popup.js`, `src/archive-panel.js`, `src/main.js`, and the mapping in `src/api.js`. In migration 036, copy the newest definition of 4614, 4642, and 4649 and add output columns `agent_connection_id`, `agent_researcher_id`, and the resolved current agent name.
- The frontend must check `agentConnectionId` before matching a person by account id or by name, because the agent's `actorAccountId` is the owner's account. Otherwise the agent's edit would appear as the owner's edit.
- The browser loads 4688 for the active tree along with 4620. If an agent id cannot be resolved, show "Agent", never a stale copied name.
- Renaming updates only `mcp_connections`; no historical rows are rewritten. Invalidate cached history data after rename.

### 17.4 Web sign-in for an account without a password [amanapada, Hydrogen, Operator/Garnet] (D7)

Never create, return, store, or pass a temporary password through the agent. The agent never receives a Keycloak action link. The person chooses their own credentials on Keycloak's pages.

**Keycloak capabilities (verified against the 26.8.2 tag):**

- Keycloak documents passkeys as the passwordless variant of WebAuthn, with conditional UI (autofill) and modal UI (**Sign in with Passkey**). Synced and device-bound passkeys work on the same device or across devices. Setup: enable the **WebAuthn Register Passwordless** required action, configure **WebAuthn Passwordless Policy** (defaults are usually enough), and turn on **Realm Settings → Login → Enable Passkeys**. [Keycloak 26.8.2 passkeys documentation](https://github.com/keycloak/keycloak/blob/26.8.2/docs/documentation/server_admin/topics/authentication/passkeys.adoc).
- Required action ids: `webauthn-register-passwordless` ([factory](https://github.com/keycloak/keycloak/blob/26.8.2/services/src/main/java/org/keycloak/authentication/requiredactions/WebAuthnPasswordlessRegisterFactory.java)) and `webauthn-register` ([factory](https://github.com/keycloak/keycloak/blob/26.8.2/services/src/main/java/org/keycloak/authentication/requiredactions/WebAuthnRegisterFactory.java)). Use `webauthn-register-passwordless` for signing in with a passkey alone; `webauthn-register` is the second-factor WebAuthn option.
- The existing amanapada Security page (`src/security.js`) already opens Keycloak with these actions through `kc_action`.
- `PUT /admin/realms/{realm}/users/{id}/execute-actions-email` requires `auth.users().requireManage(user)`, which is the `realm-management` role **`manage-users`**. It accepts `client_id`, `redirect_uri`, and `lifespan` (seconds), returns 204, and **sends the link by email**; it does not return the link to the caller. [Keycloak 26.8.2 UserResource](https://github.com/keycloak/keycloak/blob/26.8.2/services/src/main/java/org/keycloak/services/resources/admin/UserResource.java).

**Immediately after Confirm.** The confirmed page shows **Set up web sign-in now**:

| Choice | `method` | Keycloak required actions, in order |
| --- | --- | --- |
| Passkey | `passkey` | `["webauthn-register-passwordless"]` |
| Password | `password` | `["UPDATE_PASSWORD"]` |
| Password and authenticator app | `password_totp` | `["UPDATE_PASSWORD", "CONFIGURE_TOTP"]` |
| Skip for now | `skip` | none |

Introducing text: "Your assistant can already work. Set up a way to sign in to amanapada on the web." Passkey help: "Sign in with a passkey saved in 1Password, on your device, or on a security key." Authenticator help: "After setting a password, add a one-time code from 1Password or another authenticator app." Each choice is a submit button.

Confirmation creates the account and issues the agent's tokens before this choice. Skipping or abandoning setup does not affect the agent.

**Direct link without a second email.** Because the standard admin API only emails action links, add a small Keycloak `RealmResourceProvider` to the amanapada Keycloak image. Garnet confirms where custom providers are added (the image already carries the `500passwords-themes` provider jar).

- Provider id `agent-registration`; endpoint `POST https://www.500passwords.com/realms/amanapada/agent-registration/signin-setup`.
- Enabled only when the Keycloak environment variable `AMANAPADA_SIGNIN_SETUP_ENABLED=true`. Disabled by default, and available only in the `amanapada` realm.
- Authorization: `Authorization: Bearer <service account token>`. The provider verifies the token is from this realm, the authorized party is `amanapada-registration-service`, and the caller has `realm-management` `manage-users`.
- Body: `{"user_id":"<keycloak user id>","registration_id":"<reg_...>","method":"passkey|password|password_totp"}`.
- The provider loads the user and requires: enabled, `emailVerified = true`, attribute `agent_registration_id` equal to `registration_id`, and no existing password, OTP, or WebAuthn credential. If a credential already exists, return 409 `{"error":"signin_already_configured"}`. Any other mismatch returns 404 `{"error":"not_found"}`.
- It creates an `ExecuteActionsActionToken(user_id, email, now + 600, actions, "https://www.500nodes.com/amanapada/", "amanapada-agent-registration")`, taking the action list only from the fixed table above, and returns `200 {"url":"https://www.500passwords.com/realms/amanapada/login-actions/action-token?key=<serialized token>","expires_in":600}`. The client id and redirect are fixed in the provider.
- Hydrogen does not store this URL and returns it to the browser as HTTP 303.
- Keycloak 26.8.2's `ExecuteActionsActionTokenHandler` shows an additional Keycloak confirmation page when the authentication session is fresh. That is expected; include it in T22.

| Ref | Type | Name | Parameters | Returns / effect |
| --- | --- | --- | --- | --- |
| 4690 | internal (0) | Use web sign-in setup token | `SETUP_HASH`, `METHOD` | Atomically clears `setup_token_hash` where it matches, `status = 'confirmed'`, and `setup_expires_at > NOW()`. Sets `signin_setup_method`. Inserts `signin_setup_started` or `signin_setup_skipped`. Returns `registration_id`, `account_id`, `keycloak_user_id`; zero rows means `setup_expired`. |
| 4691 | internal (0) | Resolve my Keycloak identity for sign-in setup | `ACCOUNT_ID` | Returns `subject` from `account_oidc_identities` where `account_id = ACCOUNT_ID`, `issuer = 'https://www.500passwords.com/realms/amanapada'`, and `email_verified = 1`. Unless exactly one row matches, the script answers `signin_setup_unavailable`. |
| 4692 | internal (0) | Web sign-in setup email limit | `ACCOUNT_ID` | Under an advisory lock, counts this account's requests in the last hour in `amanapada.agent_signin_email_log` and records this one if fewer than 3. Returns `allowed` and `retry_after_seconds`. Delete log rows older than 2 days daily. |

~~~sql
CREATE TABLE IF NOT EXISTS amanapada.agent_signin_email_log (
  account_id INT NOT NULL,
  sent_at    TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
CREATE INDEX IF NOT EXISTS idx_agent_signin_email_log ON amanapada.agent_signin_email_log (account_id, sent_at);
~~~

If the direct provider is unavailable or fails after 4690 consumed the token, the script sends the same chosen actions through `execute-actions-email` to the user's email (subject to 4692) and shows "We sent you an email to set up web sign-in." If that also fails, show the fallback instructions. The account itself remains confirmed.

**Fallback 1: Keycloak "Forgot password".** After skipping, the page shows: "You can set up web sign-in later with Forgot password on the amanapada sign-in page." Link: `https://www.500passwords.com/realms/amanapada/login-actions/reset-credentials?client_id=amanapada`. Garnet reports whether the realm has **Forgot password** enabled (`resetPasswordAllowed`). The standard reset sets a password; the person can add a passkey or an authenticator app such as 1Password afterwards in account settings.

**Fallback 2: amanapada account settings.** Add **Set up web sign-in** to **Account → Security** (`src/account-modal.js`, tab `key`; helpers in `src/security.js`). It opens the same three choices. A new Conduit script `Amanapada.setup_web_signin` (`mcp/lua/setup_web_signin.lua`, `mcp_access: 0`, `invokable: 1`) takes only `{ method }`, gets `ACCOUNT_ID` from the verified web JWT, refuses agent and PAT callers with `unauthorized`, calls 4692 and then 4691, and sends:

~~~http
PUT https://www.500passwords.com/admin/realms/amanapada/users/{keycloak_user_id}/execute-actions-email?client_id=amanapada-agent-registration&redirect_uri=https%3A%2F%2Fwww.500nodes.com%2Famanapada%2F&lifespan=900
Authorization: Bearer <access token of amanapada-registration-service>
Content-Type: application/json

["UPDATE_PASSWORD", "CONFIGURE_TOTP"]
~~~

- Role: `realm-management` **`manage-users`**. No additional role is needed. The same service account and secret are used through the secret mechanism in section 9, item 3.
- Lifespan: **900 seconds** (15 minutes).
- Redirect: `https://www.500nodes.com/amanapada/`, registered on client `amanapada-agent-registration`.
- Body: the fixed list for the chosen method from the table above.
- Responses: 204 from Keycloak → `{ ok: true, message: "We sent a setup email to your email address. The link expires in 15 minutes." }`. Errors: `invalid_request` (400, unknown method), `unauthorized` (401 or 403), `signin_setup_unavailable` (409), `rate_limited` (429, with `retry_after_seconds`), `registration_unavailable` (503, Keycloak error).

**Realm settings [Operator/Garnet].** Report, then enable with Andrew's OK if missing: required actions `UPDATE_PASSWORD`, `CONFIGURE_TOTP`, and `webauthn-register-passwordless` (enabled, not default actions); **Enable Passkeys** for the realm; **Forgot password**. Verify in T22 that a user who set a password and an authenticator app is asked for the authenticator code on later sign-ins. Keep the existing login theme.


## 18. Email delivery via Mail Relay

**Decided (Andrew, 2026 Dec 30 22:51 PCT):** amanapada emails are themed and, ultimately, sent through Hydrogen's Mail Relay. Launch with themed Keycloak templates (phase 1), then move delivery to Mail Relay (phase 2), as described in section 18.6. The existing-owner notice (D3) stays in-app only.

**Architecture (Andrew, 2026 Dec 30 23:30 PCT):** "Changing Hydrogen = hard. Changing Lua = easy." Hydrogen provides only a generic, secured inbound SMTP listener and a Lua hook. All amanapada and Keycloak message handling lives in `amanapada/mcp/lua/inbound_mail.lua`.

### 18.1 Current state of the inbound listener

Checked on 2026 Dec 30. [MAIL_GUIDE.md](/docs/H/MAIL_GUIDE.md) describes the **intended** behaviour of inbound SMTP submission and route rewrites. It is not what is built today. In `elements/001-hydrogen/hydrogen/src/mailrelay/mailrelay_smtp_listener.c`:

| Function or command | Current behaviour |
| --- | --- |
| `smtp_route_should_accept()` | Returns false for every production message. Its comment says the database lookup through `mail_routes` is still future work. Only `MAILRELAY_INBOUND_TEST_MODE=1` accepts mail, and that mode accepts everything without rewriting. Never set this variable in a deployment. |
| `smtp_check_source_network()` | Accepts any non-empty peer address; no CIDR restriction is enforced. |
| `smtp_handle_connection()` | `STARTTLS` returns `502 STARTTLS not supported in this build`. `AUTH` returns `535 Authentication required`. |
| `smtp_enqueue_inbound_message()` | Queues the raw inbound message as a text body with the original subject. It does not apply `mail_routes.template_key`, extract macros, or render a template. |
| `smtp_handle_connection()`, end of `DATA` | After rejecting an unmatched route with `550`, it sends a second reply, `451 Internal error`. |

Templated sending through `H.mail.send` and `H.mail.send_sync` already exists as an API, but the live amanapada configuration has no `MailRelay` section.

### 18.2 Minimal generic Hydrogen hook [Hydrogen]

The C changes below contain no Keycloak, amanapada, realm, or template-name logic. Hydrogen does not parse application markers, validate application links, choose application templates, or sanitize application macros.

**Configuration.** Reuse `MailRelay.Enabled`, `InboundEnabled`, `InboundRequireAuth`, `ListenPort`, and `MailRelay.Events.Rules`. Add only **new** `MailRelay.InboundHook`:

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `Enabled` | bool | `false` | Enable secured inbound routing to Lua. |
| `Username` | string | `""` | SMTP submission user. |
| `Password` | string | `""` | SMTP submission password; supports `${env.NAME}` and is masked in dumps. |
| `CertFile`, `KeyFile` | string | `""` | PEM certificate and private key for STARTTLS. |
| `RouteEvents` | object | `{}` | Maps decimal `mail_routes.route_id` to an event key whose value in `MailRelay.Events.Rules` is a `Group.Name` script. |
| `MaxMessageBytes` | int | `65536` | Maximum DATA size; allowed range 4,096–1,048,576. |
| `TimeoutSeconds` | int | `15` | Maximum handler execution time; allowed range 1–60. |

If `InboundHook` is absent or disabled, existing behaviour is unchanged and no inbound Lua handler runs. If it is enabled while the inbound listener is disabled, the hook does not run in that process. If both are enabled, fail startup unless:
- `MailRelay.Enabled`, `OutboundEnabled`, `InboundRequireAuth`, and `Queue.Persist` are true;
- credentials and readable certificate and key files are present;
- `RouteEvents` is non-empty and every mapped event exists in `Events.Rules` as a valid `Group.Name`;
- `MAILRELAY_INBOUND_TEST_MODE` is unset.

The inbound hook reads `Events.Rules` independently of `Events.Enabled`. Leave `Events.Enabled = false` if the deployment does not want system events. Do not fall back to a built-in event handler.

**SMTP and routing.**
1. Implement STARTTLS with TLS 1.2 or later. Advertise AUTH PLAIN and LOGIN only after STARTTLS. Require TLS and successful authentication before `MAIL FROM`, `RCPT TO`, and `DATA`. Compare credentials in constant time and close after three failed logins.
2. After DATA, load active routes with existing QueryRef #119. Honour `status_a68`, `valid_after`, and `valid_until`. Evaluate by descending `priority`, ascending `sort_seq`, then ascending `route_id`.
3. Match `source_network` CIDR against the socket peer, `sender_domain` against the envelope sender domain, and `sender_pattern` and `recipient_pattern` against the full addresses. Patterns are case-insensitive: NULL matches anything, exact text matches exactly, and `*` is the only wildcard. Match `recipient_domain` when non-null. Enforce `auth_required` and `require_tls`. Every envelope recipient must match the route.
4. No matching route, or a matched route absent from `RouteEvents`: return `550 5.7.1 No routing rule`. Never queue raw inbound mail in this mode.
5. Parse generic MIME: unfold headers, decode `7bit`, `8bit`, `quoted-printable`, and `base64` text parts, and convert text to UTF-8. If the message is non-multipart `text/plain` or `text/html`, populate that one body. Ignore attachments. Malformed MIME or oversized messages are rejected before calling Lua.
6. Send exactly one SMTP reply per command, fixing the current double reply.

**Lua input.** Reuse the existing loader for `Group.Name` scripts from the Mail Relay database (QueryRef #087) and create a fresh sandboxed Lua state. Call the existing entry point `function handle_event(event)`, which `mailrelay_events.c` already uses. Run synchronously on the SMTP connection's handler thread and wait for the result before replying to SMTP. Do not run the script load or query on a thread that would block the same database worker.

~~~lua
-- Example of the generic table that Hydrogen passes to handle_event(event).
event = {
  type = "mail.inbound",                 -- Distinguishes inbound mail from system events.
  key = "mail.inbound.keycloak",         -- Event key selected by RouteEvents.
  correlation_id = "uuid",               -- Generated by Hydrogen for this delivery.
  received_at = 1798680000,              -- Unix time in seconds.
  database = "database connection name", -- MailRelay.Database.
  envelope = {
    from = "sender@example.com",          -- Envelope MAIL FROM address.
    to = { "person@example.net" },        -- Ordered envelope RCPT TO addresses.
    remote_ip = "192.0.2.10",             -- Socket peer address.
    tls = true,
    auth_user = "submission-user"         -- Authenticated user; never the password.
  },
  route = {
    id = 18001,
    rewrite_from = "sender@example.com",  -- Empty string if the route leaves it unset.
    rewrite_to = "",                      -- Informational; Hydrogen does not apply it here.
    template_key = ""                     -- Informational; the handler chooses its template.
  },
  headers = {
    -- Unfolded top-level headers only, in original order; repeated headers are preserved.
    { name = "Subject", value = "Original subject" },
    { name = "Message-ID", value = "<example@example.com>" }
  },
  text = "Decoded plain-text body",      -- Empty string when absent.
  html = "Decoded HTML body"             -- Empty string when absent.
}
~~~

Header values are returned as text; Hydrogen does not interpret them. If multiple parts of the same body type exist, reject the message as malformed rather than choosing one.

**Sending from the handler.** The handler calls existing `H.mail.send_sync` in template mode. During an inbound handler invocation, Hydrogen enforces these generic limits:
- At most one successful queued message per invocation.
- `template` or `template_key` and a non-empty `idempotency_key` are required.
- `to` must be exactly one address, and that address must be one of the envelope recipients, compared case-insensitively.
- Freeform mail, asynchronous `H.mail.send`, Cc, Bcc, and custom headers are refused.
- Override From with the route's `rewrite_from` if set, otherwise `MailRelay.DefaultFrom`. Set Reply-To to `MailRelay.DefaultReplyTo`.
- A refused call returns `nil, "MAIL_INBOUND_POLICY"` and sends nothing.
- Existing persistence, recipient validation, sender policy, and header-injection checks remain in force.

**Return values.**

| Handler return | SMTP reply | Meaning |
| --- | --- | --- |
| `{ action = "queued" }` | `250 2.0.0 Message queued` | Valid only after a successful `H.mail.send_sync`, including an idempotent existing message. |
| `nil` or `{ action = "drop", reason = "code" }` | `250 2.0.0 Message discarded` | Discard without sending. The sender will not retry. |
| `{ action = "reject", reason = "code" }` | `550 5.7.1 Message rejected` | Permanent refusal. No message sent. |
| `{ action = "retry", reason = "code" }` | `451 4.3.0 Temporary failure` | Temporary refusal so the sender can retry. |

`reason` must match `[a-z0-9_]{1,64}`; replace an invalid reason with `invalid_reason`. Never include message content in the reason.

**Errors and audit.** A missing script, load error, Lua error, timeout, unknown return value, or `queued` without a successful send returns `451 4.3.0 Temporary failure` if nothing was queued. If the handler already queued a message and then fails, times out, or returns another action, return `250 2.0.0 Message queued` and record `inconsistent_after_queue`, because the message is already durable. Database lookup failure before the handler returns `451`. No error path forwards the original message.

Write one audit log line per completed DATA transaction, with correlation id, route id, event key, script name, outcome, reason code, resulting mail message id if any, and duration. Increment counters for queued, dropped, rejected, and failed inbound messages. Do not log passwords, headers, bodies, links, or raw Lua error text; raw Lua errors could contain message content.

### 18.3 amanapada Lua handler [amanapada]

**Andrew writes** `amanapada/mcp/lua/inbound_mail.lua`. Register it in `amanapada/mcp/lua/manifest.json` as `group_name: "Amanapada"`, `script_name: "inbound_mail"`, `mcp_access: 0`, `invokable: 0`, and deploy it with the other Lua scripts. It must exist in the database named by `MailRelay.Database`.

**Route.** In amanapada migration 037, insert one `amanapada.mail_routes` row. Use `route_id = 18001` only if that id is free; otherwise reserve another free id and update `RouteEvents` to match. Fail the migration if the id is already used by a different route.

| Column | Value |
| --- | --- |
| `status_a68` | `1` active at phase 2 cutover; keep `0` before cutover |
| `source_network` | Actual Keycloak pod CIDR supplied by Garnet; **unverified**. Never `0.0.0.0/0`. |
| `sender_domain`, `sender_pattern` | Domain and exact address of the verified amanapada sender |
| `recipient_domain`, `recipient_pattern` | NULL, because users have many email domains |
| `auth_required`, `require_tls` | `1`, `1` |
| `template_key`, `rewrite_to` | NULL |
| `rewrite_from` | Verified amanapada sender |
| `add_recipients_json` | `[]` |
| `priority`, `sort_seq` | `100`, `0` |
| Common columns | Validity dates NULL; creator and updater 0; creation and update times NOW() |

**Keycloak marker.** Keycloak 26.8.2's Admin API `execute-actions-email` renders `executeActions.ftl`, even when the only action is `VERIFY_EMAIL`. Ordinary verification renders `email-verification.ftl`. Phase 2 installs this as `theme/amanapada/email/text/executeActions.ftl`:

~~~freemarker
<#ftl output_format="plainText">
-----BEGIN HYDROGEN-MAIL-V1-----
kind: execute_actions
expires_minutes: ${linkExpiration?c}
first_name: ${(user.firstName!'')?replace("[\\p{Cc}\\p{Cf}]", " ", "r")}
link: ${link}
-----END HYDROGEN-MAIL-V1-----
~~~

The corresponding phase 2 HTML file contains `<p>amanapada</p>` and is discarded by the handler. Use the same text marker with `kind: account.verify` in `email-verification.ftl`, `account.password_reset` in `password-reset.ftl`, and `account.email_update` in `email-update-confirmation.ftl`. Use `account.security` for `event-*.ftl` security notifications and `account.test` for `email-test.ftl`; those two omit `link` and `expires_minutes`. Before cutover, Garnet lists the realm's enabled email types. Any unmapped type needs a Lua mapping or the realm stays on phase 1.

**Database support.** Add the following to migration 037. These tables and the function are amanapada-owned.

~~~sql
CREATE TABLE IF NOT EXISTS amanapada.inbound_mail_receipts (
  idempotency_key TEXT PRIMARY KEY,
  recipient_hash  TEXT NOT NULL,
  state           TEXT NOT NULL CHECK (state IN ('pending', 'queued')),
  created_at      TIMESTAMPTZ NOT NULL DEFAULT NOW(),
  updated_at      TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
CREATE INDEX IF NOT EXISTS inbound_mail_receipts_recipient
  ON amanapada.inbound_mail_receipts (recipient_hash, created_at);
CREATE INDEX IF NOT EXISTS inbound_mail_receipts_created
  ON amanapada.inbound_mail_receipts (created_at);

-- Reserve one inbound message and apply both limits atomically across all pods.
CREATE OR REPLACE FUNCTION amanapada.reserve_inbound_mail(p_key TEXT, p_recipient TEXT)
RETURNS TEXT LANGUAGE plpgsql AS $fn$
DECLARE
  existing amanapada.inbound_mail_receipts%ROWTYPE;
BEGIN
  -- Serialize reservations so concurrent pods cannot exceed the limits.
  PERFORM pg_advisory_xact_lock(18001);
  DELETE FROM amanapada.inbound_mail_receipts WHERE created_at < NOW() - INTERVAL '30 days';
  SELECT * INTO existing FROM amanapada.inbound_mail_receipts WHERE idempotency_key = p_key;
  IF FOUND THEN
    IF existing.recipient_hash <> p_recipient THEN RETURN 'conflict'; END IF;
    IF existing.state = 'queued' THEN RETURN 'duplicate'; END IF;
    -- A recent pending reservation belongs to another invocation.
    IF existing.updated_at > NOW() - INTERVAL '2 minutes' THEN RETURN 'busy'; END IF;
    -- Allow a stale reservation to retry with the same Mail Relay idempotency key.
    UPDATE amanapada.inbound_mail_receipts SET updated_at = NOW()
      WHERE idempotency_key = p_key;
    RETURN 'reserved';
  END IF;
  IF (SELECT COUNT(*) FROM amanapada.inbound_mail_receipts
      WHERE created_at > NOW() - INTERVAL '1 minute') >= 600 THEN
    RETURN 'limited';
  END IF;
  IF (SELECT COUNT(*) FROM amanapada.inbound_mail_receipts
      WHERE recipient_hash = p_recipient AND created_at > NOW() - INTERVAL '1 hour') >= 20 THEN
    RETURN 'limited';
  END IF;
  INSERT INTO amanapada.inbound_mail_receipts (idempotency_key, recipient_hash, state)
    VALUES (p_key, p_recipient, 'pending');
  RETURN 'reserved';
END;
$fn$;
~~~

**Annotated Lua outline.** This is one complete script, divided into consecutive code blocks for readability.

~~~lua
-- Amanapada.inbound_mail
-- Converts authenticated Keycloak submissions into branded amanapada emails.
-- Registered as an internal script: mcp_access = 0 and invokable = 0.

local ISSUER = "https://www.500passwords.com/realms/amanapada"
local LINK_PREFIX = ISSUER .. "/login-actions/action-token?key="
local APP_URL = "https://www.500nodes.com/amanapada/"
local CONFIRM_PREFIX = "https://www.500nodes.com/amanapada/mcp/register/confirm/"
local REGISTRATION_CLIENT = "amanapada-agent-registration"

-- Only these templates may be selected by an inbound Keycloak message.
local TEMPLATES = {
  ["registration.verify"] = "amanapada.registration.verify",
  ["signin.setup"] = "amanapada.signin.setup",
  ["account.verify"] = "amanapada.account.email_verify",
  ["account.password_reset"] = "amanapada.account.password_reset",
  ["account.email_update"] = "amanapada.account.email_update",
  ["account.actions"] = "amanapada.account.actions",
  ["account.security"] = "amanapada.account.security",
  ["account.test"] = "amanapada.account.test"
}

-- Run a parameterized query against the database supplied by Hydrogen.
local function query(event, sql, binds)
  local res, err = H.altquery_sync(event.database, sql, binds or {})
  if err or type(res) ~= "table" or res.error then
    error("database_unavailable", 0)
  end
  return res.rows or {}
end

-- Read database columns independently of the driver's letter case.
local function col(row, name)
  if row[name] ~= nil then return row[name] end
  return row[name:upper()]
end

-- Produce a permanent SMTP rejection without exposing message contents.
local function reject(reason)
  return { action = "reject", reason = reason }
end

-- Produce a temporary SMTP rejection so Keycloak can retry.
local function retry(reason)
  return { action = "retry", reason = reason }
end

-- Parse the phase 2 marker and reject missing, repeated, or unknown fields.
local function parse_marker(text)
  if type(text) ~= "string" or text:find("\0", 1, true) then return nil end
  local lines = {}
  local body = text:gsub("\r\n", "\n")

  -- Preserve empty lines while splitting the decoded plain-text body.
  for line in (body .. "\n"):gmatch("(.-)\n") do
    lines[#lines + 1] = line
  end

  -- Ignore only blank lines at the very beginning and end of the message.
  local first, last = 1, #lines
  while first <= last and lines[first] == "" do first = first + 1 end
  while last >= first and lines[last] == "" do last = last - 1 end
  if lines[first] ~= "-----BEGIN HYDROGEN-MAIL-V1-----"
      or lines[last] ~= "-----END HYDROGEN-MAIL-V1-----" then
    return nil
  end

  local allowed = { kind = true, expires_minutes = true, first_name = true, link = true }
  local fields = {}
  for i = first + 1, last - 1 do
    local name, value = lines[i]:match("^([a-z_]+): ?(.*)$")
    if not name or not allowed[name] or fields[name] ~= nil then return nil end
    fields[name] = value
  end
  return fields
end

-- Return decoded token claims only when the complete link belongs to this realm.
local function validate_link(link, received_at)
  if type(link) ~= "string" or #link > 8192 then return nil end
  if link:sub(1, #LINK_PREFIX) ~= LINK_PREFIX then return nil end

  -- Require a compact signed JWT and reject extra parameters, fragments, or encoding.
  local token = link:sub(#LINK_PREFIX + 1)
  local header, payload, signature = token:match("^([A-Za-z0-9_-]+)%.([A-Za-z0-9_-]+)%.([A-Za-z0-9_-]+)$")
  if not header or not payload or not signature then return nil end

  local decoded = H.crypto.base64_decode(payload, true)
  if not decoded then return nil end
  local claims = H.json.decode(decoded)
  if type(claims) ~= "table" or claims.iss ~= ISSUER then return nil end
  if type(claims.exp) ~= "number" or claims.exp <= received_at then return nil end

  -- Keycloak verifies the signature and single-use state when the person opens the link.
  return claims
end

-- Sanitize untrusted display text before rendering any part of an email.
local function clean(value, max_chars, fallback)
  if type(value) ~= "string" then value = "" end
  if not H.str.trim(value) then error("invalid_utf8", 0) end

  -- Remove ASCII and Unicode controls, bidirectional controls, and macro characters.
  local out, count = {}, 0
  for _, cp in utf8.codes(value) do
    local control = cp < 32 or (cp >= 127 and cp <= 159)
      or cp == 0x061C or cp == 0x200E or cp == 0x200F
      or (cp >= 0x202A and cp <= 0x202E)
      or (cp >= 0x2066 and cp <= 0x2069)
      or cp == 0x2028 or cp == 0x2029
    if control then
      out[#out + 1] = " "
    elseif cp ~= 37 then -- 37 is the percent sign used by Mail Relay macros.
      out[#out + 1] = utf8.char(cp)
    end
  end

  -- Collapse repeated whitespace and truncate on UTF-8 character boundaries.
  local normalized = H.str.trim(table.concat(out):gsub(" +", " "))
  local limited = {}
  for _, cp in utf8.codes(normalized) do
    if count >= max_chars then break end
    limited[#limited + 1] = utf8.char(cp)
    count = count + 1
  end
  local result = H.str.trim(table.concat(limited))
  if result == "" then result = fallback end

  -- Mail Relay does not escape values, so provide a separate HTML-safe version.
  return result, H.str.html_escape(result)
end

-- Compare a token's required-action list with one expected ordered list.
local function same_actions(actual, expected)
  if type(actual) ~= "table" or #actual ~= #expected then return false end
  for i = 1, #expected do
    if actual[i] ~= expected[i] then return false end
  end
  return true
end
~~~

Continue the same file with the main handler.

~~~lua
-- Validate one inbound message and queue exactly one templated email.
local function process(event)
  if type(event) ~= "table" or event.type ~= "mail.inbound"
      or event.key ~= "mail.inbound.keycloak" then
    return reject("unexpected_event")
  end
  local env = event.envelope
  if type(env) ~= "table" or env.tls ~= true or env.auth_user ~= "amanapada-keycloak" then
    return reject("untrusted_submission")
  end
  if type(env.to) ~= "table" or #env.to ~= 1 then
    return reject("invalid_recipients")
  end
  local recipient = env.to[1]

  local marker = parse_marker(event.text)
  if not marker then return reject("missing_or_invalid_marker") end
  local kind = marker.kind

  -- Security notifications and connection tests have no action link.
  local linkless = kind == "account.security" or kind == "account.test"
  local claims = nil
  local expires_text = nil
  if linkless then
    if marker.link ~= nil or marker.expires_minutes ~= nil then
      return reject("unexpected_link")
    end
  else
    claims = validate_link(marker.link, event.received_at)
    if not claims then return reject("invalid_link") end

    -- The displayed lifetime is numeric; the token's expiry remains authoritative.
    local minutes = marker.expires_minutes
    if type(minutes) ~= "string" or not minutes:match("^%d+$") or #minutes > 5 then
      return reject("invalid_expiry")
    end
    minutes = tonumber(minutes)
    if minutes > 10080 then return reject("invalid_expiry") end
    if minutes == 1440 then expires_text = "24 hours"
    elseif minutes == 0 then expires_text = "less than a minute"
    elseif minutes == 1 then expires_text = "1 minute"
    else expires_text = tostring(minutes) .. " minutes" end

    -- Email-change confirmation goes to the new address; all other links match the recipient.
    if kind ~= "account.email_update" and claims.eml ~= nil then
      if type(claims.eml) ~= "string"
          or H.str.lower_utf8(claims.eml) ~= H.str.lower_utf8(recipient) then
        return reject("recipient_mismatch")
      end
    end
  end

  local first_value = marker.first_name or ""
  local client, client_html, method

  if kind == "execute_actions" then
    if claims.typ ~= "execute-actions" then return reject("token_type_mismatch") end

    if claims.azp == REGISTRATION_CLIENT and same_actions(claims.rqac, { "VERIFY_EMAIL" }) then
      -- Bind the confirmation email to the pending registration through its nonce.
      local redirect = claims.reduri
      if type(redirect) ~= "string" or redirect:sub(1, #CONFIRM_PREFIX) ~= CONFIRM_PREFIX then
        return reject("invalid_redirect")
      end
      local nonce = redirect:sub(#CONFIRM_PREFIX + 1)
      if #nonce ~= 43 or not nonce:match("^[A-Za-z0-9_-]+$") then
        return reject("invalid_redirect")
      end

      local rows = query(event, [[
        SELECT email, first_name, client_name, keycloak_user_id
        FROM amanapada.agent_registrations
        WHERE nonce_hash = :NONCE_HASH
          AND outcome = 'new'
          AND status = 'pending'
          AND expires_at > NOW()
      ]], { NONCE_HASH = H.crypto.sha256_hex(nonce) })
      if #rows ~= 1 then return reject("registration_not_found") end

      local row = rows[1]
      local stored_email = col(row, "email")
      if type(stored_email) ~= "string"
          or H.str.lower_utf8(stored_email) ~= H.str.lower_utf8(recipient)
          or col(row, "keycloak_user_id") ~= claims.sub then
        return reject("registration_mismatch")
      end

      -- Use stored values only; never load or include the agent name in an email.
      kind = "registration.verify"
      first_value = col(row, "first_name") or ""
      local raw_client = col(row, "client_name") or ""
      raw_client = clean(raw_client, 60, "An AI assistant")

      -- Registration already limits client names to the characters allowed by section 8.1.
      client = raw_client
      client_html = H.str.html_escape(raw_client)
    elseif claims.azp == REGISTRATION_CLIENT then
      if same_actions(claims.rqac, { "webauthn-register-passwordless" }) then
        method = "a passkey saved in 1Password, on your device, or on a security key"
      elseif same_actions(claims.rqac, { "UPDATE_PASSWORD" }) then
        method = "a password"
      elseif same_actions(claims.rqac, { "UPDATE_PASSWORD", "CONFIGURE_TOTP" }) then
        method = "a password and an authenticator app such as 1Password"
      end

      if method then
        if claims.reduri ~= APP_URL then return reject("invalid_redirect") end
        kind = "signin.setup"
      else
        kind = "account.actions"
      end
    else
      kind = "account.actions"
    end
  elseif kind == "account.verify" then
    if claims.typ ~= "verify-email" then return reject("token_type_mismatch") end
  elseif kind == "account.password_reset" then
    if claims.typ ~= "reset-credentials" then return reject("token_type_mismatch") end
  end

  -- All unrecognized messages are rejected; there is no raw-forwarding fallback.
  local template = TEMPLATES[kind]
  if not template then return reject("unsupported_kind") end

  local first, first_html = clean(first_value, 60, "there")
  local params = { FIRST_NAME = first, FIRST_NAME_HTML = first_html }
  if linkless then
    params.APP_URL = APP_URL
  else
    -- Preserve the validated Keycloak link byte for byte.
    params.ACTION_URL = marker.link
    params.EXPIRES_TEXT = expires_text
  end
  if kind == "registration.verify" then
    params.CLIENT_NAME = client
    params.CLIENT_NAME_HTML = client_html
  elseif kind == "signin.setup" then
    params.SIGNIN_METHOD = method
  elseif kind == "account.test" then
    params = { APP_URL = APP_URL }
  end

  -- Derive a stable key without storing the action link itself as the key.
  local identity
  if linkless then
    for _, header in ipairs(event.headers or {}) do
      if type(header.name) == "string" and header.name:lower() == "message-id" then
        if identity then return reject("duplicate_message_id") end
        identity = recipient:lower() .. "\n" .. tostring(header.value or "")
        if header.value == "" then return reject("missing_message_id") end
      end
    end
    if not identity then return reject("missing_message_id") end
  else
    identity = marker.link
  end
  local key = "kc:" .. H.crypto.sha256_hex(identity)

  -- Check duplicates and reserve capacity across all web pods.
  local rows = query(event,
    "SELECT amanapada.reserve_inbound_mail(:KEY, :RECIPIENT) AS result",
    { KEY = key, RECIPIENT = H.crypto.sha256_hex(H.str.lower_utf8(recipient)) })
  local reservation = rows[1] and col(rows[1], "result")
  if reservation == "duplicate" then
    return { action = "drop", reason = "duplicate" }
  elseif reservation == "limited" then
    return retry("rate_limited")
  elseif reservation == "busy" then
    return retry("delivery_in_progress")
  elseif reservation == "conflict" then
    return reject("idempotency_conflict")
  elseif reservation ~= "reserved" then
    return retry("database_unavailable")
  end

  -- Queue the branded template; success means durable acceptance, not final delivery.
  local sent, err = H.mail.send_sync({
    template = template,
    to = recipient,
    params = params,
    idempotency_key = key
  })
  if err or not sent or not sent.message_id then
    -- Leave the reservation pending; a later retry reuses the same idempotency key.
    return retry("mail_queue_failed")
  end

  query(event,
    "UPDATE amanapada.inbound_mail_receipts SET state = 'queued', updated_at = NOW() WHERE idempotency_key = :KEY",
    { KEY = key })
  return { action = "queued" }
end

-- Hydrogen calls this global function with the parsed inbound message.
function handle_event(event)
  local ok, result = pcall(process, event)
  if ok then return result end
  if result == "invalid_utf8" then return reject("invalid_utf8") end
  -- Convert unexpected failures into a temporary refusal without logging message data.
  return retry("handler_unavailable")
end
~~~

**Unverified:** the Lua sandbox makes the standard `utf8` library available; if it does not, implement character iteration in Lua. Capture real Keycloak messages in T25 to confirm the serialized `typ`, `azp`, `eml`, `rqac`, and `reduri` claims and the action-token path of each enabled email type. Also confirm the existing `H.mail` idempotency behaviour before relying on a retry after a partial failure.

Store the Keycloak user id with 4673 before requesting the registration email, so the handler can match `claims.sub`. Delete old receipt rows during the daily amanapada cleanup as well, using the same 30-day retention. The existing registration limits in section 11 continue to apply.

### 18.4 amanapada mail templates [amanapada]

Create `amanapada/mcp/migrations/037_mailrelay_templates.sql` and apply it explicitly after 036. Garnet first ensures the Acuranzo Mail Relay tables and queries exist in the `amanapada` schema (tables from 1217–1222, queries mainly from 1223–1256). **Unverified:** whether those tables already exist in the amanapada database.

`mail_templates` columns (Acuranzo 1217): `template_id` integer primary key, `template_key` varchar(100) unique, `name` varchar(100), `status_a64` (0 inactive, 1 active, 2 deprecated), `subject_template` varchar(500), `text_template`, `html_template`, `collection` JSON, and common columns `valid_after`, `valid_until`, `created_id`, `created_at`, `updated_id`, `updated_at`.

Macros use `%NAME%`, `%NAME|default%`, and `%%` for a literal percent sign. **Nothing is escaped automatically.** All three parts of a message share one parameter map, so untrusted text has a plain macro for subject and text and an `_HTML` macro for HTML.

| `template_key` | Status | Macros |
| --- | --- | --- |
| `amanapada.registration.verify` | 1 | `FIRST_NAME`, `FIRST_NAME_HTML`, `CLIENT_NAME`, `CLIENT_NAME_HTML`, `ACTION_URL`, `EXPIRES_TEXT` |
| `amanapada.signin.setup` | 1 | `FIRST_NAME`, `FIRST_NAME_HTML`, `SIGNIN_METHOD`, `ACTION_URL`, `EXPIRES_TEXT` |
| `amanapada.usage.low` | 0, future placeholder | `FIRST_NAME`, `FIRST_NAME_HTML`, `TREE_TITLE`, `TREE_TITLE_HTML`, `USAGE_SUMMARY`, `USAGE_SUMMARY_HTML`, `APP_URL` |
| `amanapada.purchase.completed` | 0, future placeholder | `FIRST_NAME`, `FIRST_NAME_HTML`, `PRODUCT_NAME`, `PRODUCT_NAME_HTML`, `AMOUNT_TEXT`, `ORDER_ID`, `APP_URL` |
| `amanapada.account.email_verify` | 1 | `FIRST_NAME`, `FIRST_NAME_HTML`, `ACTION_URL`, `EXPIRES_TEXT` |
| `amanapada.account.password_reset` | 1 | Same as `amanapada.account.email_verify` |
| `amanapada.account.email_update` | 1 | Same as `amanapada.account.email_verify` |
| `amanapada.account.actions` | 1 | Same as `amanapada.account.email_verify` |
| `amanapada.account.security` | 1 | `FIRST_NAME`, `FIRST_NAME_HTML`, `APP_URL` |
| `amanapada.account.test` | 1 | `APP_URL` |

**Content.** Separate paragraphs below at ` / ` with two newlines in plain text. In HTML, put each paragraph in `<p style="margin:0 0 16px;line-height:1.5;color:#f3ead8;">…</p>` and use the corresponding `_HTML` macro. Replace a standalone link paragraph with the branded button below.

| Template | Subject | Paragraphs | Button |
| --- | --- | --- | --- |
| `registration.verify` | `%CLIENT_NAME% asked to start an amanapada archive for you` | Hello %FIRST_NAME%, / %CLIENT_NAME% asked to start an amanapada archive for you. / If you asked for this, open the link below and press Confirm. This confirms your email address and lets %CLIENT_NAME% work in your new archive. / %ACTION_URL% / The link works once and expires in %EXPIRES_TEXT%. / If you did not ask for this, ignore this email. Nothing will be created, and the request expires on its own. / amanapada | Review and confirm |
| `signin.setup` | `Set up web sign-in for amanapada` | Hello %FIRST_NAME%, / Use the link below to set up web sign-in for amanapada with %SIGNIN_METHOD%. / %ACTION_URL% / The link works once and expires in %EXPIRES_TEXT%. / If you did not ask for this, ignore this email. / amanapada | Set up web sign-in |
| `usage.low` | `Your amanapada archive is running low on space` | Hello %FIRST_NAME%, / %TREE_TITLE%: %USAGE_SUMMARY% / %APP_URL% / amanapada | Manage your archive |
| `purchase.completed` | `Your amanapada purchase is complete` | Hello %FIRST_NAME%, / Thank you. Your purchase of %PRODUCT_NAME% (%AMOUNT_TEXT%) is complete. / Order: %ORDER_ID% / %APP_URL% / amanapada | Open amanapada |
| `account.email_verify` | `Confirm your email for amanapada` | Hello %FIRST_NAME%, / Confirm your email address for amanapada. / %ACTION_URL% / The link works once and expires in %EXPIRES_TEXT%. / If you did not ask for this, ignore this email. / amanapada | Confirm email |
| `account.password_reset` | `Reset your amanapada password` | Hello %FIRST_NAME%, / Use the link below to set a new password. / %ACTION_URL% / The link works once and expires in %EXPIRES_TEXT%. / If you did not ask for this, ignore this email. / amanapada | Set a new password |
| `account.email_update` | `Confirm your new email for amanapada` | Hello %FIRST_NAME%, / Confirm this email address for your amanapada account. / %ACTION_URL% / The link works once and expires in %EXPIRES_TEXT%. / If you did not ask for this, ignore this email. / amanapada | Confirm new email |
| `account.actions` | `Complete your amanapada account setup` | Hello %FIRST_NAME%, / Use the link below to complete your amanapada account setup. / %ACTION_URL% / The link works once and expires in %EXPIRES_TEXT%. / If you did not ask for this, ignore this email. / amanapada | Continue |
| `account.security` | `Security notice for your amanapada account` | Hello %FIRST_NAME%, / There was a security event or a change to the sign-in settings of your amanapada account. / If you do not recognize this activity, review your account security. / %APP_URL% / amanapada | Open amanapada |
| `account.test` | `amanapada email test` | This is a test email from amanapada. / %APP_URL% / amanapada | Open amanapada |

The template names in this content table omit the prefix `amanapada.`.

`SIGNIN_METHOD` is one of three fixed values derived from the required actions: `a passkey saved in 1Password, on your device, or on a security key`, `a password`, or `a password and an authenticator app such as 1Password`. `EXPIRES_TEXT` is `24 hours` for 1440, `less than a minute` for 0, `1 minute` for 1, and otherwise `<n> minutes`.

**HTML layout.** Store the full layout in each row, replacing `<!--CONTENT-->`:

~~~html
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="dark">
<style>
@font-face { font-family: 'Vanadium Sans'; src: url('https://www.500nodes.com/fonts/VanadiumSans-SemiExtended.woff2') format('woff2'); font-weight: 400 700; font-style: normal; }
</style>
</head>
<body style="margin:0;padding:0;background-color:#120e0b;color:#f3ead8;font-family:'Vanadium Sans',-apple-system,BlinkMacSystemFont,'Segoe UI',Arial,sans-serif;">
<table role="presentation" width="600" cellpadding="0" cellspacing="0" align="center" style="background-color:#120e0b;">
<tr><td style="padding:32px 28px;border-top:4px solid #e3be72;font-family:'Vanadium Sans',-apple-system,BlinkMacSystemFont,'Segoe UI',Arial,sans-serif;">
<div style="color:#e3be72;font-size:28px;font-weight:600;padding-bottom:24px;">amanapada</div>
<!--CONTENT-->
<div style="border-top:1px solid #e3be72;margin-top:28px;padding-top:16px;color:#c9bba3;font-size:13px;">amanapada</div>
</td></tr>
</table>
</body>
</html>
~~~

Button, replacing the label and using `%APP_URL%` where appropriate:

~~~html
<p style="margin:24px 0;"><a href="%ACTION_URL%" style="display:inline-block;background-color:#e3be72;color:#120e0b;text-decoration:none;padding:12px 20px;border-radius:4px;font-weight:600;">Review and confirm</a></p>
<p style="margin:0 0 16px;line-height:1.5;color:#c9bba3;font-size:13px;word-break:break-all;">If the button does not work, open this link: %ACTION_URL%</p>
~~~

Many email clients block web fonts; they will use the fallback fonts. Do not put a single `%` character elsewhere in a template.

**Seeding.** In one transaction, lock `mail_templates` and `mail_routes` in `SHARE ROW EXCLUSIVE` mode. For each row, insert into the columns listed above, allocating `COALESCE(MAX(template_id),0)+1` as `template_id`, storing the macro list in `collection`, and setting common columns as for the route. Use PostgreSQL dollar quoting. End each insert with `ON CONFLICT (template_key) DO UPDATE`, updating `name`, the three template bodies, `collection`, `updated_id`, and `updated_at`, while preserving the existing status. Insert the route from section 18.3 inactive, and activate it at phase 2 cutover.

**Sanitization.** Apply in Hydrogen to inbound mail and in Lua to future notices:

1. Reject invalid UTF-8; registration normalizes names when storing them.
2. Replace control characters, including CR, LF, and TAB, and Unicode bidirectional controls with spaces. Collapse whitespace and trim.
3. Limit first names and client names to 60 Unicode code points; tree titles, product names, and usage summaries to 120.
4. For client names, keep only Unicode letters, decimal digits, spaces, and `. _ - '`.
5. Remove `%` from untrusted values. Write usage as, for example, `4 percent remaining`.
6. Use `there` if the first name is empty and `An AI assistant` if the client name is empty.
7. Escape HTML values: `&` → `&amp;`, `<` → `&lt;`, `>` → `&gt;`, `"` → `&quot;`, `'` → `&#39;`. Lua provides `H.str.html_escape(s)`.
8. Implement sanitization locally in Lua, as in the `clean` function in section 18.3. No new Hydrogen sanitization API is needed.
9. `AMOUNT_TEXT` is generated by the server, for example `CAD 12.00`. `ORDER_ID` matches `[A-Za-z0-9_-]{1,80}`. `APP_URL` is always `https://www.500nodes.com/amanapada/`.
10. Reject any rendered subject containing CR, LF, or NUL.

**Future notices.** Keep both future templates inactive until their features are approved. Send only from internal scripts (`mcp_access: 0`), using `H.mail.send_sync` in template mode, to the account's verified email resolved by the server. Future notice scripts apply the same limits through `amanapada.reserve_inbound_mail`, using the notice idempotency key, and mark the receipt queued after sending.

~~~lua
-- Sanitize untrusted text before placing it in an email.
-- Copy the clean() function from Amanapada.inbound_mail into this internal script.
local function mail_text(value, max_chars, fallback)
  -- Prepare separate plain-text and HTML-safe values for an email.
  return clean(value, max_chars, fallback)
end

-- Queue a low-space notice to a verified recipient selected by the server.
local function send_low_space(recipient, account_id, tree_id, utc_day, first_name, title, summary)
    local first, first_html = mail_text(first_name, 60, "there")
    local tree, tree_html = mail_text(title, 120, "Your archive")
    local usage, usage_html = mail_text(summary, 120, "Your archive is running low on space.")
    local result, err = H.mail.send_sync({
        template = "amanapada.usage.low",
        to = recipient,
        params = {
            FIRST_NAME = first,
            FIRST_NAME_HTML = first_html,
            TREE_TITLE = tree,
            TREE_TITLE_HTML = tree_html,
            USAGE_SUMMARY = usage,
            USAGE_SUMMARY_HTML = usage_html,
            APP_URL = "https://www.500nodes.com/amanapada/"
        },
        idempotency_key = "usage-low:" .. tostring(tree_id) .. ":" .. utc_day .. ":" .. tostring(account_id)
    })
    -- Success means the message was queued, not that it was delivered.
    if err then
        H.log.error("low-space mail failed: %s", tostring(err))
        return false
    end
    return result.message_id ~= nil
end
~~~

Purchase notices use the same pattern with `amanapada.purchase.completed` and `idempotency_key = "purchase:" .. H.crypto.sha256_hex(order_id)`. Never fall back to freeform mail or direct SMTP if a template send fails.


### 18.5 Deployment configuration [Operator/Garnet]

The amanapada MCP deployment currently has no Mail Relay configuration. Both `t-amanapada/amanapada-hydrogen-web` (3 replicas) and `t-amanapada/amanapada-hydrogen-mcp` (1 replica) run from `/tnt` with `hydrogen/hydrogen-amanapada.json`, which is `/fvl/tnt/t-amanapada/hydrogen/hydrogen-amanapada.json`. Do not change `t-500nodes`.

Garnet owns the SMTP credentials, the listener, the certificate, and the network rules. Add the following to the shared file in phase 2:

~~~json
{
  "MailRelay": {
    "Enabled": true,
    "OutboundEnabled": true,
    "InboundEnabled": true,
    "InboundRequireAuth": true,
    "ListenPort": 2525,
    "Database": "AMANAPADA",
    "DefaultFrom": "<verified amanapada sender address>",
    "DefaultReplyTo": "<amanapada support address>",
    "AdminRecipients": [],
    "Workers": 2,
    "Queue": {
      "MaxInMemory": 1000,
      "Persist": true,
      "RetryAttempts": 5,
      "InitialDelaySeconds": 5,
      "MaxDelaySeconds": 300,
      "DebounceSeconds": 0,
      "StaleTimeoutSeconds": 300
    },
    "Templates": { "ReloadIntervalSeconds": 60 },
    "Events": {
      "Enabled": false,
      "Rules": {
        "mail.inbound.keycloak": "Amanapada.inbound_mail"
      }
    },
    "Security": {
      "SenderPolicy": 1,
      "AllowSenders": ["<domain of the verified sender>"],
      "BlockSenders": []
    },
    "RateLimit": {
      "Enabled": true,
      "Scope": 0,
      "MaxRequestsPerInterval": 600,
      "IntervalSeconds": 60
    },
    "Servers": [
      {
        "Host": "${env.AMANAPADA_SMTP_HOST}",
        "Port": "${env.AMANAPADA_SMTP_PORT}",
        "Username": "${env.AMANAPADA_SMTP_USER}",
        "Password": "${env.AMANAPADA_SMTP_PASS}",
        "UseTLS": true,
        "TLSMode": 3,
        "AuthMode": 1,
        "TimeoutSeconds": 30
      }
    ],
    "InboundHook": {
      "Enabled": true,
      "Username": "${env.AMANAPADA_MAILRELAY_INBOUND_USER}",
      "Password": "${env.AMANAPADA_MAILRELAY_INBOUND_PASS}",
      "CertFile": "/etc/hydrogen/mailrelay-tls/tls.crt",
      "KeyFile": "/etc/hydrogen/mailrelay-tls/tls.key",
      "RouteEvents": {
        "18001": "mail.inbound.keycloak"
      },
      "MaxMessageBytes": 65536,
      "TimeoutSeconds": 15
    }
  }
}
~~~

- `MAIL_GUIDE.md` shows `TLSMode` as a string, but `config_mail_relay.c` reads an integer. Use `3` for required STARTTLS, or `2` if the outbound provider uses implicit TLS. `AuthMode: 1` is PLAIN.
- Confirm database connection: the configured `MailRelay.Database` must match the existing connection name; `AMANAPADA` is the name used by amanapada Lua scripts.
- The shared configuration enables the listener on every pod, while only the web pod Service exposes it. The MCP listener also requires TLS and authentication. Mount the submission credential and TLS secret into both deployments, or let Garnet use a separate web configuration and leave inbound disabled on MCP.
- Keep `MAILRELAY_INBOUND_TEST_MODE` unset. Do not grant the REST `mail_send` role to ordinary users or agents.

| Secret or setting | Contents and consumers |
| --- | --- |
| `t-amanapada/amanapada-mailrelay-outbound` | Keys `host`, `port`, `username`, `password` → `AMANAPADA_SMTP_HOST`, `AMANAPADA_SMTP_PORT`, `AMANAPADA_SMTP_USER`, `AMANAPADA_SMTP_PASS` on web and MCP pods. |
| `t-amanapada/amanapada-mailrelay-submission` | Keys `username` = `amanapada-keycloak` and `password` = random 32-byte value → `AMANAPADA_MAILRELAY_INBOUND_USER` and `AMANAPADA_MAILRELAY_INBOUND_PASS` on each pod running the listener. Garnet enters the same credential into Keycloak. |
| `t-amanapada/amanapada-mailrelay-tls` | `tls.crt` and `tls.key`, mounted read-only on each pod running the listener at `/etc/hydrogen/mailrelay-tls`. Certificate must cover the Service DNS name below. |
| Sender addresses | Andrew or Garnet supplies the verified sender and support addresses; these are **unverified**. |

Create ClusterIP Service `t-amanapada/amanapada-mailrelay-smtp`, selecting labels `app: amanapada-hydrogen-web` and `domain: Hydrogen`, port `2525` to target port `2525`. Add container port 2525 to the web deployment. Do not expose this port through Traefik or any public Service.

Add a NetworkPolicy on those web pods allowing TCP 2525 only from namespace `t-500passwords` (namespace label `kubernetes.io/metadata.name: t-500passwords`) and pods labelled `app: keycloak-500passwords`, `tenant: t-500passwords`. The policy must also preserve existing ingress to web ports 7000 and 7002. **Unverified:** whether the cluster network plugin enforces NetworkPolicy; currently `t-amanapada` has none.

**Keycloak realm settings for phase 2.** Garnet securely saves the previous `smtpServer` and `emailTheme`, then updates only these fields:

~~~json
{
  "smtpServer": {
    "host": "amanapada-mailrelay-smtp.t-amanapada.svc.cluster.local",
    "port": "2525",
    "from": "<verified amanapada sender address>",
    "fromDisplayName": "amanapada",
    "replyTo": "<amanapada support address>",
    "auth": "true",
    "authType": "basic",
    "user": "amanapada-keycloak",
    "password": "<from amanapada-mailrelay-submission>",
    "starttls": "true",
    "ssl": "false"
  },
  "emailTheme": "amanapada"
}
~~~

Add the listener's issuing CA to Keycloak's trust store and keep hostname verification enabled. **Unverified:** the current realm SMTP settings and trust store.

### 18.6 Phasing and owners

**Phase 1: launch with themed Keycloak emails [amanapada, Operator/Garnet].** Keep Keycloak on its existing authenticated SMTP server. Create `amanapada/keycloak-theme-email/phase1/` containing `theme.properties` with `parent=base`, and package it into the `500passwords-themes` provider jar as `theme/amanapada/email/`. Set realm `emailTheme` to `amanapada` with Andrew's OK.

- Create both `text/` and `html/` versions of `executeActions.ftl` and `email-verification.ftl`. Also theme `password-reset.ftl` so the web sign-in fallback in D7 has the same appearance.
- Use the HTML layout and wording from section 18.4.
- In `executeActions.ftl`, render the registration content only when `user.attributes['agent_registration_id']??` and `requiredActions` contains exactly `VERIFY_EMAIL`. Render sign-in setup content when `requiredActions` is non-empty and every action is one of `webauthn-register-passwordless`, `UPDATE_PASSWORD`, or `CONFIGURE_TOTP`. Otherwise render the generic account-actions content.
- `email-verification.ftl` renders the ordinary email-verification content, unless the user has `agent_registration_id` and has not verified the email; in that case use the registration content.
- Get the client product name from `(user.attributes['agent_client_name'])!'An AI assistant'`. Keycloak's `ProfileBean.getAttributes()` returns a map of strings. **Unverified:** whether the realm's user-profile settings expose these custom attributes to email templates; test this before launch.
- Start HTML files with `<#ftl output_format="HTML">` and escape every inserted value, including `${link?html}`. Start text files with `<#ftl output_format="plainText">`.
- Remove line breaks from names. Never include the agent name.
- Set subjects in `messages/messages_en.properties`: `emailVerificationSubject=Confirm your email for amanapada`, `executeActionsSubject=Complete your amanapada account setup`, and `passwordResetSubject=Reset your amanapada password`. The email body contains the specific client product name.
- Validate the link before rendering:

~~~freemarker
<#if !link?matches("https://www\\.500passwords\\.com/realms/amanapada/login-actions/action-token\\?key=[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+")>
<#stop "Invalid amanapada email link">
</#if>
~~~

**Phase 2: move Keycloak SMTP to Mail Relay.**

1. **[Hydrogen] (dev):** ship section 18.2 with its unit tests.
2. **[amanapada] (Amaranth):** prepare migration 037 and a second complete theme variant under `amanapada/keycloak-theme-email/phase2/` containing the markers. Store the Keycloak user id before sending registration email. Register and deploy Andrew's `Amanapada.inbound_mail` script.
3. **[Operator/Garnet]:** apply database migrations, create secrets, Service, and NetworkPolicy, add the Mail Relay configuration, and restart both deployments.
4. Run T24–T31 on staging.
5. With Andrew's OK, switch the live realm to the phase 2 theme and Mail Relay SMTP together. Insert the route at cutover if it was not inserted earlier.
6. **Rollback:** restore Keycloak's previous SMTP settings and the phase 1 theme together.

| Owner | Responsibility |
| --- | --- |
| **[Hydrogen] (dev)** | Generic inbound listener, route matching, STARTTLS, SMTP authentication, MIME parsing, and the Lua hook defined in section 18.2. |
| **[amanapada] (Amaranth)** | Both Keycloak theme variants, migration 037, template rows, Lua manifest entry, and acceptance tests. |
| **[Andrew]** | Writes `amanapada/mcp/lua/inbound_mail.lua`: marker parsing, link validation, template selection, sanitization, idempotency, and rejection. |
| **[Operator/Garnet]** | SMTP credentials, Secrets, listener Service, TLS, NetworkPolicy, database migration rollout, Keycloak realm changes. |
| **[Andrew decisions]** | Wording, sender and support addresses if not already established, and live realm changes. |


### 18.7 Acceptance tests

Run on staging first. Run live tests only with Andrew's OK, using addresses Andrew controls.

| # | Test | Pass condition |
| --- | --- | --- |
| T24 | **Phase 1 themed Keycloak mail.** Send registration, ordinary verification, each sign-in setup method, and password-reset emails using phase 1. | Every email has the dark background, gold `#e3be72`, lowercase `amanapada`, and Vanadium Sans with fallbacks. Each link works. The client product name appears in registration email; the agent name never appears. |
| T25 | **Generic hook and surviving link.** Test Hydrogen with `InboundHook` absent and disabled, then enabled with a test handler. Generate a real registration email through `execute-actions-email` with `["VERIFY_EMAIL"]`. Repeat for all three sign-in setup methods and ordinary verification. | Disabled hook runs no inbound Lua. Enabled hook passes headers, decoded text and HTML, and envelope to the configured Lua handler. The action link in outbound text and HTML is identical byte for byte to Keycloak's link and works. |
| T26 | **Lua template mapping.** Inspect text and HTML for every template in section 18.4. Run the amanapada Lua handler against fixtures for each marker kind. Activate future templates only during this staging test. | Each message uses the mapped template and branding, with no marker or unresolved macro. Future templates return to inactive afterwards. |
| T27 | **Rejected messages and unauthorized submission.** Submit missing and duplicate markers, unknown kinds, and links for another host or realm, HTTP, extra parameters, a fragment, an expired token, or another recipient. Connect without TLS, with wrong credentials, and from another pod. Make a test handler attempt freeform mail, a second send, or another recipient. | Each attempt is rejected or blocked. No message is queued or sent, and the original message is never forwarded. Each rejected SMTP command receives one error reply. |
| T28 | **Idempotency and handler returns.** Submit the same message twice and concurrently to two pods. Test handler returns for drop, reject, retry, nil, timeout, and an error after queueing. | One queued message and one delivered email per key. SMTP replies match section 18.2. A new Keycloak link produces a separate email. |
| T29 | **Rate limits.** On staging, use test fixtures to reach the Lua handler's per-recipient and global limits, or temporarily lower those limits in a staging copy. Submit a duplicate as well. | Excess new messages receive `451` and are not queued. Duplicates do not consume the limit. Restore the normal handler afterwards. |
| T30 | **No injection through display names.** Test names containing `<script>`, `" onmouseover="x`, `&`, `%ACTION_URL%`, and CR/LF followed by `Bcc: attacker@example.com`, through registration input and authenticated test markers, in the applicable phases. | Invalid registration input remains rejected. Accepted values appear as text, HTML is escaped, macros are not expanded again, and no additional header or recipient is created. |
| T31 | **Expiry, audit, and rollback.** Submit an expired token. Simulate a missing Lua script and a database failure. Search audit logs and configuration dumps. Roll staging back to phase 1 and send another email. | Expired mail is rejected. Missing script and database failure return a temporary error. Each completed submission has one audit line. Logs and dumps contain no passwords, action links, or message bodies. Phase 1 email is delivered with the same branding. |

