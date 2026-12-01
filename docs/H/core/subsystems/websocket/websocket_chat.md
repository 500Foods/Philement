<!-- markdownlint-disable MD007 MD024 -->
# WebSocket Chat API

## Overview

The WebSocket chat API streams AI chat completions from external providers
(OpenAI, Anthropic, xAI/Grok, Ollama, Gradient AI) through Hydrogen's
libwebsockets event loop. The same wire shape is used for both **streaming
and non-streaming** chat — non-stream clients receive one `chat_chunk`
followed by a `chat_done`. For the REST equivalent, see
[`/docs/H/api/chat/auth_chat.md`](/docs/H/api/chat/auth_chat.md).

This document is for Hydrogen **Phase 9** — it replaces the stale
`type: "chat_request"` description that pre-dated the finale. The current
protocol uses `type: "chat"`, JWT in the per-message `payload.jwt` (or
connection query / `Authorization` header), the dual-wire adapter
(`/v1/chat/completions` for most providers, `/v1/responses` for
xAI/OpenAI), and Responses-API SSE event translation for xAI.

The plan that produced this protocol is
[`CHAT_FINALE.md`](/docs/H/plans/complete/CHAT_FINALE_COMPLETE.md) (Phases 0–8).

## Connection Details

### Endpoint

```text
ws://<host>:<WebSocketPort>
```

`WebSocketPort` is the configured `WebServer.Port + 1` for non-TLS or the
WSS listener when TLS is enabled (see [`websocket.md`](/docs/H/core/subsystems/websocket/websocket.md)).
The chat endpoint shares the same port as the status / terminal
protocols — dispatch is by `type` field inside the WebSocket frame, **not**
by URL path.

There is **no `/wschat/stream` URL.** All chat messages arrive as
`{"type": "chat", ...}` frames on the existing WebSocket port.

### Authentication

The WebSocket session must be established with a chat-allowed token: the
JWT must carry `aud = "hydrogen-chat"` **and** a `roles` claim that
includes the `chat` role (see
[`auth_jwt_helper.c`](/elements/001-hydrogen/hydrogen/src/api/conduit/helpers/auth_jwt_helper.c):
`check_chat_jwt_claims`). The validator rejects a Hydrogen JWT minted for
any other audience, including the MCP-Resource audience used by the hosted
MCP connector in [`CHAT_FINALE.md`](/docs/H/plans/complete/CHAT_FINALE_COMPLETE.md) Phase 8.

Three ways to present the JWT:

1. **WebSocket connect query string** (one-shot, kept on `session->chat_database`):

   ```text
   ws://host:port/?jwt=<token>
   ```

2. **`Authorization: Bearer <token>` header** at connect time.
3. **Per-message `payload.jwt`** on the first chat frame of a session.
   The session binds `chat_database` and `chat_claims` from the first
   valid token; subsequent chat frames on the same session reuse them and
   do not need to repeat the JWT. This is the path used by clients that
   prefer to negotiate chat auth after the socket opens.

Tokens without `aud=hydrogen-chat` / `role=chat` receive a `chat_error`
response and the frame is rejected. The full account JWT (1h, full
`roles`) is fine; the MCP-Resource minted JWT is rejected on purpose so
chat scoping is real.

## Message Flow

```diagram
Client -> WebSocket Frame (type:"chat")
       -> parse_and_handle_message (websocket_server_message.c)
       -> handle_chat_message (websocket_server_chat.c)
       -> auth_chat_parse_request     (params + payload.jwt validation)
       -> chat_resolve_request_params (req_builder.c; merges client + engine defaults)
       -> chat_request_build          (dispatch by engine->use_responses_api)
            ├─ chat_request_build_openai    (Ollama, Groq, OpenRouter, ...)
            ├─ chat_request_build_responses (xAI / OpenAI when use_responses_api=true)
            └─ chat_request_build_anthropic (Anthropic)
       -> chat_proxy_multi_stream_start (libcurl multi, SSE drained by worker)
       -> Stream Chunk Queue
       -> LWS Writable Callback
       -> chat_chunk / chat_done / chat_error frames
       -> Client
```

