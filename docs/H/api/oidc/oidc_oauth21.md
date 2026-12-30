# OAuth 2.1 configuration

These keys were added for the OAuth 2.1 work. Every one is optional. A missing key keeps today's behaviour. Other deployments that omit the objects are unchanged.

The relying-party endpoints stay in [oidc_rp.md](/docs/H/api/auth/oidc_rp.md). MCP listen, discovery, and status stay in [mcp_endpoints.md](/docs/H/api/mcp/mcp_endpoints.md). The key tables below are the same inventory as [configuration.md](/docs/H/core/configuration.md).

## Database store

`OIDC_RP.StoreBackend` is `memory` or `database`. The default is `memory`, which keeps state and handoff records in the process. `database` requires `OIDC_RP.Database` and `OIDC_RP.StoreEncryptionKey`. Launch is No-Go without both. A weak `API.JWTSecret` while the backend is `database` logs an alert and still starts, unless `API.RequireStrongJWTSecret` is true.

The key is 32 bytes, as 64 hex characters or standard base64. It is redacted in dumps. QueryRefs are fixed: state insert, consume, and sweep are #192, #193, and #194. Handoff insert, consume, and sweep are #195, #196, and #197. A database error fails closed. There is no memory fallback.

## Post-login hook

`Providers[].PostLoginHook` runs after the account is resolved and before the Hydrogen JWT is minted. It is off when `QueryRef` is 0 and `Script` is empty, and the sign-in continues.

| Key | Type | Default | Validation | When unset or zero |
| --- | --- | --- | --- | --- |
| `QueryRef` | int | 0 | `>= 0`. Not together with `Script` | No query |
| `Script` | string | `""` | Lua `Group.Name`. Not together with `QueryRef` | No script |
| `RequireEmailVerified` | bool | true | Boolean | An unverified email skips the hook and the sign-in continues |
| `OnFailure` | string | `deny` | `deny` or `continue` | A hook failure denies the sign-in |
| `TimeoutSeconds` | int | 10 | 1..30 | A value outside that range denies the sign-in |

Setting both `QueryRef` and `Script` denies the sign-in. A negative `QueryRef` denies it. The web error is `oidc_error=post_login_failed`.

A query receives this parameter object:

```json
{
  "INTEGER": {
    "ACCOUNTID": 1,
    "EMAIL_VERIFIED": 1,
    "LINKED_NOW": 0,
    "PROVISIONED_NOW": 0
  },
  "STRING": {
    "PROVIDER": "",
    "ISS": "",
    "SUB": "",
    "EMAIL": "",
    "PREFERRED_USERNAME": "",
    "NAME": "",
    "GIVEN_NAME": "",
    "FAMILY_NAME": ""
  }
}
```

Empty claim strings are `""`. `EMAIL_VERIFIED`, `LINKED_NOW`, and `PROVISIONED_NOW` are 0 or 1. A row or a script result that sets `ok` to false or 0 is a failure. A missing `ok`, an empty body, or a JSON array of rows that do not set `ok` false is success. Invalid JSON is a failure.

A script receives the same facts as a JSON object, plus `account_id`, `provider`, `email_verified` as a boolean, `linked_now`, `provisioned_now`, and `_hydrogen` with `user_id`, `database`, and `hook` set to `post_login`. `H.idp.request` is separate and is documented in [lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md).

## IdP tokens

`Providers[].IdpTokens.Store` defaults to false. Database calls use `OIDC_RP.Database` and a 32-byte `EncryptionKey`. They do not require `StoreBackend` `database`. Launch is No-Go when `Store` is true and the database or the key is missing.

| Key | Type | Default | Validation |
| --- | --- | --- | --- |
| `Store` | bool | false | Off leaves no IdP token rows |
| `EncryptionKey` | string | unset | 32 bytes, hex or base64. A bad key fails load |
| `RefreshSkewSeconds` | int | 30 | 0..3600 |
| `RefreshLockSeconds` | int | 15 | 5..120 |

A refresh runs only after QueryRef #200 claims the row. The built-in refs are #198 upsert, #199 read, #200 claim, #201 commit, #202 rekey, #203 delete by JWT hash, #204 delete by account, #205 find by `sid`, and #206 sweep.

## Account proxy

`Providers[].AccountProxy.Enabled` defaults to false. Launch requires `IdpTokens.Store` and at least one `AllowedPaths` entry.

| Key | Type | Default | Validation |
| --- | --- | --- | --- |
| `Enabled` | bool | false | Off does not register a live proxy |
| `Path` | string | `/api/auth/oidc/account` | Starts with `/`, no `..`, no `://`, no whitespace. Required when enabled |
| `AllowedPaths` | array | empty | At most 16 objects. `Method` is `GET`, `POST`, `PUT`, or `DELETE`. `Path` uses the same path rule. `AllowQuery` defaults to false |
| `MaxResponseBytes` | int | 65536 | 1024..1048576 |
| `TimeoutSeconds` | int | 5 | 1..30 |

`H.idp.request` calls this allow-list. The Hydrogen JWT hash stays in C. The caller supplies the method and the path.

## Back-channel logout

`Providers[].BackchannelLogout.Enabled` defaults to false. The route answers only when enabled. Launch requires `OIDC_RP.Database`.

| Key | Type | Default | Validation |
| --- | --- | --- | --- |
| `Enabled` | bool | false | Off is a 404 on the path |
| `Path` | string | `/api/auth/oidc/backchannel-logout` | Starts with `/` when enabled. No `..` |
| `JtiTtlSeconds` | int | 3600 | 60..86400 |
| `MaxClockSkewSeconds` | int | 60 | 0..300 |

