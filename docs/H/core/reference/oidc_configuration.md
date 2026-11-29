# OIDC and OIDC_RP Configuration

Hydrogen has two related but distinct JSON sections:

- **`OIDC`** — Hydrogen as an OpenID Connect *provider* (issuer).
  Defaults in `initialize_config_defaults_oidc()`; keys in
  `config_oidc.c`.
- **`OIDC_RP`** — Hydrogen as a *relying party* that talks to
  external IdPs and can mint Hydrogen JWTs. Defaults in
  `initialize_config_defaults_oidc_rp()` (disabled, no providers);
  keys in `config_oidc_rp.c`.

Enabling the wrong section is a common mistake.

## OIDC (provider)

Disabled by default (`OIDC.Enabled` false).

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `OIDC.Enabled` | boolean | `false` | |
| `OIDC.Issuer` | string | none | Provider issuer URL. |
| `OIDC.ClientId` | string | none | |
| `OIDC.ClientSecret` | string (sensitive) | none | `PROCESS_SENSITIVE`. |
| `OIDC.RedirectUri` | string | `http://localhost:8080/auth/callback` | |
| `OIDC.Database` | string | none | Name of a `Databases` connection to use for OIDC storage. |
| `OIDC.Port` | integer | `8080` | OIDC listen/port setting in this section; do not assume it replaces `WebServer.Port`. |
| `OIDC.AuthMethod` | string | `client_secret_basic` | |
| `OIDC.Scope` | string | `openid profile email` | |
| `OIDC.VerifySSL` | boolean | `true` | Note the spelling: `VerifySSL` (not `VerifySsl`). |
| `OIDC.Endpoints.Authorization` | string | none | |
| `OIDC.Endpoints.Token` | string | none | |
| `OIDC.Endpoints.UserInfo` | string | none | |
| `OIDC.Endpoints.JWKS` | string | none | |
| `OIDC.Endpoints.EndSession` | string | none | |
| `OIDC.Endpoints.Introspection` | string | none | |
| `OIDC.Endpoints.Revocation` | string | none | |
| `OIDC.Endpoints.Registration` | string | none | |
| `OIDC.Keys.SigningKey` | string (sensitive) | none | |
| `OIDC.Keys.EncryptionKey` | string (sensitive) | none | |
| `OIDC.Keys.JWKSUri` | string | none | |
| `OIDC.Keys.StoragePath` | string | `/var/lib/hydrogen/oidc` | Key material on disk. |
| `OIDC.Keys.EncryptionEnabled` | boolean | `false` | |
| `OIDC.Keys.RotationIntervalDays` | integer | `90` | |
| `OIDC.Tokens.AccessTokenLifetime` | integer (seconds) | `3600` | |
| `OIDC.Tokens.RefreshTokenLifetime` | integer (seconds) | `86400` | |
| `OIDC.Tokens.IdTokenLifetime` | integer (seconds) | `3600` | |
| `OIDC.Tokens.SigningAlg` | string | `RS256` | |
| `OIDC.Tokens.EncryptionAlg` | string | none | |

### Worked example (provider)

```json
{
  "OIDC": {
    "Enabled": true,
    "Issuer": "https://id.example.com",
    "RedirectUri": "https://app.example.com/auth/callback",
    "Database": "Acuranzo",
    "Port": 8080,
    "AuthMethod": "client_secret_basic",
    "Scope": "openid profile email",
    "VerifySSL": true,
    "Keys": {
      "StoragePath": "/var/lib/hydrogen/oidc",
      "EncryptionEnabled": false,
      "RotationIntervalDays": 90
    },
    "Tokens": {
      "AccessTokenLifetime": 3600,
      "RefreshTokenLifetime": 86400,
      "IdTokenLifetime": 3600,
      "SigningAlg": "RS256"
    }
  }
}
```

## OIDC_RP (relying party)

If the `OIDC_RP` object is missing, the loader returns success
and leaves the disabled defaults. `Enabled` defaults to false.
`Database` is optional (the name of a `Databases` connection).

`Providers` is an array. If it is longer than
`OIDC_RP_MAX_PROVIDERS`, the loader logs
`OIDC_RP: %zu providers configured, truncating to %d` at ALERT
and truncates.

Per-provider keys loaded by
`config_oidc_rp_provider_load_from_json()`:

| Key | Type | Notes |
| --- | --- | --- |
| `Name` | string | Internal id. |
| `Label` | string | Display label. |
| `Issuer` | string | External IdP issuer. |
| `ClientId` | string | |
| `ClientSecret` | string | Sensitive. |
| `RedirectUri` | string | |
| `SystemApiKey` | string | |
| `Scopes` | string | |
| `VerifySsl` | boolean | Spelling is `VerifySsl` here, not `VerifySSL`. |
| `AuthMethod` | string | |
| `BindHandoffToIp` | boolean | |
| `AllowedAlgorithms` | array of strings | (via the allowed-algorithm loader). |
| `AccountLinking` | object | Includes `Strategy`, `RequireEmailVerified`, `ProvisionDefaults`, `AllowedEmailDomains`. |
| `Roles` | object | Includes `Source`, `IdpRoleClaim`. |

### Worked example (relying party)

```json
{
  "OIDC_RP": {
    "Enabled": true,
    "Database": "Acuranzo",
    "Providers": [
      {
        "Name": "example",
        "Label": "Example IdP",
        "Issuer": "https://idp.example.com",
        "ClientId": "${env.OIDC_RP_CLIENT_ID}",
        "ClientSecret": "${env.OIDC_RP_CLIENT_SECRET}",
        "RedirectUri": "https://app.example.com/rp/callback",
        "Scopes": "openid profile email",
        "VerifySsl": true
      }
    ]
  }
}
```

`OIDC_RP_CLIENT_ID` / `OIDC_RP_CLIENT_SECRET` are illustrative
names for this example.

## Interactions

- **API.JWTSecret.** RP-minted Hydrogen JWTs must match what the
  API validates.
- **Databases.** `OIDC.Database` / `OIDC_RP.Database` are
  connection *names*, not engine types.
- **Security.** Keep `VerifySSL` / `VerifySsl` true unless you
  are on a controlled lab and know why you are turning them off.

## Pitfalls

- Confusing `OIDC` with `OIDC_RP`.
- `VerifySSL` vs `VerifySsl` spellings.
- Unwritable `OIDC.Keys.StoragePath`.
- Truncated provider lists (`OIDC_RP_MAX_PROVIDERS`).
- Default `RedirectUri` still on `http://localhost:8080/...` in
  a deployed provider config.

## Related documentation

- [API configuration](/docs/H/core/reference/api_configuration.md)
- [Security configuration](/docs/H/core/reference/security_configuration.md)
- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [SECRETS.md](/docs/H/SECRETS.md)
