# Hydrogen Configuration Guide

## Introduction

Hydrogen uses a JSON-based configuration system that allows you to customize all aspects of the server. This guide explains the core concepts of the configuration system. For detailed settings of specific subsystems, please refer to their dedicated configuration guides.

## Configuration File Basics

### Default Configuration

By default, Hydrogen looks for its settings in `hydrogen.json` in the same directory as the executable. You can specify a different configuration file when starting Hydrogen:

```bash
./hydrogen /path/to/your/config.json
```

### File Structure

The configuration file is organized into logical sections, each controlling a different subsystem:

```json
{
    "ServerName": "Philement/hydrogen",
    "LogFile": "/var/log/hydrogen.log",
    "WebServer": { ... },
    "WebSocket": { ... },
    "PrintQueue": { ... },
    "mDNSServer": { ... },
    "Swagger": { ... },
    "Terminal": { ... },
    "Logging": { ... },
    "SMTPRelay": { ... },
    "Databases": { ... }
}
```

## Subsystem Configuration Guides

Each major subsystem has its own detailed configuration guide:

- [Web Server Configuration](/docs/H/core/reference/webserver_configuration.md) - HTTP server settings
- [WebSocket Configuration](/docs/H/core/reference/websocket_configuration.md) - Real-time updates
- [Print Queue Configuration](/docs/H/core/reference/printqueue_configuration.md) - Job management
- [mDNS Configuration](/docs/H/core/reference/mdns_configuration.md) - Network discovery
- [Swagger Configuration](/docs/H/core/reference/swagger_configuration.md) - API documentation
- [Terminal Configuration](/docs/H/core/reference/terminal_configuration.md) - Web terminal
- [Logging Configuration](/docs/H/core/reference/logging_configuration.md) - Log management
- [SMTP Relay Configuration](/docs/H/core/reference/smtp_configuration.md) - Email handling
- [Database Configuration](/docs/H/core/reference/database_configuration.md) - Database connections
- [System Resources](/docs/H/core/reference/resources_configuration.md) - Resource management
- [Blob stores](/docs/H/api/blob/blob_operator.md) - Shared archive, key, unlock file, and backup split

## OAuth 2.1 keys

Every key below is optional. The compiled default leaves the feature off, and a deployment that omits the object is unchanged. Behaviour, bind names, and the inert case are in [oidc_oauth21.md](/docs/H/api/oidc/oidc_oauth21.md). MCP listen behaviour is in [mcp_endpoints.md](/docs/H/api/mcp/mcp_endpoints.md).

### OIDC_RP

