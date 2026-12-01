# NATS Subsystem

Hydrogen's NATS client is a plaintext backchannel between instances. v1 uses it to drop matching query-result cache rows, to tell WebSocket clients about allowlisted events, and to keep an in-memory picture of which instances are alive.

The finished plan is [NATS_PLAN_COMPLETE.md](/docs/H/plans/complete/NATS_PLAN_COMPLETE.md). HTTP shapes are in [nats_endpoints.md](/docs/H/api/nats/nats_endpoints.md). Lua signatures are in [lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md).

## Table of Contents

1. [What v1 does](#what-v1-does)
2. [How it fits in Hydrogen](#how-it-fits-in-hydrogen)
3. [Turning it on](#turning-it-on)
4. [Configuration](#configuration)
5. [Subjects and the envelope](#subjects-and-the-envelope)
6. [Cache invalidation](#cache-invalidation)
7. [WebSocket relay](#websocket-relay)
8. [Presence](#presence)
9. [Lua](#lua)
10. [Monitoring](#monitoring)
11. [Testing](#testing)
12. [Limits](#limits)

## What v1 does

One TCP connection speaks the NATS client protocol on port 4222. There is no TLS and no bundled client library. The client URL `nats://host:6222` is rejected. Port 6222 is the cluster route, not the client port.

The broker in the example config is `nats://nats.nats.svc.cluster.local:4222`. A local check uses `nats-server` 2.11.4 on `127.0.0.1`. Test 62 starts that binary itself. Do not point a test at the live cluster broker.

`CONNECT` sets `"echo":false`. `nats-server` 2.11.4 honors that field and ignores `no_echo`. This process does not receive its own `PUB` back. A message whose envelope `instance_id` matches this instance's `InstanceId` is still dropped on the way in.

## How it fits in Hydrogen

| Piece | Role |
| --- | --- |
| Config letter **V** | `NATS` object on `AppConfig` |
| Launch registration **22** | `SR_NATS`, after MCP. `MAX_SUBSYSTEMS` stays 24 |
| Landing | Before Print. Landing order is the table in `landing_readiness.c`, first entry first |
| Database | An enabled NATS subsystem registers a Database dependency. Invalidation looks up a QueryRef in that catalog |
| WebSocket | A WebSocket dependency is registered only when `WebSocketRelay.Enabled` is true |

Disabled or missing config starts cleanly and does not open a socket. Enabled config with `TlsEnabled` true, no servers, a bad URL, or a bad delay list is not ready. A valid URL that nobody answers is ready, and the link stays `degraded` until the handshake finishes.

Link names are `down`, `degraded`, and `up`. `state` on the status JSON is `down` only when `NATS.Enabled` is false. Enabled and not up is `degraded`.

## Turning it on

Set `NATS.Enabled` to true, point `Servers` at a client URL, and set `NATS_USERNAME` / `NATS_PASSWORD` when the broker has accounts. See [SECRETS.md](/docs/H/SECRETS.md). The example object ships with `Enabled` false.

The current-config dump prints `Password` as `*****` when it is set and `(not set)` when it is absent. The load log shows at most the first five characters of a secret. CONNECT JSON and message bodies are not logged.

## Configuration

The published object is in `examples/configs/hydrogen.json`. Code defaults, used when the section is absent, match that object except where noted.

| Field | Example | Meaning |
| --- | --- | --- |
| `Enabled` | `false` | Master switch. Default false |
| `Servers` | one `nats://` URL | Up to 8. `nats://host` uses port 4222. No userinfo and no path. Default is an empty list |
| `ClusterId` | `philement` | Prefix for every subject. No space, dot, `*`, or `>` |
| `InstanceId` | `""` | Copied into `source` and `instance_id`. An empty string stays empty. A missing section uses the hostname, or `hydrogen` if that lookup fails |
| `Group` | `""` | Label only in v1 |
| `Username` | `${env.NATS_USERNAME}` | Sent on CONNECT when set |
| `Password` | `${env.NATS_PASSWORD}` | Sent on CONNECT when set. Redacted in the config dump |
| `TlsEnabled` | `false` | `true` means the subsystem is not ready. v1 does not speak TLS |
| `TlsCaCert` | `""` | Stored. Unused while TLS is off |
| `ConnectionTimeoutSeconds` | `10` | TCP handshake budget |
| `Reconnect.MaxRetries` | `-1` | `-1` keeps trying |
| `Reconnect.Delays` | `30, 60, 120, 240, 480` | Seconds. One to eight positive values |
| `Reconnect.SteadyDelaySeconds` | `480` | Delay after the list is exhausted. Must be positive |
| `Subscriptions` | three rows below | Up to 16. Each `Subject` is a suffix |
| `WebSocketRelay.Enabled` | `false` | Push allowlisted events to WebSocket sessions |
| `WebSocketRelay.Events` | `["order.updated"]` | Up to 64 event names |
| `Presence.Enabled` | `false` | Heartbeats and the peer table |
| `Presence.HeartbeatIntervalSeconds` | `60` | Approximate beat period |
| `Presence.StaleAfterSeconds` | `0` | `0` means three heartbeat intervals |
| `Presence.ReportConnections` | `true` | Alive beats include the WebSocket connection count |
| `Test.FailNextPublishOnLaunch` | `false` | Test hook. The next publish fails once |
| `Test.MockConnection` | `false` | Test hook. Leave false for a real broker |

Subscription rows in the example:

| Subject suffix | Type | Queue group |
| --- | --- | --- |
| `cache.invalidate` | `cluster-wide` | |
| `instance.app_state` | `cluster-wide` | |
| `jobs.refresh-all` | `queue-group` | `philement-refresh` |

`Type` is `cluster-wide` or `queue-group`. A queue-group row needs a non-empty `QueueGroup`. That name is sent as the NATS queue group, without the `cluster.` prefix. A missing `Type` loads as `cluster-wide`.

## Subjects and the envelope

Config stores suffixes. The wire subject is `cluster.<ClusterId>.<suffix>`. With the example cluster id, `cache.invalidate` is `cluster.philement.cache.invalidate`.

A suffix must be non-empty, must not start with `cluster.`, and must not contain a character at or below space, `*`, or `>`.

Publishable envelopes use this field order:

| Field | Value |
| --- | --- |
| `event` | Caller event name, or `app_state` for presence |
| `subject` | Wire subject. Inbound dispatch requires this to match the MSG subject |
| `timestamp` | UTC `YYYY-MM-DDTHH:MM:SSZ` |
| `source` | `InstanceId`, or `""` |
| `instance_id` | Same as `source` |
| `data` | JSON object |

`cache.invalidate_by_ref` is published on the suffix `cache.invalidate`. The event name stays `cache.invalidate_by_ref`. Every other Lua event uses the event string as the suffix.

Handshake order is connect, INFO, CONNECT, the configured `SUB`s, then presence subscribe and announce, then link `up`. Counters:

| Counter | When it moves |
| --- | --- |
| `published` | One finished PUB write |
| `received` | One inbound MSG, including a message that is later dropped |
| `reconnects` | A session that reached link `up` and then dropped while the process is not shutting down |

`nats_start` resets the counters. Shutdown and a client reset do not.

## Cache invalidation

`H.nats.broadcast("cache.invalidate_by_ref", data)` and the sync twin are the product publish. `data` needs:

| Field | Type |
| --- | --- |
| `database` | non-empty string |
| `query_ref` | integer that fits in a C `int` |
| `reason` | string |

A valid body deletes every parameter variant of that SQL template in that database on this instance, then publishes those three fields. Peers that are subscribed to `cache.invalidate` delete the same rows. The next read misses and runs SQL. A bad shape publishes nothing and deletes nothing.

This does not clear the query-template catalog and it does not refresh tokens. The example WebSocket allowlist does not include `cache.invalidate_by_ref`. Adding that name relays the filtered body. The frame is not logged.

## WebSocket relay

An authenticated WebSocket client replaces its event list with:

```json
{"type":"nats_subscribe","events":["order.updated"]}
```

Names that are not on `WebSocketRelay.Events` are dropped. Duplicates are dropped. An empty array clears the list. The reply is `nats_subscribe_ok` with the kept `events`, or `nats_subscribe_error` with `error` set to `disabled`, `bad_events`, or `unavailable`. When the relay is disabled the error is `disabled` and sessions are not walked.

A delivered frame is:

```json
{"type":"nats_event","event":"order.updated","subject":"cluster.philement.order.updated","data":{}}
```

`data` is the envelope's data object. The NATS thread only enqueues. `lws_write` runs on the libwebsockets thread. Each session queue holds eight frames and drops the newest when it is full. Both the server allowlist and each client list cap at 64 names.

`cache.invalidate_by_ref` still evicts. Any other event, including one that is also relayed, does not.

## Presence

Nothing publishes `app_state` unless `Presence.Enabled` is true. The wire subject is `cluster.<ClusterId>.instance.app_state`. Sid 17 is used for that subscription when the configured list does not already include the suffix. Sid 17 sits outside the 16 configured slots.

Self states are `Starting`, `Alive`, `Stopping`, and `none`. Starting and Alive are queued at link up. SIGINT through the normal stop path publishes `Stopping`. The sender applies the same state locally before the PUB returns, so a dead socket still records `Stopping`.

An Alive body includes `websocket_connections` when `ReportConnections` is true. That number is `WebSocketServerContext.active_connections`. Starting and Stopping bodies carry `state` only.

The peer table holds 64 other instances. A `Stopping` message removes that peer. Copies report `Starting` or `Alive`. Peer ids are not logged.

`singleton` is true only when presence is enabled, the link is `up`, this instance has been `Alive` for one stale window, and no other peer is `Alive`. Otherwise it is false, including when presence is off.

`app_state` is reserved. Lua cannot publish that name. Inbound cache dispatch drops an `app_state` envelope. Do not put `app_state` on `WebSocketRelay.Events` and expect the presence path to relay it.

## Lua

Installed on `H.nats` after `H.mcp`:

```lua
ok, err = H.nats.broadcast(event, data)
ok, err = H.nats.broadcast_sync(event, data)
status = H.nats.status()
instances = H.nats.instances()
```

`broadcast` may queue while the link is down. `broadcast_sync` returns `nil, "link down"` without calling a publisher when the link is not `up`. Success is boolean `true` after the flush wrote the bytes. It is not a peer acknowledgement.

Failure order is `disabled`, then `bad event` (not a string, a rejected suffix, or `data` that is not a JSON object), then `reserved` for the exact name `app_state`, then `link down` on the sync path, then `publish failed`. A Lua array is not an object. An empty table is an object.

`cache.invalidate_by_ref` is the only event that evicts. Everything else is copied into `data` and published on a subject whose suffix is the event name.

`H.nats.status` returns `enabled`, `link`, `presence`, `singleton`, `peers`, `alive`, and `self`. It does not return message counters. `H.nats.instances` returns `singleton`, `self` (including `"none"`), and a 1-based `peers` array of `id`, `state`, and `websocket_connections`. Presence off still returns `self` and an empty `peers` array.

There is no `H.nats.subscribe`, no `H.nats.unsubscribe`, and no scripting handle kind for NATS. The NATS thread does not call Lua.

## Monitoring

JWT routes, Prometheus names, and `services.nats` are documented in [nats_endpoints.md](/docs/H/api/nats/nats_endpoints.md).

`GET /api/system/prometheus` does not require a JWT. Gauges have no labels:

- `hydrogen_nats_enabled`
- `hydrogen_nats_up`
- `hydrogen_nats_published_total`
- `hydrogen_nats_received_total`
- `hydrogen_nats_reconnects_total`
- `hydrogen_nats_peers`
- `hydrogen_nats_alive`

`hydrogen_nats_peers` counts other instances, not this process. A presence heartbeat increments the peer's `received` counter. With echo disabled it does not increment the sender's.

A public `GET /api/system/info` (no JWT) does not include `services`. A JWT on that route, and Lua `H.system.info`, include `services.nats` with `enabled`, `link`, `state`, `peers`, `alive`, `published`, `received`, and `reconnects`.

## Testing

Blackbox coverage is [test_62_nats.sh](/elements/001-hydrogen/hydrogen/tests/test_62_nats.sh), described in [test_62_nats.md](/docs/H/tests/test_62_nats.md). It starts a local broker on `127.0.0.1:5620` with the monitor on `5629`. Hydrogen uses ports `5621` through `5626` and a closed target on `5628`. The publisher is bash and `jq`. Assertions read Prometheus, not the JWT routes.

Unity tests live under `tests/unity/src/nats/` and cover the client without dialing. Sketch rows that publish `cache.invalidate_by_ref` through the C path stay on those unit tests.

## Limits

- One connection. No TLS. No JetStream. No request/reply helper.
- At most 8 servers, 8 delays, 16 subscriptions, 64 relay names, 64 peers.
- v1 stores nothing in the database. There is no Helium migration for NATS.
- No HTTP publish route.
- Subscribers (config letter W, launch 23) is a separate plan and is not part of this client.