## Request Format

### Frame envelope

Every chat message is a single JSON frame:

```json
{
  "type": "chat",
  "id": "req-abc-123",
  "payload": {
    "engine": "ChatGPT 4o",
    "messages": [
      { "role": "system", "content": "You are a helpful assistant." },
      { "role": "user",   "content": "What is the capital of France?" }
    ],
    "temperature": 0.7,
    "max_tokens": 500,
    "stream": true,
    "reasoning": "low",
    "context_hashes": ["<hash>", "<hash>"],
    "jwt": "<jwt with aud=hydrogen-chat>"
  }
}
```

Field reference:

| Field | Required | Notes |
| --- | --- | --- |
| `type` | yes | Must be `"chat"`. |
| `id` | no | Echoed in `chat_chunk` / `chat_done` / `chat_error` so the client can correlate. |
| `payload.engine` | yes | Human-readable engine name from the ChatEngineCache (`H.llm.list` shape). Server resolves to provider + model + endpoint via `chat_engine_cache_lookup_by_name`. |
| `payload.messages` | yes | Array of `{role, content}`. `content` may be a string or an array of multimodal parts. |
| `payload.temperature` | no | Float. Omitted / `< 0` falls back to engine default. No hardcoded `1.0`. |
| `payload.max_tokens` | no | Int. Mapped to `max_tokens` (Chat Completions / Anthropic) or `max_output_tokens` (Responses). |
| `payload.stream` | no | Default `true`. `false` collapses to a single `chat_chunk` followed by `chat_done`. |
| `payload.reasoning` | no | String effort label (`"low"`, `"medium"`, `"high"`, or vendor-specific). Passed through; ignored by providers that don't accept it. |
| `payload.context_hashes` | no | Array of `media:<hash>` references resolved via `chat_storage_resolve_media_in_content` before the provider sees them. Per-hash hit/miss stats are returned on `chat_done`. |
| `payload.media` | no | Media upload reference (not used in the chat frame directly; use the dedicated `media_upload` frame). |
| `payload.jwt` | yes on first message | Required only until `session->chat_database` is bound. Ignored after that. |

### What the server does with the body

`auth_chat_parse_request` (shared with REST `auth_chat`) extracts the
fields above. `chat_resolve_request_params` (in
[`req_builder.c`](/elements/001-hydrogen/hydrogen/src/api/wschat/helpers/req_builder.c))
merges them with engine defaults. The builder dispatch then writes the
provider-specific body:

- `/v1/chat/completions` (OpenAI / Ollama / Groq / OpenRouter / Gradient AI): `chat_request_build_openai`
- `/v1/responses` (xAI Grok, OpenAI when `engine->use_responses_api = true`): `chat_request_build_responses` — emits `input` instead of `messages`, `max_output_tokens` instead of `max_tokens`, `temperature`, and (when hosted MCP is enabled on the engine) `tools: [{type: "mcp", server_url, server_label, authorization, allowed_tools}]`. **Client JSON never carries `tools`.** MCP is injected at the provider-body layer only.
- `/v1/messages` (Anthropic): `chat_request_build_anthropic`.

`additional_params` is merged into all three builders (Anthropic / Ollama /
Responses were extended in Phase 1; OpenAI was already supported). Overlay
merges last — explicit fields set the base, overlay can override.

### Media: hash resolution parity with REST

If `context_hashes` are present, `convert_json_messages_to_chat_messages_with_media`
(`websocket_server_chat.c:128`) walks `messages[].content` and resolves
`media:<hash>` references via `chat_storage_resolve_media_in_content`
**before** the provider sees the body. This matches REST `auth_chat`
behaviour (it was a parity gap until Phase 4).