| Key | Type | Default | Validation | Inert when |
| --- | --- | --- | --- | --- |
| `StoreBackend` | string | `memory` | `memory` or `database` | `memory` keeps state and handoff in the process |
| `StoreEncryptionKey` | string | unset | 32 bytes, hex or base64, when the backend is `database` | Ignored while the backend is `memory` |
| `Providers[].PostLoginHook.QueryRef` | int | 0 | `>= 0`, and not set together with `Script` | 0 and an empty `Script` skip the hook |
| `Providers[].PostLoginHook.Script` | string | `""` | Lua group name, and not set together with `QueryRef` | Empty and `QueryRef` 0 skip the hook |
| `Providers[].PostLoginHook.RequireEmailVerified` | bool | true | Boolean | An unverified email skips the hook |
| `Providers[].PostLoginHook.OnFailure` | string | `deny` | `deny` or `continue` | `deny` refuses the sign-in after a hook failure |
| `Providers[].PostLoginHook.TimeoutSeconds` | int | 10 | 1..30 | Outside 1..30 refuses the sign-in |
| `Providers[].IdpTokens.Store` | bool | false | Boolean. True needs `Database` and a 32-byte key | false stores no IdP tokens |
| `Providers[].IdpTokens.EncryptionKey` | string | unset | 32 bytes, hex or base64 | Required only when `Store` is true |
| `Providers[].IdpTokens.RefreshSkewSeconds` | int | 30 | 0..3600 | Used only when `Store` is true |
| `Providers[].IdpTokens.RefreshLockSeconds` | int | 15 | 5..120 | Used only when `Store` is true |
| `Providers[].AccountProxy.Enabled` | bool | false | True needs `IdpTokens.Store` and `AllowedPaths` | false does not proxy |
| `Providers[].AccountProxy.Path` | string | `/api/auth/oidc/account` | Starts with `/`, no `..` | Unused while disabled |
| `Providers[].AccountProxy.AllowedPaths` | array | empty | At most 16. Method `GET`, `POST`, `PUT`, or `DELETE` | Empty refuses launch when the proxy is enabled |
| `Providers[].AccountProxy.MaxResponseBytes` | int | 65536 | 1024..1048576 | Checked even when the proxy is off |
| `Providers[].AccountProxy.TimeoutSeconds` | int | 5 | 1..30 | Checked even when the proxy is off |
| `Providers[].BackchannelLogout.Enabled` | bool | false | True needs `Database` and a path that starts with `/` | false is a 404 on the path |
| `Providers[].BackchannelLogout.Path` | string | `/api/auth/oidc/backchannel-logout` | Starts with `/` when enabled | Unused while disabled |
| `Providers[].BackchannelLogout.JtiTtlSeconds` | int | 3600 | 60..86400 | Checked even when logout is off |
| `Providers[].BackchannelLogout.MaxClockSkewSeconds` | int | 60 | 0..300 | Checked even when logout is off |
| `Providers[].AccountLinking.NormalizedEmailLookupQueryRef` | int | 0 | `>= 0` | 0 keeps lookup on #082 |
| `Providers[].AccountLinking.EmailKeyClaimQueryRef` | int | 0 | `>= 0`. Above 0 requires the finish ref | 0 keeps today's create path |
| `Providers[].AccountLinking.EmailKeyFinishQueryRef` | int | 0 | `>= 0` | Unused while the claim ref is 0 |
| `Providers[].AccountLinking.ProvisionContactQueryRef` | int | 0 | `>= 0` | 0 skips the contact call |
| `Providers[].ProvisioningLimit.MaxNewAccountsPerHour` | int | 0 | 0..1000000. Above 0 requires `CounterQueryRef` | 0 does not call the counter |
| `Providers[].ProvisioningLimit.CounterQueryRef` | int | 0 | `>= 0` | Unused while the max is 0 |
| `Providers[].ProvisioningLimit.RetryAfterSeconds` | int | 900 | 1..86400 | Sent only on `signup_paused` |

### API

| Key | Type | Default | Validation | Inert when |
| --- | --- | --- | --- | --- |
| `RequireStrongJWTSecret` | bool | false | When true, `JWTSecret` must be at least 32 bytes, must not contain `${`, and must not be `default` | false allows a short secret to start |

### MCP