The request is `POST` form field `logout_token`. There is no Bearer token. Success is HTTP 200 with an empty body and `Cache-Control: no-store`. A bad token is HTTP 400 `{"error":"invalid_request"}`. A replayed `jti` uses `error_description` `replayed_jti`. A query failure is HTTP 503 `{"error":"temporarily_unavailable"}`.

The `jti` is stored as SHA-256 hex through QueryRef #207. QueryRef #208 deletes expired rows. The table is migration `acuranzo_1547.lua`. #207 is `acuranzo_1563.lua`. #208 is `acuranzo_1564.lua`.

## Normalized email and the provisioning brake

These keys sit on the provider. All default to off. Hydrogen does not ship the SQL. The application supplies the QueryRefs and the parameter names below.

Email normalization, used only when a lookup or claim ref is set: trim spaces, tabs, and newlines from both ends, lowercase, split on the last `@`, drop the local part from the first `+`, rewrite `googlemail.com` to `gmail.com`, and remove dots in the local part only for `gmail.com`. No `@`, an empty local part, or an empty domain is not an address. `andrew+x@example.com` becomes `andrew@example.com`. `a.b+c@gmail.com` and `a.b@googlemail.com` become `ab@gmail.com`. Dots stay on any other domain.

| Key | Type | Default | Validation | Behaviour |
| --- | --- | --- | --- | --- |
| `AccountLinking.NormalizedEmailLookupQueryRef` | int | 0 | `>= 0` | Above 0 replaces #082. `STRING EMAIL_KEY` is the normalized address. One row with `account_id` above 0 is a hit. Zero rows is a miss. Two or more rows is ambiguous. A query error is `link_failed` and does not fall through to #082. An address that does not normalize is a miss and does not call the query |
| `AccountLinking.EmailKeyClaimQueryRef` | int | 0 | `>= 0`. Requires `EmailKeyFinishQueryRef` when above 0 | `STRING EMAIL_KEY` and `STRING CLAIM_TOKEN`. Returns `account_id`, `claim_token`, and `inserted`. `inserted` is 1 only when this statement inserted the row. An address that does not normalize fails closed with `link_failed` and creates no account |
| `AccountLinking.EmailKeyFinishQueryRef` | int | 0 | `>= 0`. Required when the claim ref is above 0 | `STRING EMAIL_KEY`, `STRING CLAIM_TOKEN`, `INTEGER ACCOUNTID`. `ACCOUNTID` above 0 sets the account and clears the token. `ACCOUNTID` 0 deletes the placeholder held by this token |
| `AccountLinking.ProvisionContactQueryRef` | int | 0 | `>= 0` | After a new account is linked. `INTEGER ACCOUNTID` and `STRING EMAIL` are the original verified address, not the normalized key. Ref 0 skips the call. Failure after a successful link is `link_failed` |
| `ProvisioningLimit.MaxNewAccountsPerHour` | int | 0 | 0..1000000 | 0 does not call the counter. The counter runs only when a new account is about to be created |
| `ProvisioningLimit.CounterQueryRef` | int | 0 | `>= 0`. Required when the max is above 0 | `INTEGER WINDOW_SECONDS` is 3600. One row, column `new_accounts`. At or above the max, or a query error, is `signup_paused` |
| `ProvisioningLimit.RetryAfterSeconds` | int | 900 | 1..86400 | Sent on the paused response. A runtime value below 1 is sent as 900 |

Uppercase column names `ACCOUNT_ID`, `NEW_ACCOUNTS`, `INSERTED`, and `CLAIM_TOKEN` are accepted as well.

When the claim ref is set, the claim runs before the brake. A row whose `account_id` is already above 0 links that account and does not create another and does not call the counter. A placeholder held by another token waits 50, 100, 200, 400, then 800 milliseconds, and stops before the wait would pass 2 seconds, then reads the claim again with the same token. If the row is still a placeholder, the result is `link_failed`.

A won claim that then loses the brake, or whose create or finish fails, calls the finish query again with `ACCOUNTID` 0 so the placeholder is deleted. The web result for a create failure stays `no_account`. Finish or contact failure is `link_failed`. The brake response is `signup_paused`.

On the web, `signup_paused` and `link_failed` are `oidc_error` values. On MCP, `signup_paused` is HTTP 503 with `Retry-After` and `{"error":"signup_paused","reason":"try_again_later","retry_after":N}`, and no `WWW-Authenticate`. `link_failed` is HTTP 503 `{"error":"auth_backend_unavailable"}`. The log line when the counter is at the cap is `OIDC provisioning paused: new_accounts=%d limit=%d provider=%s`, at most once a minute. A counter error logs `OIDC provisioning counter failed provider=%s` every time and uses the same paused response.

`MCP.OidcProvisionOnFirstUse` still defaults to false, and `ProvisionDefaults.Enabled` still gates web provisioning. The brake is not consulted when first-use provisioning is off.

## API secret strength

`API.RequireStrongJWTSecret` is a bool and defaults to false. When true and `API.Enabled` is true, launch is No-Go unless `API.JWTSecret` is non-empty, does not contain `${`, is not the literal `default`, and is at least 32 bytes. The No-Go text is `API.JWTSecret is shorter than 32 bytes`. When the flag is false, a short secret still starts.