## Response Format

### `chat_chunk` (streaming text delta)

```json
{
  "type": "chat_chunk",
  "id": "req-abc-123",
  "chunk": {
    "content": "The capital of France",
    "reasoning_content": "thinking about geography...",   // Responses API reasoning items only
    "extra_fields": { "reasoning_item_added": true },     // when a typed reasoning item arrived
    "index": 0,
    "finish_reason": null
  }
}
```

For Responses API providers (xAI / OpenAI), the SSE parser translates
typed events into the internal chunk schema:

| Provider SSE event | Internal chunk field |
| --- | --- |
| `response.output_text.delta` | `chunk.content` |
| `response.reasoning_summary_text.delta` | `chunk.reasoning_content` |
| `response.output_item.added` (type `reasoning`) | `chunk.extra_fields.reasoning_item_added = true` |
| `response.completed` | sets `is_done`, stores full response in `extra_fields` |

For Chat Completions providers, `delta.content` maps to `chunk.content`
and `delta.reasoning_content` (where supported) to `chunk.reasoning_content`.

### `chat_done` (terminal success)

```json
{
  "type": "chat_done",
  "id": "req-abc-123",
  "result": {
    "content": "The capital of France is Paris.",
    "model": "gpt-4o",
    "finish_reason": "stop",
    "response_time_ms": 850,
    "tokens": { "prompt": 25, "completion": 10, "total": 35 }
  },
  "context_hashing": {
    "hashes_used": 2,
    "hashes_missed": 0,
    "bandwidth_saved_bytes": 412,
    "bandwidth_saved_percent": 38.4
  },
  "raw_provider_response": { /* provider body after [DONE] */ }
}
```

`context_hashing` is present only when the request supplied
`context_hashes`. It is computed by `auth_chat_collect_segment_stats`
and attached on every `chat_done` (streaming or not) to match REST
non-stream `auth_chat` behaviour (Phase 4).

### `chat_error`

```json
{
  "type": "chat_error",
  "id": "req-abc-123",
  "error": "JWT not authorized for chat"
}
```

When the error comes from the per-sub rate limiter (Phase 10b), the
payload also includes an `error_code` matching the REST 429 envelope:
`4291` for request cap exceeded, `4292` for token budget exceeded.
Pre-Phase-10b `chat_error` payloads omit `error_code` entirely.

Returned by `send_chat_error`. Common causes:

| Cause | Why |
| --- | --- |
| `Missing or invalid payload` | `payload` field missing or not an object |
| `JWT required for chat authentication` | first frame had no JWT and session was unauthenticated |
| `Invalid JWT` | signature, expiry, or parse failure |
| `JWT missing database claim` | claim set without `database` |
| `JWT not authorized for chat` | `check_chat_jwt_claims` rejected `aud` or `role` |
| `Engine '<name>' not found` | `chat_engine_cache_lookup_by_name` miss |
| `engine_key not yet loaded` | `chat_engine_cache_get_engine_key` returned NULL |
| `database_queue not available` | no Database subsystem / not ready |
| `context_hashing storage failure cid=<uuid>` | per Phase 5 silent-storage logging |
| `Request rate limit exceeded` (error_code 4291) | Per-sub request cap exceeded. Phase 10b. |
| `Token budget exceeded` (error_code 4292) | Per-sub token budget exceeded. Phase 10b. |
| Upstream 4xx/5xx | propagated from provider body |

### Aborts

If the client closes the socket mid-stream, `chat_proxy_multi_stream_stop`
frees the CURL easy handle, line buffers, post-done buffer, and the
`CurlStreamContext` inline. Pre-Phase 4 this leaked on every disconnect
because `curl_multi_remove_handle` short-circuited the normal
`CURLMSG_DONE` cleanup path; that is fixed.

## Supported AI Providers