| Key | Type | Default | Validation | Inert when |
| --- | --- | --- | --- | --- |
| `StatelessSessions` | bool | false | Boolean | false keeps `Mcp-Session-Id` |
| `MetadataUrl` | string | unset | `http://` or `https://`, no whitespace | unset builds the PRM URL from `Resource` |
| `MetadataPath` | string | unset | Empty or starts with `/` | unset serves PRM on the well-known paths |
| `ScopesSupported` | array | empty | Non-empty entries, no whitespace, at most 16 | Empty falls back to `RequiredScopes` |
| `ChallengeScopes` | array | empty | Same rules as `ScopesSupported` | Empty omits `scope` on the 401 challenge |
| `CorsEnabled` | bool | false | Boolean | false adds no CORS headers on RPC responses |
| `CorsAllowedOrigins` | array | empty | `*` or an `https` origin, at most 32 | Unused while CORS is off |
| `RequireAudience` | bool | derived | Boolean. Omitted becomes true when an OIDC acceptor is on and `Resource` is set | A JSON false turns the check off |
| `OidcAccountQueryRef` | int | 0 | `>= 0`. Above 0 requires `Database` | 0 uses the built-in identity lookup |
| `ConnectionPolicyQueryRef` | int | 0 | `>= 0`. Above 0 requires `Database` | 0 skips the policy query |
| `ConnectionMaxInFlight` | int | 0 | 0..64 | 0 does not cap in-flight calls |
| `ConnectionRatePerMinute` | int | 0 | 0..10000 | 0 does not rate-limit |
| `ConnectionRateBurst` | int | 0 | 0..10000 | 0 uses the per-minute value as the bucket size |
| `LimiterSlots` | int | 32768 | 128..65536 | Both connection limits are 0. The table is still allocated |
| `ConnectionLimitScope` | string | `account_client` | `account_client` or `account` | `account_client` counts per client id |
| `ConnectionReplaceUrl` | string | `""` | Empty or an `https` URL with a host | Empty omits the replacement URL |
| `ExemptPatFromClaims` | bool | false | Boolean | false runs session claims for `pat_` tokens when `ClaimParams` is set |
| `OidcProvisionOnFirstUse` | bool | false | Requires `AcceptOidcRp` and `Database` | false does not create an account on first MCP use |
| `OidcProvider` | string | `""` | Empty, or the `Name` of an `OIDC_RP` provider | Empty uses the first provider |
| `OidcRequireEmailVerified` | bool | true | Boolean | true refuses an unverified email on first use |
| `ConnectionPolicyAppliesToHydrogenJWT` | bool | false | Boolean | false does not run the policy query for a Hydrogen JWT |
| `OverloadStatus` | int | 200 | 200 or 429 | 200 keeps JSON-RPC `-32000` and HTTP 200 |
| `MaxConnections` | int | 1000 | 1..10000 | Per-pod socket cap. Over-limit connections are closed, not HTTP 429 |
| `MaxConnectionsPerIP` | int | 1000 | 1..10000 | Counts the direct TCP peer, not `X-Forwarded-For`. Behind a reverse proxy, use 1000 or more |
| `ConnectionTimeout` | int | 300 | 0..3600 seconds. 0 disables | Idle seconds. Activity resets the timer. A suspended RPC does not time out |

### Reverse proxies

`WebServer.MaxConnectionsPerIP` and `MCP.MaxConnectionsPerIP` count the direct TCP peer. Behind a reverse proxy, set that listener's per-IP limit to 1000 or more and raise its total limit to match the expected load. See [Connection limits behind a reverse proxy](/docs/H/core/reference/service.md#connection-limits-behind-a-reverse-proxy).

## Databases.Connections

Session claims are off unless a connection sets `ClaimParams`. The settings table is in [Database Configuration](/docs/H/core/reference/database_configuration.md).

`ClaimParams` maps a query parameter name to a claim path. A path is `user_id` or one level under the session object, `session.<identifier>`. v1 claim parameters are integers. The config does not declare a type.

`RequiredAuthParams` is an array of parameter names that the request must supply. Every name must also be a key in `ClaimParams`.

`SessionClaimsQueryRef` overrides the system query. The default is 184 when a path uses `session.<identifier>` and this key is omitted. A map that uses only `user_id` does not use the query, and the stored ref stays 0 unless the key is set.

```json
"ClaimParams": {
  "ACCOUNT_ID": "user_id",
  "TREE_ID": "session.tree_id"
},
"RequiredAuthParams": ["TREE_ID"],
"SessionClaimsQueryRef": 184
```

The parameter name `ACCOUNT_ID` is the name in `ClaimParams`. The SQL parameter on query 184 is `:ACCOUNTID`. Those are different strings.

Validation runs when the configuration loads. A bad value stops startup. The log line is `Database <name>: <detail>`.

