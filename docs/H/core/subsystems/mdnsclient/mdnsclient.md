# mDNS Client

This document describes the mDNS **client** implemented in the Hydrogen server. It browses configured service types, resolves SRV/TXT/A/AAAA records, caches discovered services up to a configured cap, honors TTL-0 goodbye, runs optional TCP health checks, and exposes a registry other subsystems can query.

## Overview

The mDNS Client is a real browse/resolve worker (not a scaffold). It runs in its own thread, sends the first browse query immediately at startup, and maintains an in-memory cache of discovered services with endpoint ordering and dedup.

## Configuration

The mDNS Client is configured through the `mDNSClient` section of `hydrogen.json`:

```json
{
  "mDNSClient": {
    "Enabled": true,
    "EnableIPv6": true,
    "ScanIntervalMs": 5000,
    "MaxServices": 100,
    "RetryCount": 3,
    "ServiceTypes": [
      "_http._tcp",
      "_octoprint._tcp",
      "_hydrogen._tcp"
    ],
    "MonitoredServices": {
      "OwnServices": true,
      "PrinterServices": true,
      "CustomServices": ["_custom._tcp"]
    },
    "HealthCheck": {
      "Enabled": true,
      "IntervalMs": 30000,
      "TimeoutMs": 5000,
      "RetryCount": 3
    }
  }
}
```

For full configuration options, see the [mDNS Configuration Guide](/docs/H/core/reference/mdns_configuration.md).

Notes:

- `ScanIntervalMs`, `HealthCheck.IntervalMs`, and `HealthCheck.TimeoutMs` are **milliseconds**.
- `ServiceTypes` accepts either an array of strings or an array of objects `{Type, Required, AutoConnect}`.
- `MonitoredServices.LoadBalancers` is parsed and ignored (logged once) until a later plan defines a service type.

## Browse / Resolve Loop

On thread start and every `ScanIntervalMs`:

1. Send a PTR query for each configured service type (the first query goes out immediately, not after a full interval).
2. On PTR response: cache the instance and query SRV, then TXT, then A/AAAA for the host.
3. On SRV: store host + port. On TXT: store key/value pairs (e.g. `path=`).
4. On A/AAAA: collect endpoints under the hostname.

TXT is **optional** for readiness: once instance + SRV + at least one address are known, a short grace window (3 s) is given for TXT before proceeding with defaults.

## Cache

- Thread-safe; capped at `max_services`.
- Endpoint ordering is a total order: IPv4, then routable IPv6, then link-local IPv6; within a rank, tie-break by address bytes for a stable, testable sequence.
- Endpoints dedup by (name, family, address bytes).
- TTL-0 goodbye on a cached instance drops the entry and logs `MDNS_CLIENT GOODBYE`.
- On eviction (TTL expiry or max_services): logs `MDNS_CLIENT DROP`.

## Filters

- `OwnServices=false`: skip instances the local server claimed.
- `PrinterServices=true`: limit extra types to `_http._tcp`, `_octoprint._tcp`, `_hydrogen._tcp`, `_ipp._tcp`, `_printer._tcp` (configured ServiceTypes are always included).
- `CustomServices`: appended to the browse list.

## Health Check

If `HealthCheck.Enabled`, the client connects via TCP to each cached endpoint (host:port) with the configured `TimeoutMs` and `RetryCount`. It logs `MDNS_CLIENT HEALTH ok`/`fail` and marks the entry healthy/unhealthy. No HTTP GET; no HTTP health URLs.

## Registry Snapshot

Other code can read the cache without holding the lock:

```c
size_t n;
mdns_client_service_t *snap = mdns_client_snapshot(&n);
// ... read ...
mdns_client_snapshot_free(snap);
```

`mdns_client_count()` returns the current entry count. `mdns_client_lookup_by_type()` filters the snapshot to one service type.

## Event Callback

An in-process listener can be registered via the function pointer `mdns_client_on_change`. It fires on found / lost / health-change events. Default NULL (no callback).

## System Info and Lua

- `/api/system/info` includes the mDNS section: claimed instance/hostname, client cache count, and up to N instances (name, type, port, addrs, healthy).
- Lua `H.mdns.list([type])` returns a read-only table of the snapshot. Optional `type` filters by service type. Each entry has `name`, `type`, `port`, `healthy`, `addrs`.

## Log Contract

| Token | When |
|---|---|
| `MDNS_CLIENT QUERY <name>` | browse/resolve query sent |
| `MDNS_CLIENT FOUND <instance>` | new instance cached |
| `MDNS_CLIENT SRV <instance> <host> <port>` | port + target |
| `MDNS_CLIENT TXT <instance> [path=]` | at least one key |
| `MDNS_CLIENT ADDR <host> <addr>` | A or AAAA |
| `MDNS_CLIENT GOODBYE <instance>` | TTL-0 for a cached instance |
| `MDNS_CLIENT HEALTH ok\|fail <instance> <addr>:<port>` | TCP check result |
| `MDNS_CLIENT DROP <instance> [reason]` | evicted |

## References

- [mDNS Configuration Guide](/docs/H/core/reference/mdns_configuration.md)
- [mDNS Server](/docs/H/core/subsystems/mdnsserver/mdnsserver.md)
- [RFC 6762](https://datatracker.ietf.org/doc/html/rfc6762) — Multicast DNS
- [RFC 6763](https://datatracker.ietf.org/doc/html/rfc6763) — DNS-Based Service Discovery
