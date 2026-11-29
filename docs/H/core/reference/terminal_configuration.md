# Terminal Configuration

The Terminal subsystem serves a browser-based shell over a
WebSocket, with static files from a payload or path. It is
**enabled by default**. If you do not want a shell on the Hydrogen
process, set `Terminal.Enabled` to false.

JSON keys use the `Terminal` section (`SR_TERMINAL` in
`config_terminal.c`).

## Keys

Defaults from `initialize_config_defaults_terminal()`.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Terminal.Enabled` | boolean | `true` | Disable in production if you do not need it. |
| `Terminal.WebPath` | string | `/terminal` | HTTP path for the UI. |
| `Terminal.ShellCommand` | string | `/bin/zsh` | Executed for each session. Change this if the host has no zsh. |
| `Terminal.MaxSessions` | integer | `4` | Concurrent PTY sessions. |
| `Terminal.IdleTimeoutSeconds` | integer | `300` | Idle sessions are closed after five minutes. |
| `Terminal.BufferSize` | integer | `1024` | PTY read buffer (bytes). Kept conservative for WebSocket frames. |
| `Terminal.WebRoot` | string | `PAYLOAD:/terminal` | Static UI source. `PAYLOAD:` is decrypted with `Server.PayloadKey`. |
| `Terminal.CORSOrigin` | string | `*` | CORS origin for the UI. Tighten in production. |
| `Terminal.IndexPage` | string | `terminal.html` | Index document under WebRoot. |
| `Terminal.Protocol` | string | `terminal` | WebSocket subprotocol name. |
| `Terminal.Key` | string (sensitive) | `${env.WEBSOCKET_TERMINAL_KEY}` | `PROCESS_SENSITIVE`. |

## Worked example

```json
{
  "Server": {
    "PayloadKey": "${env.PAYLOAD_KEY}"
  },
  "Terminal": {
    "Enabled": true,
    "WebPath": "/terminal",
    "ShellCommand": "/bin/zsh",
    "MaxSessions": 4,
    "IdleTimeoutSeconds": 300,
    "BufferSize": 1024,
    "WebRoot": "PAYLOAD:/terminal",
    "CORSOrigin": "https://admin.example.com",
    "IndexPage": "terminal.html",
    "Protocol": "terminal",
    "Key": "${env.WEBSOCKET_TERMINAL_KEY}"
  }
}
```

## Interactions

- **WebServer.** The UI is served by the HTTP daemon (default
  port 5000).
- **Server.PayloadKey.** Required to unpack `PAYLOAD:/terminal`.
- **Security.** A live shell with default CORS `*` is a serious
  exposure if the port is reachable. See
  [security_configuration.md](/docs/H/core/reference/security_configuration.md).
- **Logging.** Terminal activity is logged under its subsystem
  name; raise or lower it in `Logging.*.Subsystems`.

## Pitfalls

- Forgetting the default is enabled.
- `/bin/zsh` missing on a minimal host — sessions fail to start.
- Unset `WEBSOCKET_TERMINAL_KEY` when `Key` still references it.
- `MaxSessions` too high relative to `WebServer` thread and
  connection caps.

## Related documentation

- [Security configuration](/docs/H/core/reference/security_configuration.md)
- [Service](/docs/H/core/reference/service.md)
- [FAQ](/docs/H/core/reference/faq.md)