- `ClaimParams` must be a non-empty object of at most 32 string values.
- Each parameter name is an identifier: a letter or `_`, then letters, digits, or `_`, 1 to 64 characters.
- Each path is exactly `user_id`, or `session.` plus an identifier of that same shape. `database`, `roles`, `pat_id`, and a second level such as `session.tree.id` are rejected.
- `RequiredAuthParams` must be an array of at most 32 identifiers. Duplicates are rejected. Each name must be a key in `ClaimParams`.
- `SessionClaimsQueryRef` must be a JSON integer from 1 to 999999. A JSON real is rejected.
- `RequiredAuthParams` or `SessionClaimsQueryRef` without `ClaimParams` is rejected.
- An empty `ClaimParams` object is rejected. Omitting `ClaimParams` leaves the feature off.
- A `session.*` path stores a positive `SessionClaimsQueryRef`. When the key is omitted, Hydrogen uses 184. Whether that query row exists is checked when a token is minted. A successful row stores that JSON object on the token as `session`. A missing query, a failed query, or a result that is not one JSON object refuses the token. Renewal runs the query again.
- `BlobCell` requires `ClaimParams`. It is one identifier, the same shape as a claim name. It names a key in the token `session` object. `tree_id` reads `session.tree_id`. A path such as `session.tree_id` is rejected.
- `BlobCellQuotaQueryRef` requires `BlobCell`. It is a JSON integer from 1 to 999999. The application supplies that query. Hydrogen binds `CELL_ID` and reads one integer `quota_bytes`. Omitting it leaves the quota check off.

### Parameter naming rule

A parameter name mapped in `ClaimParams` must only ever mean the authenticated caller, or the caller's own session context. Every query in that database must use that name with the same meaning. If a query uses a parameter to identify another person or object, rename that parameter before mapping the original name. Hydrogen enforces the mapping by parameter name and cannot tell what a query intends it to mean.

On `auth_query`, `auth_queries`, `alt_query`, and `alt_queries`, a required name that is absent is HTTP 400 with code `missing_auth_param`. A present mapped parameter that is not the claim integer is HTTP 403 with code `auth_param_mismatch`. A connection without `ClaimParams` is unchanged.

A mapped parameter is checked when the request contains it. It must be one JSON integer in the INTEGER group, and that integer must equal the claim. A negative integer is accepted when it equals the claim. Zero is not a valid claim for a parameter that is present. The wrong type, a null parameter, the same name in more than one type group, or a claim that is missing, null, zero, or not an integer, is the 403. A required name that the request does not contain at all is the 400, including when the claim itself is missing. An optional mapped name that is absent is left alone. A parameter that is not in `ClaimParams` is not checked. When one request both omits a required name and mismatches another mapped parameter, the response is the mismatch. The log is `LOG_LEVEL_ALERT` and names the query ref, the account, and the parameter. It does not include the supplied value or the claim value.

`auth_query` and `auth_queries` use the database in the token. `alt_query` and `alt_queries` take the database from the request. The claims were minted for the token's database. If the target is a different database and that target has `ClaimParams`, the response is HTTP 403 with code `auth_param_mismatch`. If the target has no `ClaimParams`, the call is unchanged.

`conduit/query`, `conduit/queries`, `conduit/cap_query`, and `conduit/webhook` are not checked.

Get Session Claims is QueryRef #184, [acuranzo_1534.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1534.lua). The query type is internal SQL. The column is `session_claims`. The bind is `:ACCOUNTID`. Hydrogen calls it only when `ClaimParams` is configured.

When `BlobCell` is set, blob HTTP and `H.blob` read that session key and store objects under `<root>/<cell>/`. An omitted `BlobCell` leaves the legacy layout. The cell write lease uses `Blobs.CellLockLeaseSeconds` (default 30 seconds) and `Blobs.CellLockWaitMs` (default 2000 ms), described in [blob_operator.md](/docs/H/api/blob/blob_operator.md). The routes and the quota response are in [Blob endpoints](/docs/H/api/blob/blob_endpoints.md). The folder layout is in [blob_operator.md](/docs/H/api/blob/blob_operator.md).