| Provider | Wire format | Routing condition | Notes |
| --- | --- | --- | --- |
| xAI (Grok, model `grok-4.6`) | `/v1/responses` | `engine->use_responses_api = true` | Hosted MCP (`type:mcp`) injection supported when engine also has the MCP Resource configured. Default per Phase 0 lock. |
| OpenAI | `/v1/responses` when flag set, else `/v1/chat/completions` | `use_responses_api` runtime flag | Same flag pattern as xAI. |
| Anthropic | `/v1/messages` | always | Temperature emitted (Phase 1). |
| Ollama | `/v1/chat/completions` | always | Native or OpenAI-compatible. |
| Groq / OpenRouter / Gradient AI | `/v1/chat/completions` | always | OpenAI-compatible. |

Wire formats: Chat Completions is the portability floor; Responses API is
the agentic successor (hosted MCP, typed reasoning, server-side state).
Anthropic uses Messages.

## Architecture

### Component Structure

```directory
src/api/wschat/
├── helpers/
│   ├── proxy_multi.c       # Multi-stream manager (curl_multi + LWS)
│   ├── proxy_multi.h
│   ├── proxy.c             # Single-request proxy (libcurl)
│   ├── proxy.h
│   ├── req_builder.c       # chat_request_build_* (openai, ollama, anthropic, responses)
│   ├── req_builder.h
│   ├── resp_parser.c       # SSE parser; Chat Completions + Responses typed events
│   ├── resp_parser.h
│   ├── engine_cache.c      # ChatEngineCache (CEC) per database
│   ├── engine_cache.h
│   ├── auth_jwt_helper.c   # validate_chat_jwt_claims (REST) + check_chat_jwt_claims (WS)
│   ├── auth_jwt_helper.h
│   ├── context_hashing.c   # hash + bandwidth-savings stats
│   ├── context_hashing.h
│   ├── storage.c           # media:<hash> resolve + segment storage
│   ├── storage.h
│   └── ...
├── auth_chat/              # POST /api/conduit/auth_chat (REST)
│   ├── auth_chat.c
│   ├── auth_chat.h
│   ├── auth_chat_sse.c     # MHD incremental SSE for stream:true
│   └── auth_chat_sse.h
└── auth_chats/             # POST /api/conduit/auth_chats (REST, multi-engine)
    ├── auth_chats.c
    └── auth_chats.h
```

WebSocket chat itself lives in
[`src/websocket/`](/elements/001-hydrogen/hydrogen/src/websocket/):

```directory
websocket_server_chat.c            # handle_chat_message
websocket_server_chat_internal.h   # MultiStreamManager, MultiStreamContext
websocket_server_chat_send.c       # send_chat_error / write helpers
websocket_server_message.c         # parse_and_handle_message (type dispatch)
```

### Multi-Stream Manager

Streaming uses libcurl's multi interface integrated with the LWS event loop:

- **Chunk Queue**: thread-safe queue, `MultiStreamContext->chunk_queue`.
- **Worker Thread**: drives `curl_multi_perform` / `curl_multi_poll`.
- **LWS Writable Callback**: flushes queued chunks to the WebSocket.
- **`lws_cancel_service`**: immediate processing when chunks arrive.
- **Backpressure**: maximum 4096 chunks per queue before dropping.
- **Timeouts**: `chat_proxy_get_streaming_config()` reads
  `CURLOPT_CONNECTTIMEOUT` / `CURLOPT_TIMEOUT` from
  `ChatProxyConfig`. `CURLOPT_LOW_SPEED_LIMIT=100` /
  `CURLOPT_LOW_SPEED_TIME=30` stall detection is set so a trickling
  provider cannot occupy a stream slot for the full timeout.
- **Post-[DONE]**: providers may emit metadata after the SSE stream ends;
  it is captured in `post_done_buffer` and returned on `chat_done` as
  `raw_provider_response`.

### Hosted MCP Connector (xAI / OpenAI)

