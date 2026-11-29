# API Configuration

The `API` section controls the HTTP JSON API that sits on the
web server (`WebServer.Port`, default 5000). It is enabled by
default. Clients call routes under `API.Prefix` (default `/api`)
and authenticate with a JWT whose secret is `API.JWTSecret`.

This is not the WebSocket, Terminal, Swagger, or Prometheus
surface, though those often share the same process and port.
Health and readiness live under `/api/system/`.

## Configuration keys

Defaults are from `initialize_config_defaults_api()` in
`config_defaults.c`. Keys are loaded in `config_api.c`.

| Key | Type | Default | Env substitution | Notes |
| --- | --- | --- | --- | --- |
| `API.Enabled` | boolean | `true` | — | When false, API routes are not served. |
| `API.Prefix` | string | `/api` | possible, if you put `${env.NAME}` in JSON | URL prefix. Do not omit the leading slash unless you intend to. |
| `API.JWTSecret` | string (sensitive, `PROCESS_SENSITIVE`) | `${env.JWT_SECRET}` | yes, by default | The default is a substitution of `JWT_SECRET`. [SECRETS.md](/docs/H/SECRETS.md) also documents `HYDROGEN_DEMO_JWT_KEY`; that is a *different name* and is used only if you point this key at it. |
| `API.CORSOrigin` | string | `*` | possible | CORS `Access-Control-Allow-Origin`. `*` allows all origins. Tighten this in production. |

## Worked example

```json
{
  "WebServer": {
    "Port": 5000,
    "EnableIPv4": true
  },
  "API": {
    "Enabled": true,
    "Prefix": "/api",
    "JWTSecret": "${env.JWT_SECRET}",
    "CORSOrigin": "https://app.example.com"
  }
}
```

## Interactions

- **WebServer.** The API is served by the HTTP daemon. Port,
  TLS (if any), thread pool, and bind addresses come from
  `WebServer`, not from `API`.
- **OIDC / OIDC_RP.** Provider and relying-party flows mint or
  validate tokens that API routes then accept. A mismatch between
  `API.JWTSecret` and the signer will look like random 401s.
- **Databases / Conduit.** Query routes use configured
  connections and QueryRef templates. Database failures appear as
  API errors but originate in the engine guides.
- **Prometheus / health.** `/api/system/prometheus` returns
  Prometheus *text*, not JSON. `/api/system/health` is
  unauthenticated liveness; `/api/system/readiness` is readiness.
- **Logging.** API handler logs use the `SR_API` subsystem.

## Pitfalls

- Setting only `HYDROGEN_DEMO_JWT_KEY` does not fill
  `API.JWTSecret`.
- Leaving `CORSOrigin` at `*` is convenient for local Terminal
  and Swagger; it is not a production policy.
- Changing `Prefix` without updating clients and reverse proxies
  breaks every route, including health if they were under `/api`.
- `/api/system/prometheus` returns Prometheus text
  (`Content-Type: text/plain; charset=utf-8`), not JSON.
- `/api/system/prometheus` returns Prometheus text
  (`Content-Type: text/plain; charset=utf-8`), not JSON.
- `/api/system/prometheus` returns Prometheus text
  (`Content-Type: text/plain; charset=utf-8`), not JSON.

## Related documentation

- [Security configuration](/docs/H/core/reference/security_configuration.md)
- [OIDC configuration](/docs/H/core/reference/oidc_configuration.md)
- [Monitoring](/docs/H/core/reference/monitoring.md)
- [FAQ](/docs/H/core/reference/faq.md) · [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
- [SECRETS.md](/docs/H/SECRETS.md)