A script or MCP tool invoked with a Hydrogen JWT enforces the same integers on `H.query`, `H.altquery`, and `H.authquery`. Lua sets the handle error to `Missing required authenticated parameter: <name>` or `Authenticated parameter mismatch` and does not submit the query. That path does not use the HTTP codes above. The Orchestrator and webhook jobs are not checked on `H.query` or `H.altquery`.

### Ending sessions

A `session` claim is the object returned when the token was minted. These are the ways that object stops being accepted. Hydrogen has no admin endpoint that ends another account's sessions.

`POST /api/auth/logout` ends the presented JWT. It runs QueryRef #019, End JWT Session, as updated by [acuranzo_1411.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1411.lua). The statement sets `tokens.valid_until` to now and keeps the row for Login History. `POST /api/auth/oidc/end-session` ends the Hydrogen JWT the same way, and may also return an upstream logout URL. Later validation uses QueryRef #018. A row whose `valid_until` is already past is rejected as revoked.

`POST /api/auth/renew` mints a new JWT, stores it, and ends the presented one through QueryRef #019. When the database has `ClaimParams`, renewal runs Get Session Claims again. If that query fails, renewal fails and the presented token stays stored. A JWT minted from a personal access token carries `pat_id`. Renewal re-checks that token with QueryRef #180, Get Access Token Session. When the access token is no longer live, renewal returns 401 with `Access token is no longer valid`. The JWT that was already minted stays valid until it expires or one of the endings above removes it.

`POST /api/auth/tokens/revoke` revokes one personal access token so it cannot mint or renew a session. The body field `id` is that token's integer id. Revoking the access token does not remove JWT rows already stored for it.

To end every stored JWT for one account after that account's claims change, the application runs QueryRef #020, Delete Account JWTs, from its own SQL. The migration is [acuranzo_1111.lua](/elements/002-helium/acuranzo/migrations/acuranzo_1111.lua). The parameter is the integer `ACCOUNTID`. The statement deletes rows from `tokens` where `account_id` equals that value. QueryRef #020 does not revoke personal access tokens. Revoke those separately, or a still-live access token can mint a new session. If the application also exposes QueryRef #020 on Conduit, map `ACCOUNTID` to `user_id` so a caller can end only their own sessions. Ending a different account stays in the application's trusted SQL.

Amanapada's logout is a separate review. A separate membership lifecycle plan covers invitations, role changes, and a Cancelled status that frees the account. Each of those changes ends that account's JWT sessions by running QueryRef #020. That lifecycle is not part of Hydrogen. The design note is [Revocation](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md#4-revocation).

### Query timeouts

`queries.query_timeout` is milliseconds. Bootstrap converts a positive value to whole seconds, rounding up, and stores that on the query cache. Zero or a negative value stays 0, and the worker then uses its 30 second default. A stored value from 1 to 999 milliseconds logs one warning for that query when the cache loads. The warning and the conversion are described in [Database](/docs/H/core/subsystems/database/database.md).

## Using Environment Variables

Hydrogen supports using environment variables in your configuration file, providing flexibility and security for sensitive settings.

### Basic Syntax

Use the `${env.VARIABLE}` syntax to reference environment variables:

```json
{
    "ServerName": "${env.HYDROGEN_SERVER_NAME}",
    "WebServer": {
        "Port": "${env.HYDROGEN_PORT}"
    }
}
```

### Value Type Conversion and Logging

Environment variables and configuration values are processed with type conversion and consistent logging:

1. **Integer Values**:

   ```json
   {
       "StartupDelay": "${env.STARTUP_DELAY}",
       "Port": "${env.PORT}"
   }
   ```

   When environment variable is set:

   ```log
   ― StartupDelay: $STARTUP_DELAY: 5000
   ```

   When not set (using default):

   ```log
   ― StartupDelay: $STARTUP_DELAY: not set, using 5 *
   ```

2. **Boolean Values**:

   ```json
   {
       "Enabled": "${env.FEATURE_ENABLED}"
   }
   ```

   When environment variable is set:

   ```log
   ― Enabled: $FEATURE_ENABLED: true
   ```

   When not set (using default):

   ```log
   ― Enabled: $FEATURE_ENABLED: not set, using false *
   ```

