# Service and Server Configuration

“Service” here means the Hydrogen process itself: identity,
payload key, log file, startup delay, and the HTTP daemon that
almost every other subsystem hangs off. There is no separate
`Service` JSON object. Keys live under `Server` and `WebServer`.

## Server keys

Defaults from `initialize_config_defaults_server()`; loaded in
`config_server.c`.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Server.ServerName` | string | `Philement/hydrogen` | Shown in logs and some status output. |
| `Server.ExecFile` | string | set from the running executable path | `PROCESS_STRING_DIRECT`. |
| `Server.ConfigFile` | string | set from the loaded config path | `PROCESS_STRING_DIRECT`. |
| `Server.LogFile` | string | `/var/log/hydrogen/hydrogen.log` | File-logging destination path. |
| `Server.PayloadKey` | string (sensitive) | `${env.PAYLOAD_KEY}` (processed in defaults) | Decrypts `PAYLOAD:…` archives (migrations, Terminal UI, and others). |
| `Server.StartupDelay` | integer (seconds) | `5` | Delay during startup. |

## WebServer keys

Defaults from `initialize_config_defaults_webserver()`; loaded in
`config_webserver.c`.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `WebServer.EnableIPv4` | boolean | `true` | |
| `WebServer.EnableIPv6` | boolean | `false` | |
| `WebServer.Port` | integer | `5000` | HTTP listen port. This is not `Network.PortAllocation`. |
| `WebServer.WebRoot` | string | `/tmp/hydrogen` | Static files. |
| `WebServer.SpaFallback` | boolean | `false` | |
| `WebServer.UploadPath` | string | `/upload` | URL path for uploads. |
| `WebServer.UploadDir` | string | `/tmp/hydrogen` | Filesystem directory for uploads. |
| `WebServer.MaxUploadSize` | size | `104857600` (100 MB) | |
| `WebServer.ChaChaServer` | string | none in the defaults function (unset unless JSON provides it) | |
| `WebServer.ChaChaSiteID` | string | none in the defaults function | |
| `WebServer.ChaChaSecret` | string | none in the defaults function | Treat as secret; it is loaded with `PROCESS_STRING` (not confirmed as `PROCESS_SENSITIVE` in this pass). |
| `WebServer.CORSOrigin` | string | `*` | |
| `WebServer.ThreadPoolSize` | integer | `20` | |
| `WebServer.MaxConnections` | integer | `200` | |
| `WebServer.MaxConnectionsPerIP` | integer | `100` | |
| `WebServer.ConnectionTimeout` | integer | `60` | Seconds. |

## Connection limits behind a reverse proxy

`WebServer.MaxConnectionsPerIP` and `MCP.MaxConnectionsPerIP` count the direct TCP peer. libmicrohttpd does not use X-Forwarded-For or another forwarded header for this limit. Behind a reverse proxy such as Traefik, all clients coming through the same proxy address share one allowance. When either listener is behind a reverse proxy, set that listener's MaxConnectionsPerIP to **1000 or more**. Also set its MaxConnections high enough for the expected total, because the lower of the two limits is reached first. Enforce limits for individual clients at the proxy. `MCP.LimiterSlots`, `MCP.ConnectionRatePerMinute`, and `MCP.ConnectionMaxInFlight` are separate application limits keyed by authenticated caller.

## Worked example

```json
{
  "Server": {
    "ServerName": "Philement/hydrogen",
    "LogFile": "/var/log/hydrogen/hydrogen.log",
    "PayloadKey": "${env.PAYLOAD_KEY}",
    "StartupDelay": 5
  },
  "WebServer": {
    "EnableIPv4": true,
    "EnableIPv6": false,
    "Port": 5000,
    "WebRoot": "/tmp/hydrogen",
    "SpaFallback": false,
    "UploadPath": "/upload",
    "UploadDir": "/tmp/hydrogen",
    "MaxUploadSize": 104857600,
    "CORSOrigin": "https://app.example.com",
    "ThreadPoolSize": 20,
    "MaxConnections": 200,
    "MaxConnectionsPerIP": 100,
    "ConnectionTimeout": 60
  }
}
```

## Interactions

- **API, Terminal, Swagger, Prometheus, health.** All served from
  this daemon unless disabled on their own sections.
- **Logging.** `Server.LogFile` is the file destination.
- **Network.** Interface and port-*allocation* bounds are
  separate; see [network_configuration.md](/docs/H/core/reference/network_configuration.md).
- **Launch registry.** Subsystems register and print Go/No-Go
  during this startup path.

## Pitfalls

- Setting a listen port under `Network` instead of
  `WebServer.Port`.
- Leaving `WebRoot` and `UploadDir` on `/tmp/hydrogen` in
  production.
- Unset `PAYLOAD_KEY` when anything uses `PAYLOAD:…`.
- IPv6 left off (`EnableIPv6` false) when you expected an
  AAAA bind.

## Related documentation

- [API configuration](/docs/H/core/reference/api_configuration.md)
- [Network configuration](/docs/H/core/reference/network_configuration.md)
- [Logging configuration](/docs/H/core/reference/logging_configuration.md)
- [Launch registry](/docs/H/core/reference/launch/registry_subsystem.md)
- [Monitoring](/docs/H/core/reference/monitoring.md)
