# Chat System

## Overview

The Chat System provides AI chat completions through both REST and WebSocket interfaces. It supports multiple AI providers (OpenAI, Anthropic, xAI, Ollama, Gradient AI) with streaming responses via WebSocket.

## Architecture

```diagram
┌─────────────────────────────────────────────────────────────┐
│                     Chat System                              │
├─────────────────────────────────────────────────────────────┤
│  REST API          WebSocket API          Engine Cache       │
│  (auth_chat)       (wschat/stream)       (CEC)              │
│        │                 │                    │             │
│        ▼                 ▼                    │             │
│  ┌─────────────────┐  ┌─────────────────┐     │             │
│  │ Request Builder │  │  Multi-Stream   │     │             │
│  │ (req_builder.c) │  │  Manager        │     │             │
│  └────────┬────────┘  │ (proxy_multi.c) │     │             │
│           │           └────────┬────────┘     │             │
│           ▼                    │              │             │
│  ┌─────────────────┐            │              │             │
│  │  CURL (libcurl) │            │              │             │
│  └────────┬────────┘            │              │             │
│           │                    │              │             │
│           ▼                    │              │             │
│  ┌─────────────────────────────────────────────┐  │             │
│  │         External AI Providers               │  │             │
│  │  - OpenAI (native)                         │  │             │
│  │  - Anthropic (native)                      │  │             │
│  │  - xAI/Grok (OpenAI-compat)                │  │             │
│  │  - Ollama (native/OpenAI-compat)           │  │             │
│  │  - Gradient AI (OpenAI-compat)             │  │             │
│  └─────────────────────────────────────────────┘  │             │
│                                                    │             │
│                                           ┌─────────────────────┐│
│                                           │ Bootstrap Query     ││
│                                           │ (Lookup 038)        ││
│                                           └─────────────────────┘│
│                                                    │             │
└─────────────────────────────────────────────────────────────┘
```

## Components

### 1. Chat Engine Cache (CEC)

Located in `src/api/wschat/helpers/engine_cache.c`:

- Populated during database bootstrap
- Stores AI engine configurations per database
- Supports: OpenAI, Anthropic, xAI, Ollama, Gradient AI
- Protected by read-write lock for concurrent access

```c
typedef struct {
    char* engine_key;       // Lookup key_idx
    char* name;             // "ChatGPT 4o"
    char* provider;         // "openai", "anthropic", etc.
    char* model;            // "gpt-4o"
    char* endpoint_base;    // API URL
    char* api_key;          // In-memory only
    int context_limit;      // Max tokens
    bool is_default;        // Default engine flag
    json_t* default_params; // Temperature, max_tokens, etc.
} ChatEngineCacheEntry;
```

### 2. Request Builder

Located in `src/api/wschat/helpers/req_builder.c`:

- Builds provider-specific request payloads
- Handles OpenAI-compatible format (most providers)
- Handles Anthropic native format
- Supports multimodal content (images)

### 3. Proxy Systems

Two proxy implementations:

**Single Request Proxy** (`proxy.c`):

- Synchronous libcurl requests
- Used for REST endpoints
- Configurable timeouts and retries

**Multi-Stream Proxy** (`proxy_multi.c`):

- `curl_multi` interface for parallel requests
- Integrated with LWS event loop via `lws_cancel_service`
- Thread-safe chunk queues
- Supports multiple concurrent streams

### 4. Response Parser

Located in `src/api/wschat/helpers/resp_parser.c`:

- Parses SSE (Server-Sent Events) streaming responses
- Handles `[DONE]` marker from providers
- Captures post-[DONE] metadata in `raw_provider_response`
- Converts provider formats to unified response

## Endpoints

### REST Endpoints (src/api/conduit/chat/ and src/api/wschat/)

| Endpoint | Auth | Streaming | Description |
|----------|------|-----------|-----------|
| `/api/conduit/chat` | No | No | Single chat completion |
| `/api/conduit/chats` | No | No | Broadcast to multiple engines |
| `/api/conduit/auth_chat` | Yes | No | Authenticated chat |
| `/api/conduit/auth_chats` | Yes | No | Authenticated broadcast |
| `/api/conduit/alt_chat` | Yes | No | Cross-database chat |
| `/api/conduit/alt_chats` | Yes | No | Cross-database broadcast |

### WebSocket Endpoint

`ws://server:5001/wschat/stream`

- Streaming responses via LWS
- POST equivalent with real-time chunks
- Supports same engines as REST
- JWT authentication required

## Request Format

### Basic Chat Request

```json
{
    "engine": "ChatGPT 4o",
    "messages": [
        {"role": "system", "content": "You are helpful."},
        {"role": "user", "content": "Hello!"}
    ],
    "temperature": 0.7,
    "max_tokens": 500
}
```

### Multimodal Request

```json
{
    "engine": "ChatGPT 4o",
    "messages": [
        {"role": "user", "content": [
            {"type": "text", "text": "What's in this image?"},
            {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64,..."}}
        ]}
    ]
}
```

## Response Format

### Chat Chunk (Streaming)

```json
{
    "type": "chat_chunk",
    "id": "req-123",
    "chunk": {
        "content": "The capital of",
        "index": 0,
        "finish_reason": null
    }
}
```

### Chat Done

```json
{
    "type": "chat_done",
    "id": "req-123",
    "result": {
        "content": "The capital of France is Paris.",
        "model": "gpt-4o",
        "finish_reason": "stop",
        "response_time_ms": 850,
        "tokens": {"prompt": 25, "completion": 10, "total": 35}
    },
    "raw_provider_response": {}
}
```

## Provider Support

| Provider | Endpoint Format | Headers | Notes |
|----------|---------------|---------|-------|
| OpenAI | OpenAI-native | `Authorization: Bearer <key>` | Default provider |
| Anthropic | Native | `x-api-key: <key>`, `anthropic-version: 2023-06-01` | Different format |
| xAI (Grok) | OpenAI-compat | `Authorization: Bearer <key>` | Uses x.ai endpoint |
| Ollama | Both | None or Bearer | Local or remote |
| Gradient AI | OpenAI-compat | `Authorization: Bearer <model_key>` | Model access keys |

## Configuration

```json
{
    "DatabaseConnections": {
        "DemoDB": {
            "ChatEnabled": true,
            "ChatTimeoutSeconds": 60,
            "ChatMaxTokensDefault": 2048,
            "ChatTemperatureDefault": 0.7,
            "MaxQueriesPerRequest": 10
        }
    }
}
```

## Related Documentation

- [Conduit API](/docs/H/core/subsystems/conduit/conduit_api.md) - Query endpoints
- [WebSocket Interface](/docs/H/core/subsystems/websocket/websocket.md) - General WebSocket
- [WebSocket Chat](/docs/H/core/subsystems/websocket/websocket_chat.md) - Streaming chat
- [Database Subsystem](/docs/H/core/subsystems/database/database.md) - Engine storage