3. **String Values**:

   ```json
   {
       "ServerName": "${env.SERVER_NAME}"
   }
   ```

   When environment variable is set:

   ```log
   ― ServerName: $SERVER_NAME: my-server
   ```

   When not set (using default):

   ```log
   ― ServerName: $SERVER_NAME: not set, using Philement/hydrogen *
   ```

4. **Sensitive Values**:

   ```json
   {
       "PayloadKey": "${env.PAYLOAD_KEY}"
   }
   ```

   Values are automatically truncated in logs:

   ```log
   ― PayloadKey: $PAYLOAD_KEY: LS0tL...
   ```

   When not set:

   ```log
   ― PayloadKey: $PAYLOAD_KEY: not set, using Missing Key *
   ```

### Logging Format

Configuration values are logged with clear source attribution:

1. **Direct JSON Values**:

   ```log
   ― Key: value                    (Config subsystem)
   ```

2. **Environment Variables**:

   ```log
   ― Key: $VAR: value             (Config-Env subsystem)
   ― Key: $VAR: not set, using default *  (Config-Env subsystem)
   ```

3. **Default Values**:

   ```log
   ― Key: value *                 (Config subsystem)
   ```

4. **Sensitive Values**:

   ```log
   ― Key: $VAR: LS0tL...          (Config-Env subsystem)
   ```

### Examples

#### Boolean Settings

```json
{
    "WebServer": {
        "Enabled": "${env.HYDROGEN_WEB_ENABLED}"
    }
}
```

Set `HYDROGEN_WEB_ENABLED=true` to enable the web server.

#### Numeric Settings

```json
{
    "WebServer": {
        "Port": "${env.HYDROGEN_PORT}"
    }
}
```

Set `HYDROGEN_PORT=8080` to change the port number.

#### Path Settings

```json
{
    "LogFile": "${env.HYDROGEN_LOG_PATH}"
}
```

Set `HYDROGEN_LOG_PATH=/var/log/hydrogen.log` to specify the log file location.

### Common Use Cases

1. **Development vs. Production**:

   ```bash
   # Development
   export HYDROGEN_PORT=8080
   export HYDROGEN_LOG_PATH="/tmp/hydrogen.log"
   
   # Production
   export HYDROGEN_PORT=5000
   export HYDROGEN_LOG_PATH="/var/log/hydrogen.log"
   ```

2. **Sensitive Information**:

   ```json
   {
     "Databases": {
       "Password": "${env.HYDROGEN_DB_PASSWORD}"
     }
   }
   ```

3. **Host-Specific Settings**:

   ```json
   {
     "ServerName": "${env.HOSTNAME}-hydrogen"
   }
   ```

### Fallback Behavior

If an environment variable is not found, Hydrogen uses the default value for that setting. This ensures your configuration remains robust even when some variables are undefined.

## Security Best Practices

1. **File Permissions**:
   - Restrict configuration file access to necessary users
   - Use appropriate file permissions (e.g., 600)
   - Keep sensitive settings in environment variables

2. **Environment Variables**:
   - Use environment variables for secrets
   - Consider using a secrets management system
   - Rotate sensitive values periodically

3. **Validation**:
   - Validate configuration files before deployment
   - Test with different environment configurations
   - Monitor for configuration-related errors

## Troubleshooting

1. **Configuration Not Loading**:
   - Check file permissions
   - Verify JSON syntax
   - Ensure environment variables are set

2. **Environment Variables Not Working**:
   - Check variable names and syntax
   - Verify variable values are properly set
   - Look for typos in ${env.VARIABLE} references

3. **Invalid Settings**:
   - Check the specific subsystem's configuration guide
   - Verify value types match expectations
   - Look for missing required settings

## Getting Help

If you encounter issues:

1. Check the relevant subsystem configuration guide
2. Enable debug logging for the affected component
3. Review the log files for error messages
4. Contact support with configuration and logs

Remember to remove sensitive information before sharing configurations.
