# Security Configuration

Hydrogen does not have a single top-level `Security` JSON object
for all concerns. Security-sensitive behavior is spread across
`API`, `Server`, `OIDC`, `OIDC_RP`, `Terminal`, `WebServer`,
`Notify`/`MailRelay`, and `Databases`. This page is the map.

## Secrets and substitution

| Item | Where | Default / name | Notes |
| --- | --- | --- | --- |
| API JWT signing secret | `API.JWTSecret` | `${env.JWT_SECRET}` | `PROCESS_SENSITIVE`. Not `HYDROGEN_DEMO_JWT_KEY` unless you point the JSON at that name. |
| Payload decryption key | `Server.PayloadKey` | `${env.PAYLOAD_KEY}` (processed in defaults) | Needed to open `PAYLOAD:…` archives, including migrations. |
| Database password | `Databases.Connections[].Pass` | none | Required for enabled non-SQLite connections. |
| Terminal WebSocket key | `Terminal.Key` | `${env.WEBSOCKET_TERMINAL_KEY}` | `PROCESS_SENSITIVE`. |
| OIDC client secret | `OIDC.ClientSecret`, `OIDC_RP` provider `ClientSecret` | none | Sensitive. |
| Notify SMTP user/password | `Notify.SMTP.Username` / `Password` | none | Scaffold only; Mail Relay has its own credentials. |

Always reference secrets as `${env.NAME}`. Config dumps mask
sensitive fields (`****`, and MSSQL also masks `PWD=` in the
ODBC connect log).

## Network and HTTP surface

- `API.CORSOrigin` and `WebServer` / `Terminal` CORS default to
  `*`. Tighten them in production.
- `/api/system/health` is **unauthenticated liveness**. Do not
  treat it as an authorized status page. Use
  `/api/system/readiness` for readiness.
- Terminal is **enabled by default** and runs `ShellCommand`
  (default `/bin/zsh`). Disable `Terminal.Enabled` if you do not
  want a browser shell on the same process.
- Swagger defaults to enabled. Disable it when you do not want
  the API explorer exposed.

## Databases

- Prefer `Engine` plus least-privilege `User`/`Pass`.
- SQLite: the file path in `Database` is a filesystem
  permission problem as much as a config problem.
- TLS is generally *not* a first-class JSON key per engine;
  see the [per-engine guides](/docs/H/database/README.md).

## Worked example (secrets by name only)

```json
{
  "Server": {
    "PayloadKey": "${env.PAYLOAD_KEY}"
  },
  "API": {
    "Enabled": true,
    "JWTSecret": "${env.JWT_SECRET}",
    "CORSOrigin": "https://app.example.com"
  },
  "Terminal": {
    "Enabled": false
  },
  "Databases": {
    "Connections": [
      {
        "Name": "Acuranzo",
        "Enabled": true,
        "Engine": "${env.ACURANZO_DB_TYPE}",
        "Host": "${env.ACURANZO_DB_HOST}",
        "Port": "${env.ACURANZO_DB_PORT}",
        "Database": "${env.ACURANZO_DB_NAME}",
        "User": "${env.ACURANZO_DB_USER}",
        "Pass": "${env.ACURANZO_DB_PASS}"
      }
    ]
  }
}
```

## Pitfalls

- Two JWT names (`JWT_SECRET` vs `HYDROGEN_DEMO_JWT_KEY`).
- Leaving Terminal and Swagger enabled on a public bind.
- Logging a populated connection string (MSSQL already masks
  `PWD=`; do not add a second log).
- Enabling `OIDC` (provider) when you meant `OIDC_RP` (relying
  party), or the reverse.

## Related documentation

- [Security best practices](/docs/H/core/security_best_practices.md)
- [API configuration](/docs/H/core/reference/api_configuration.md)
- [OIDC configuration](/docs/H/core/reference/oidc_configuration.md)
- [Terminal configuration](/docs/H/core/reference/terminal_configuration.md)
- [SECRETS.md](/docs/H/SECRETS.md)
- [FAQ](/docs/H/core/reference/faq.md)