When the engine has `use_responses_api = true` and the MCP Resource is
configured (not loopback / not RFC1918 — enforced by
`mcp_mcp_resource_url_is_reachable`), `chat_request_build_responses`
appends a single `tools: [{type: "mcp", server_url, server_label,
authorization: "Bearer <jwt>", allowed_tools: ["System.Info"]}]` entry to
the provider body. The JWT is a **minted** `aud = <MCP.Resource>` token
from `mcp_mint_resource_token` (15-minute default TTL), **not** the chat
JWT. Hydrogen carries a Phase 0 correlation UUID (`cid`) through chat →
mint → MCP logs so a missing MCP call is distinguishable from a silent
storage failure.

Hosted MCP injection is gated on `use_responses_api` so Chat Completions
mock engines (Test 59, local development) are unaffected.

### Local MCP (Hydrogen as MCP client)

For any provider endpoint, the per-engine `local_mcp` config block lets
Hydrogen connect to **external** MCP servers and convert their tools to
function-calling definitions:

```json
"local_mcp": {
  "enabled": true,
  "servers": [{
    "url": "https://mcp.example.com/mcp",
    "authorization": "Bearer ...",
    "allowed_tools": ["System.Info"]
  }]
}
```

Empty `allowed_tools` skips that server (fail-closed; never "all tools").
Non-stream completes the tool loop inline (`chat_local_mcp_complete_request`,
max 3 rounds). Streaming accumulates `delta.tool_calls`, suppresses
`chat_done`, and re-issues via `chat_proxy_multi_restart_easy`. Default
off.

## Wire Format Selection

```text
engine->use_responses_api?
  ├─ true  → /v1/responses    (xAI / OpenAI; hosted MCP injection available)
  └─ false → /v1/chat/completions
              └─ engine->provider == "anthropic" → /v1/messages (Anthropic)
              └─ else                            → /v1/chat/completions
```

Responses API is the only path that supports `type:mcp` hosted MCP.
Chat Completions returns 422 from xAI for `type:mcp` (Phase 0 spike
confirmed), so do not enable hosted MCP on a Chat Completions engine.

## Testing

- **Test 59** — REST + WS coverage (knobs, JWT policy, SSE streaming, media
  resolution, context_hashes stats). After Phase 4 the WS section
  exercises `media:` resolution parity and `context_hashing` stats on
  `chat_done`.
- **`mcp_probe.sh`** — not used directly by chat; lives in
  [`extras/mcp_probe.sh`](/elements/001-hydrogen/hydrogen/extras/mcp_probe.sh).
- **Unity** — `req_builder_test_temperature.c`, `resp_parser_test_responses.c`,
  `auth_jwt_helper_test.c`, `websocket_server_chat_test_convert_messages.c`,
  `chat_rate_limit_test.c` (per-sub request + token bucket, envelope
  shape, fail-open paths).

## Related Documentation

- [`CHAT_FINALE.md`](/docs/H/plans/complete/CHAT_FINALE_COMPLETE.md) — the plan that produced this protocol.
- [`/docs/H/api/chat/auth_chat.md`](/docs/H/api/chat/auth_chat.md) — REST single-chat (non-stream + SSE stream).
- [`/docs/H/api/chat/auth_chats.md`](/docs/H/api/chat/auth_chats.md) — REST multi-engine broadcast.
- [`/docs/H/core/subsystems/websocket/websocket.md`](/docs/H/core/subsystems/websocket/websocket.md) — WebSocket subsystem overview, status / terminal frames.
- [`/docs/H/core/subsystems/mcp/mcp.md`](/docs/H/core/subsystems/mcp/mcp.md) — MCP server, including the public Resource that Grok calls via hosted MCP.
- [`/docs/H/core/CHAT_SYSTEM.md`](/docs/H/core/CHAT_SYSTEM.md) — high-level chat architecture (now stale on endpoint paths; this doc replaces its WS section).