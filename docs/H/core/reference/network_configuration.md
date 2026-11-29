# Network Configuration

The `Network` section describes interface inventory, port
allocation bounds, reserved ports, and which interfaces Hydrogen
may use. It is not the place to set the HTTP listen port — that
is `WebServer.Port` (default 5000).

## Keys

Defaults from `initialize_config_defaults_network()`; keys from
`config_network.c`.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Network.Interfaces.MaxInterfaces` | size/integer | `16` | Upper bound on tracked interfaces. |
| `Network.Interfaces.MaxIPsPerInterface` | size/integer | `32` | |
| `Network.Interfaces.MaxInterfaceNameLength` | size/integer | `32` | |
| `Network.Interfaces.MaxIPAddressLength` | size/integer | `50` | Enough for IPv6 text plus margin. |
| `Network.PortAllocation.StartPort` | integer | `1024` | Inclusive lower bound for allocated ports. Privileged ports are below this by default. |
| `Network.PortAllocation.EndPort` | integer | `65535` | Inclusive upper bound. |
| `Network.PortAllocation.ReservedPorts` | array of integers | empty (`reserved_ports_count` 0) | Ports Hydrogen must not allocate. |
| `Network.Available` | object (interface name -> boolean) | `{ "all": true }` | Keys are interface names; values are booleans. The default includes `"all": true`. The loader ignores non-boolean values. `"all"` is not logged as a per-interface line. |

## Worked example

```json
{
  "Network": {
    "Interfaces": {
      "MaxInterfaces": 16,
      "MaxIPsPerInterface": 32,
      "MaxInterfaceNameLength": 32,
      "MaxIPAddressLength": 50
    },
    "PortAllocation": {
      "StartPort": 1024,
      "EndPort": 65535,
      "ReservedPorts": [22, 5432, 3306]
    },
    "Available": {
      "all": true
    }
  },
  "WebServer": {
    "Port": 5000,
    "EnableIPv4": true,
    "EnableIPv6": false
  }
}
```

## Interactions

- **WebServer / WebSocket / Terminal / mDNS.** Listen ports are
  configured on those sections. `Network.PortAllocation` is the
  allocator’s range and reserved list, not the HTTP port itself.
- **Databases.** Database `Host`/`Port` are connection targets,
  not ports Hydrogen binds. Launch may ping a non-SQLite host
  (`Host (…) ping time` / `ping not measurable`).
- **Service.** `Server` identification and `StartupDelay` are
  separate. See [service.md](/docs/H/core/reference/service.md).

## Pitfalls

- Putting `WebServer.Port` under `Network` has no effect.
- Reserving a port does not stop you from *explicitly* configuring
  a subsystem to listen on it; it only affects allocation.
- `MaxInterfaceNameLength` that is shorter than the host’s
  interface names can truncate or reject names.

## Related documentation

- [Service](/docs/H/core/reference/service.md)
- [Monitoring](/docs/H/core/reference/monitoring.md)
- [Troubleshooting](/docs/H/core/reference/troubleshooting.md)
