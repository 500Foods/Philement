# Hydrogen MCP Out-of-Band Uploads & SSRF-Safe Media Import Plan

**Complete (Hydrogen) — 2026 Dec 30 PCT. Remaining consumer and operator items moved to amanapada/docs/FOLLOWUPS-HYDROGEN-PLANS.md in 500Foods/Andrew-Ancestry.**

- **Status:** Complete
- **Date:** 2026-12-30
- **Author:** Amaranth (for Andrew Simard)
- **Target baseline:** Hydrogen 1.0.0.2815+
- **Design rules:**
  - Every feature in this plan is **project- and database-agnostic** and **inert unless explicitly configured** (`Enabled: false` by default).
  - Existing Hydrogen deployments and existing `/api/blob/{store}/{id}` JWT-authenticated routes must behave identically when these features are off.
  - Never deploy to `t-500nodes`.

**Progress (2026-12-30):** Part 3.5 is in the tree. `H.http` keeps the response length and pushes it with `lua_pushlstring`, so an embedded NUL survives. Part 2 (signed uploads), Part 3 (URL import), and Part 4 (MCP URL elicitation and the files extension) are in the tree. Part 5 stays as specified. Hydrogen does not link an image decoder. Magic-byte sniffing is the only content check. No libvips, libjpeg, libpng, HEIC, TIFF, or PDF decoder was added.

**Status at 2026 Dec 30 (Hydrogen build 2822):** Part 2 is in the tree and stays off unless `Blobs.Stores[].SignedUploads.Enabled` is set. Defaults: Enabled false, SigningKey unset, DefaultTTLSeconds 300, MaxTTLSeconds 900, MaxBytes 0 (inherits the store), SingleUse true, AllowedContentTypes empty, ReplayStore `memory`, ReplayQueryRefClaim 0, RateLimitPerMinute 60. A TTL outside 30..MaxTTLSeconds is `invalid ttl`. SigningKey is standard base64 of 32 bytes, the same parser as `Store.Key`. An empty key derives `HMAC-SHA256(Store.Key, "hydrogen-signed-upload-v1")`. `PUT /api/blob/upload/{token}` does not require a session JWT. Success `id` is `sha256:` plus 64 lowercase hex. Acuranzo `acuranzo_1565.lua` creates `blob_upload_claims`. `acuranzo_1566.lua` is QueryRef #209, Claim Blob Upload. Both are written and not applied. The claim binds `JTI`, `STORE`, and `EXPIRES_UNIX` (the token's absolute expiry). A positive affected count is a new claim. Zero, or a unique violation, is already claimed. Next free Acuranzo file is 1567. Next free caller-facing QueryRef is #210. Part 6 and section 7.2 stay with Amaranth.

**Status at 2026 Dec 30 (Hydrogen build 2823):** Part 3 is in the tree and stays off unless `Blobs.Stores[].UrlImport.Enabled` is set. Defaults: Enabled false, MaxBytes 0 (inherits the store and cannot exceed it or 100 MiB), TimeoutSeconds 30, ConnectTimeoutSeconds 10, MaxRedirects 5, AllowedSchemes `["https"]`, HostAllowlist empty, HostDenylist empty, AllowedContentTypes empty, UserAgent `Hydrogen-BlobImport/1.0`. An absent AllowedSchemes key keeps https. An empty list stays empty. `file`, `gopher`, `ftp`, `dict`, and `data` are rejected at load. `H.blob.fetch` returns one table on success. `id` is `sha256:` plus 64 lowercase hex, the same text `H.blob.info` uses. Failure is three values: nil, an error code, and a detail. Disabled is checked before the URL is parsed. No new Acuranzo file. Next free file stays 1567. Next free caller-facing QueryRef stays #210.

**Status at 2026 Dec 30 (Hydrogen build 2824):** Part 4 is in the tree and stays off unless the new MCP keys are set. Absent keys leave today's initialize result and `_hydrogen` object unchanged. `ProtocolVersions` absent keeps the protocol script's echo. An explicit list is preference order and must be one or more of `2025-03-26`, `2025-06-18`, and `2025-11-25`. A client version in the list is the negotiated version. Anything else answers with the first entry. `Elicitation.UrlMode.Enabled` defaults false. `Extensions.Files.Enabled` defaults false. `Extensions.Files.MaxInlineBytes` defaults 524288 (0..1048576). `Extensions.Files.UploadOrigin` defaults empty. `H.mcp.elicit_url` returns one table when the flag is on, the session negotiated `2025-11-25`, and the client sent `capabilities.elicitation.url` as an object. Otherwise it returns nil and `elicitation_unavailable`. The table has `content` so `Mcp.Server` passes it through. Hydrogen then rewrites that JSON-RPC result to error `-32042` with `data.elicitations`. Stateless sessions cannot elicit. `H.mcp.upload_target` returns nil and `files_disabled` until `Extensions.Files.Enabled`. It mints through the store's SignedUploads and returns `fileId`, `url`, `path`, `method` `PUT`, `headers`, `credentials` `omit`, `expiresAt`, and `maxBytes`. An empty origin leaves `url` equal to `path`. A client declares `io.modelcontextprotocol/files` upload on `params._meta["io.modelcontextprotocol/clientCapabilities"]["io.modelcontextprotocol/files"].upload`. When the files flag is on, `_hydrogen.files_client_upload` is that boolean and `H.mcp.files_client` reads it. Initialize then adds `capabilities.extensions["io.modelcontextprotocol/files"]` with `upload` and `maxInlineBytes`. No new Acuranzo file. Next free file stays 1567. Next free caller-facing QueryRef stays #210. Part 6 and section 7.2 stay with Amaranth.

**Status at 2026 Dec 30:** Part 5 stays as specified. Hydrogen does not link an image decoder. Magic-byte sniffing is the only content check. No libvips, libjpeg, libpng, HEIC, TIFF, or PDF decoder was added.

---

## 1. Problem Statement & MCP Ecosystem Context

Sending binary files (photos, scans, PDFs) as base64 strings inside MCP JSON-RPC `tools/call` arguments is an anti-pattern:

1. **Model context bloat & token cost:** A 2 MB JPEG becomes ~2.7 MB of base64 text (~700k–900k tokens if it passes through LLM context), making uploads slow, expensive, and error-prone.
2. **Request-size ceilings:** Hydrogen's `MCP.MaxBodyBytes` defaults to 1 MiB (intentionally, to limit DoS surface), forcing multi-call chunking for any real photograph.
3. **Industry & spec convergence (2025–2026):**
   - **MCP 2025-11-25** introduces **URL-mode elicitation (SEP-1036)** for secure out-of-band user interactions without exposing payloads to the MCP client or model.
   - The official **MCP File Uploads Working Group** has published the draft extension `io.modelcontextprotocol/files` (targeting protocol revision `2026-07-28`+), defining two-step out-of-band transfers: the client calls a tool with file metadata, receives an `UploadTarget` URL, `PUT`s raw bytes directly to that target, and retries the tool call; inline base64 is reserved strictly for small files under `maxInlineBytes`.
   - Leading hosts (OpenAI Apps SDK `openai/fileParams`, Claude connector file transfers, S3/Cloudinary presigned URLs) all keep binary bytes out of model context.

### Four-Path Upload Architecture (Consumer View)

| Path | When an agent should choose it | Bytes in LLM context? | Status as of 2026-12-30 |
|---|---|---|---|
| **A. Signed Upload Link** (`create_upload_link` + `PUT` raw bytes + `finish_upload`) | Agent has a local file and shell/HTTP capability (e.g. Claude Code, Cursor, coding agents) | **No** | **Needs Part 2 of this plan** (`Blobs.Stores[].SignedUploads`) |
| **B. Server-Side URL Import** (`import_photo_from_url`) | Agent has a public `https://` URL (archive.org, Find a Grave, newspapers, Wikimedia) | **No** | **Needs Part 3 of this plan** (`Blobs.Stores[].UrlImport` + `H.blob.fetch`) |
| **C. Human Browser Hand-off** (`create_upload_handoff` + `get_upload_handoff`) | File lives on the user's own device (phone/desktop) | **No** | **Live in amanapada v0.21.85** (migration 026) |
| **D. Chunked Base64** (`upload_photo`) | Last-resort fallback when the agent holds bytes in-memory with no HTTP/shell or user hand-off | Yes | **Live in amanapada** (migration 025, marked fallback-only) |

### What Hydrogen 1.0.0.2815 Already Has vs. What Is Missing

- **Already present:**
  - Streaming `PUT /api/blob/{store}/{id}` in `src/api/blob/blob_http.c` with content-addressed SHA-256 storage, per-cell quotas, and HMAC `X-Blob-Token` verification (`src/api/blob/blob_token.c`).
  - Lua `H.blob.{probe,put,get,info,usage}` in `src/scripting/scripting_api_blob.c`, gated per script via `scripts.options.blob.stores`.
  - Lua `H.crypto.{sha256_hex,hmac_sha256_hex,random_hex,base64_encode,base64_decode}` and `H.uuid.v4`.
- **Exact gaps in 1.0.0.2815:**
  1. `blob_http.c` lines 674 and 762 require `extract_and_validate_jwt()` on every `/api/blob/*` request, so a standalone capability upload URL cannot work without a full session JWT. `H.blob` has no function to mint a scoped upload token.
  2. `H.http` now keeps the response length and pushes it with `lua_pushlstring`, so an embedded NUL survives. It still has **no SSRF protection** (no private-IP denial, no DNS-rebinding protection, no magic-byte sniffing, no stream-to-blob).
  3. `src/mcp/mcp_rpc.h` negotiates `2025-03-26` and does not yet advertise URL-mode elicitation (`2025-11-25`) or `io.modelcontextprotocol/files`.

---

## 2. Feature 1: Scoped Signed Upload Capability URLs (`Blobs.Stores[].SignedUploads`)

### 2.1 Configuration Schema

Extend `BlobStoreConfig` in `src/config/config_blobs.h` and `src/config/config_blobs.c` with an optional nested object `SignedUploads` per store:

```json
{
  "Blobs": {
    "Stores": [
      {
        "Name": "media",
        "Root": "/fvl/tnt/t-amanapada/blobs/media",
        "Key": "${AMANAPADA_BLOB_KEY}",
        "MaxBytes": 26214400,
        "SignedUploads": {
          "Enabled": false,
          "SigningKey": "",
          "DefaultTTLSeconds": 300,
          "MaxTTLSeconds": 900,
          "MaxBytes": 0,
          "SingleUse": true,
          "AllowedContentTypes": [
            "image/jpeg",
            "image/png",
            "image/webp",
            "image/gif",
            "image/tiff",
            "image/heic",
            "image/heif",
            "application/pdf"
          ],
          "ReplayStore": "memory",
          "ReplayQueryRefClaim": 0,
          "RateLimitPerMinute": 60
        }
      }
    ]
  }
}
```

#### Exact Field Defaults & Validation Rules

| Key | Type | Default | Constraints |
|---|---|---|---|
| `Enabled` | bool | `false` | When `false`, `PUT /api/blob/upload/{token}` returns `404` and `H.blob.mint_upload_token` returns `(nil, "signed uploads disabled")`. |
| `SigningKey` | string | `""` | Optional 32-byte key, standard base64, the same parser as `Store.Key`. If empty, derives a domain-separated subkey `HMAC-SHA256(Store.Key, "hydrogen-signed-upload-v1")` so the raw store encryption key is never reused directly. Never printed in config dump. |
| `DefaultTTLSeconds` | int | `300` | `30 .. MaxTTLSeconds`. |
| `MaxTTLSeconds` | int | `900` | `30 .. 3600`. A requested TTL outside `30 .. MaxTTLSeconds` is rejected with `invalid ttl`. |
| `MaxBytes` | int | `0` | `0` inherits `Store.MaxBytes` (default 25 MiB). Cannot exceed `Store.MaxBytes`. |
| `SingleUse` | bool | `true` | Default replay-protection mode when the Lua caller does not override. |
| `AllowedContentTypes` | string[] | `[]` (empty = allow any) | Exact lowercase MIME types (no parameters). When non-empty, both the `Content-Type` header and magic-byte sniffed MIME must match. |
| `ReplayStore` | string | `"memory"` | `"memory"` (in-process bounded LRU, 16,384 entries, TTL-pruned) or `"database"` (calls `ReplayQueryRefClaim` for multi-pod single-use enforcement). |
| `ReplayQueryRefClaim` | int | `0` | Required when `ReplayStore == "database"`. Internal QueryRef (`query_type_a28 = 0`) that atomically inserts `(jti, store_name, expires_at)` with `ON CONFLICT DO NOTHING RETURNING jti`. |
| `RateLimitPerMinute` | int | `60` | Per-IP token-bucket cap on `/api/blob/upload/*` (0 = rely on ingress). |

### 2.2 Capability Token Format

Token string (URL-safe, fits in a single path segment, max 512 chars):

```text
v1.<base64url(canonical_json_payload)>.<base64url(hmac_sha256)>
```

Payload JSON fields:

```json
{
  "v": 1,
  "jti": "32-hex-random-id",
  "store": "media",
  "db": "amanapada",
  "cell": 1,
  "exp": 1798660000,
  "max_bytes": 26214400,
  "sha256": "optional-64-hex-lowercase",
  "ct": "optional-mime-type",
  "su": true
}
```

- **Signature:** `HMAC-SHA256(derived_signing_key, "v1." || base64url_payload)`.
- **Verification order (fail fast):**
  1. Syntax check (`v1.<b64>.<b64>`, length <= 512).
  2. Decode payload JSON, read `store`, look up `BlobStoreConfig` and confirm `SignedUploads.Enabled == true`.
  3. Recompute HMAC and compare with `CRYPTO_memcmp` (constant-time). Failure -> `401 {"error":"invalid_token"}`.
  4. Check `exp >= now_utc`. Failure -> `401 {"error":"token_expired"}`.
  5. Check `jti` replay state (before reading body when `Content-Length` is valid, and atomically claim on commit or start — see 2.3). Already used -> `409 {"error":"token_already_used"}`.

### 2.3 HTTP Endpoint Contract

**Route:** `PUT /api/blob/upload/{token}` (also respond to `OPTIONS /api/blob/upload/{token}` with CORS headers when CORS is configured; reject `GET`/`POST`/`DELETE` with `405 Method Not Allowed`).

- **Authentication:** The `{token}` path segment *is* the capability credential. **Do NOT require `Authorization: Bearer <jwt>`.** If an `Authorization` header is present, ignore it.
- **Request headers:**
  - `Content-Type`: optional if `ct` is unset; required and must match `ct` if bound in token; must be in `AllowedContentTypes` if configured.
  - `Content-Length`: strongly recommended; if present and `> token.max_bytes`, reject immediately with `413` before buffering.
- **Streaming body handling:**
  - Reuse the existing streaming upload pipeline in `src/api/blob/blob_http.c` (`blob_store_put_stream` / temp file under store root), enforcing a hard running byte counter against `token.max_bytes`. Abort and unlink temp file immediately if bytes exceed `token.max_bytes` -> `413 {"error":"too_large","max_bytes":...}`.
  - Compute SHA-256 incrementally while streaming.
  - Reject empty body (0 bytes) -> `400 {"error":"empty_body"}`.
  - If `token.sha256` is set and computed SHA-256 differs -> unlink temp file, return `422 {"error":"sha256_mismatch","expected":"...","actual":"..."}`.
  - Sniff magic bytes from the first 32 bytes of the temp file (see Section 3.3). If `AllowedContentTypes` is non-empty and the sniffed MIME is not in `AllowedContentTypes` -> unlink temp file, return `415 {"error":"unsupported_media_type","sniffed":"..."}`.
  - Enforce per-cell blob quota (`blob_cell_check_quota`) -> `507 {"error":"quota_exceeded"}`.
  - Atomically claim `jti` in `ReplayStore` (if `su == true`). If already claimed -> unlink temp file, return `409 {"error":"token_already_used"}`.
  - Commit temp file into content-addressed store (`blob_store_commit`).
- **Success response (`201 Created` if new blob, `200 OK` if content-addressed duplicate):**

```json
{
  "ok": true,
  "store": "media",
  "id": "sha256:e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
  "byte_len": 1624810,
  "content_type": "image/jpeg",
  "sniffed_mime": "image/jpeg",
  "created": true
}
```

- **Security headers on all responses:** `Cache-Control: no-store`, `X-Content-Type-Options: nosniff`.
- **Logging:** Never log the full `{token}` string in access or error logs; log only `jti` and `store`.

### 2.4 Lua Host API Addition (`H.blob.mint_upload_token`)

Add to `src/scripting/scripting_api_blob.c`, gated by the existing `scripts.options.blob.stores` allowlist:

```lua
local tok, err = H.blob.mint_upload_token("media", {
  ttl_seconds = 300,          -- optional, default SignedUploads.DefaultTTLSeconds
  max_bytes = 26214400,       -- optional, clamped to SignedUploads.MaxBytes
  sha256 = nil,               -- optional 64-char hex to bind exact expected digest
  content_type = nil,         -- optional MIME type to bind
  single_use = true,          -- optional, default SignedUploads.SingleUse
})
-- Returns table:
-- {
--   token = "v1....",
--   jti = "32-hex",
--   path = "/api/blob/upload/v1....",
--   method = "PUT",
--   expires_at = "2026-12-30T20:15:00Z",
--   max_bytes = 26214400,
--   single_use = true,
-- }
-- Or (nil, err_string) on failure.
```

The script resolves `database` and `cell` using the exact same `H_lua_blob_resolve` + `H_lua_blob_select_cell` helpers that `H.blob.put` already uses, so multi-tenant isolation is guaranteed by Hydrogen and cannot be forged by Lua parameters.

---

## 3. Feature 2: SSRF-Safe Binary Fetch-to-Blob (`Blobs.Stores[].UrlImport` + `H.blob.fetch`)

### 3.1 Configuration Schema

Add an optional nested object `UrlImport` under each `Blobs.Stores[]` entry:

```json
{
  "UrlImport": {
    "Enabled": false,
    "MaxBytes": 26214400,
    "TimeoutSeconds": 30,
    "ConnectTimeoutSeconds": 10,
    "MaxRedirects": 5,
    "AllowedSchemes": ["https"],
    "AllowedContentTypes": [
      "image/jpeg",
      "image/png",
      "image/webp",
      "image/gif",
      "image/tiff",
      "image/heic",
      "image/heif",
      "application/pdf"
    ],
    "HostAllowlist": [],
    "HostDenylist": [],
    "UserAgent": "Hydrogen-BlobImport/1.0"
  }
}
```

- Default `Enabled: false`. When disabled, `H.blob.fetch` returns `(nil, "url_import_disabled", "UrlImport is not enabled for this store")`.
- `MaxBytes` defaults to `Store.MaxBytes` (and cannot exceed `Store.MaxBytes`).
- `AllowedSchemes` defaults to `["https"]`; `file`, `gopher`, `ftp`, `dict`, `data` are **never** permitted even if listed in config.

### 3.2 Mandatory, Non-Overridable SSRF Protection Rules

Every request and every redirect hop **MUST** pass all checks below in order:

1. **URL parsing:** Parse with `curl_url()` (libcurl URL API). Reject missing host, embedded credentials (`user:pass@host`), non-standard ports outside `{443}` (or `{80, 443}` if `http` is explicitly in `AllowedSchemes`), or scheme not in `AllowedSchemes`.
2. **Host policy:**
   - Reject IP-literal hostnames that fall in denied ranges, reject `localhost`, `*.localhost`, `*.local`, `*.internal`.
   - If `HostAllowlist` is non-empty, host must match an exact entry or `*.suffix` entry.
   - If `HostDenylist` matches, reject.
3. **DNS resolution + IP validation (DNS-rebinding safe):**
   - Call `getaddrinfo(host, port_str, &hints, &res)` explicitly in C.
   - Validate **every** returned `sockaddr` against the hardcoded non-overridable denied CIDR set:
     - **IPv4:** `0.0.0.0/8`, `10.0.0.0/8`, `100.64.0.0/10` (CGNAT), `127.0.0.0/8`, `169.254.0.0/16` (link-local / cloud metadata), `172.16.0.0/12`, `192.0.0.0/24`, `192.0.2.0/24`, `192.168.0.0/16`, `198.18.0.0/15`, `198.51.100.0/24`, `203.0.113.0/24`, `224.0.0.0/4` (multicast), `240.0.0.0/4` (reserved/broadcast).
     - **IPv6:** `::/128`, `::1/128`, `fc00::/7` (ULA), `fe80::/10` (link-local), `ff00::/8` (multicast), `2001:db8::/32`, and **IPv4-mapped IPv6 `::ffff:0:0/96`** (extract low 32 bits and check against the full IPv4 denied list).
   - If **any** resolved address is denied (or resolution fails), abort immediately with error code `"ssrf_blocked"`.
   - Pin the first validated IP into libcurl via `CURLOPT_RESOLVE` (`"host:port:ip"`) so libcurl cannot re-resolve to a different IP (eliminating TOCTOU DNS rebinding).
4. **Manual redirect loop:**
   - Set `CURLOPT_FOLLOWLOCATION = 0L`, `CURLOPT_PROTOCOLS_STR = "https"` (or `"http,https"` if configured), `CURLOPT_SSL_VERIFYPEER = 1L`, `CURLOPT_SSL_VERIFYHOST = 2L`.
   - On HTTP `301, 302, 303, 307, 308`: read `Location`, resolve relative URLs against the current URL via `curl_url()`, increment `redirect_count` (fail with `"too_many_redirects"` if `> MaxRedirects`), and re-run steps 1–3 on the new URL.
5. **Streaming write + byte cap + quota:**
   - Stream chunks directly from `CURLOPT_WRITEFUNCTION` into a temp file inside the store's temp directory while updating an OpenSSL `EVP_MD_CTX` SHA-256 hash.
   - Check `Content-Length` header first when present; also abort immediately inside the write callback if `total_bytes > effective_max_bytes` -> `"too_large"`.
   - Enforce `CURLOPT_TIMEOUT = TimeoutSeconds`, `CURLOPT_CONNECTTIMEOUT = ConnectTimeoutSeconds`, and `CURLOPT_LOW_SPEED_LIMIT = 1024` / `CURLOPT_LOW_SPEED_TIME = 15` (slowloris guard).

### 3.3 Magic-Byte Content Sniffing

Inspect the first 32 bytes of the downloaded file (never trust the remote `Content-Type` header alone):

| Signature | Sniffed MIME |
|---|---|
| `FF D8 FF` | `image/jpeg` |
| `89 50 4E 47 0D 0A 1A 0A` | `image/png` |
| `52 49 46 46 .. .. .. .. 57 45 42 50` | `image/webp` |
| `47 49 46 38` then `37 61` or `39 61` | `image/gif` |
| `49 49 2A 00` or `4D 4D 00 2A` | `image/tiff` |
| `66 74 79 70` at offset 4, followed by `68 65 69 63`, `68 65 69 78`, or `6D 69 66 31` | `image/heic` / `image/heif` |
| `25 50 44 46 2D` (`%PDF-`) | `application/pdf` |

If `AllowedContentTypes` is non-empty and `sniffed_mime` is empty or not in `AllowedContentTypes`, unlink temp file and return `(nil, "unsupported_media_type", detail)`.

### 3.4 Lua Host API Addition (`H.blob.fetch`)

```lua
local rec, err_code, err_detail = H.blob.fetch("media", url, {
  max_bytes = 26214400,         -- optional, clamped to UrlImport.MaxBytes
  timeout_seconds = 30,         -- optional, clamped to UrlImport.TimeoutSeconds
  headers = {                   -- optional extra safe headers (Accept, Referer);
    Accept = "image/*,application/pdf",
  },                            -- Host, Authorization, Cookie, X-Forwarded-* are rejected
})
-- On success returns:
-- {
--   id = "sha256:<64 lowercase hex>",  -- same text H.blob.info uses
--   byte_len = 1624810,
--   content_type = "image/jpeg",    -- remote header (normalized)
--   sniffed_mime = "image/jpeg",    -- magic-byte verified
--   final_url = "https://...",      -- after redirects
--   redirect_count = 1,
--   created = true,
--   created_at = "2026-12-30T20:10:00Z",
-- }
-- On failure returns (nil, err_code, err_detail) where err_code is one of:
--   "url_import_disabled", "invalid_url", "ssrf_blocked", "host_denied",
--   "too_many_redirects", "http_error", "timeout", "too_large",
--   "unsupported_media_type", "quota_exceeded", "io_error"
```

### 3.5 Companion Bugfix in `H.http` (`src/scripting/scripting_api_http.c`)

While working in scripting HTTP, fix the binary-truncation bug in `src/scripting/scripting_api_http.c:382`:

- Store `http_result_body_len` (`size_t`) alongside `http_result_body` on `H_Handle` (populated from `OidcRpHttpResponse.body_size`).
- Copy with `memcpy` instead of `strdup`, and push to Lua with `lua_pushlstring(L, body, body_len)` instead of `lua_pushstring`.
- Note: `H.blob.fetch` is still required for untrusted URLs because `H.http` is general-purpose and does not stream to disk or enforce SSRF policies.

---

## 4. Feature 3: MCP Protocol Upgrade Path (2025-11-25 & `io.modelcontextprotocol/files`)

Both features are optional and default `Enabled: false` under `MCP`:

```json
{
  "MCP": {
    "ProtocolVersions": ["2025-11-25", "2025-06-18", "2025-03-26"],
    "Elicitation": {
      "UrlMode": {
        "Enabled": false
      }
    },
    "Extensions": {
      "Files": {
        "Enabled": false,
        "MaxInlineBytes": 524288
      }
    }
  }
}
```

1. **URL-Mode Elicitation (SEP-1036, MCP 2025-11-25):**
   - When a client negotiates `2025-11-25` and declares `capabilities.elicitation.url`, Lua tools may return a structured elicitation response via `H.mcp.elicit_url({ message = "...", url = "...", elicitation_id = "..." })`.
   - For clients that do *not* support URL-mode elicitation (most 2025–2026 clients today), tools fall back gracefully to returning the hand-off URL in normal tool output text/JSON (as `create_upload_handoff` already does).
2. **`io.modelcontextprotocol/files` Extension (Draft, 2026-07-28+):**
   - Because `Blobs.Stores[].SignedUploads` already mints single-use `PUT /api/blob/upload/{token}` URLs, advertising `io.modelcontextprotocol/files` later becomes a thin adapter in `src/mcp/mcp_rpc.c` that maps an out-of-band `UploadTarget` directly to a minted `SignedUploads` URL with zero storage-layer rework.

---

## 5. Thumbnails & Display Copies: Recommendation

| Approach | Pros | Cons |
|---|---|---|
| **Server-side in Hydrogen C** (e.g. `libvips` / `libjpeg-turbo` / `libpng`) | Single upload call for agents; uniform 1280px/360px derivatives | Adds heavy native image-codec dependencies to Hydrogen C; untrusted-image decoders (JPEG/PNG/HEIC/TIFF/PDF) are a top CVE surface inside the main HTTP server process; complicates builds across platforms |
| **Client-supplied derivatives (current Shoebox + `upload_photo`)** | Zero image-decoding attack surface in Hydrogen; browsers already decode HEIC/JPEG/PNG/WebP cleanly in Path C | CLI/coding agents on Path A/B must either resize locally or skip derivatives |
| **Recommended Hybrid (Best Practical Option)** | **1.** Keep **browser-side 1280px/360px generation** for Shoebox and Path C (`create_upload_handoff`). **2.** For Paths A & B, allow the agent to either supply optional `display_sha256`/`thumbnail_sha256` OR omit them (storing `originalSha256` as `blobSha256`/`previewSha256`, which amanapada already handles cleanly). **3.** If automatic derivatives for agent-uploaded originals become desirable later, run them in an **isolated sidecar/worker** (not linked into Hydrogen's main C server) that watches new `originalSha256 == blobSha256` rows and writes derivatives back via `H.blob.put`. | Slight extra bandwidth on first view of an unresized agent upload until a sidecar or browser generates derivatives |

**Recommendation:** Do **not** link image-decoding libraries into Hydrogen C in this phase. Keep Hydrogen's blob store byte-opaque and fast; allow optional client-supplied derivatives on Path A, and let Path C generate them in the user's browser.

---

## 6. Amanapada Consumer Walkthrough (Post-Hydrogen Rollout)

Once Hydrogen ships Parts 2 & 3, amanapada enables `SignedUploads` and `UrlImport` on its `media` store and adds three thin Lua tools alongside today's live tools:

1. **`Amanapada.import_photo_from_url`** (Path B — preferred for public genealogy URLs):
   - Inputs: `url`, `person_ids`, `kind`, `title`, `caption`, `date`, `place`, `source_title`, `citation`.
   - Calls `H.blob.fetch("media", url)`, automatically sets `sourceUrl = rec.final_url`, deduplicates by `rec.id` (SHA-256) in `amanapada.documents`, tags `person_ids`, logs revision + action.
2. **`Amanapada.create_upload_link`** + **`Amanapada.finish_upload`** (Path A — preferred for local files when agent has shell/HTTP):
   - `create_upload_link(person_ids, metadata, file_name, byte_size, sha256, mime_type, include_derivatives)` calls `H.blob.mint_upload_token("media", ...)` (and optionally mints 1–2 extra tokens for 1280px display & 360px thumbnail), stages metadata in `amanapada.mcp_signed_uploads`, and returns `{ upload_id, upload_url, method: "PUT", headers, expires_at, curl_example }`.
   - Agent runs `curl -X PUT --data-binary @photo.jpg "<upload_url>"` on its own machine — **zero bytes enter LLM context**.
   - `finish_upload(upload_id, sha256, display_sha256, thumbnail_sha256)` verifies `H.blob.info("media", sha256)`, deduplicates, writes `amanapada.documents` (4606 shape), tags `person_ids`, logs revision + action.
3. **`Amanapada.create_upload_handoff`** + **`Amanapada.get_upload_handoff`** (Path C — **already live in v0.21.85**, preferred when file is on the user's device).
4. **`Amanapada.upload_photo`** (Path D — **already live**, chunked base64 fallback only).

---

## 7. Acceptance Tests & Exit Gates

### 7.1 Unity C Tests (Hydrogen)

1. **`blob_signed_upload_test`**:
   - Config default `Enabled == false` -> `404` on HTTP, error from `H.blob.mint_upload_token`.
   - Valid token -> `PUT` streams bytes, returns `201` with SHA-256; duplicate bytes return `200`.
   - Tampered payload or MAC -> `401`.
   - Expired `exp` -> `401`.
   - Replayed `jti` when `SingleUse == true` -> `409`.
   - Body > `max_bytes` -> `413` and temp file cleaned up.
   - SHA-256 mismatch when `sha256` bound -> `422` and temp file cleaned up.
   - Disallowed magic bytes (e.g. HTML disguised as `image/jpeg`) -> `415`.
   - Quota exceeded -> `507`.
   - Token string never appears in log output.
2. **`blob_url_import_ssrf_test`**:
   - Default `Enabled == false` -> `"url_import_disabled"`.
   - Rejects `http://` (when only `https` allowed), `file:///etc/passwd`, `gopher://`, embedded credentials `https://u:p@example.com/`.
   - Rejects IP literals and DNS resolutions to: `127.0.0.1`, `10.0.0.1`, `172.16.0.1`, `192.168.1.1`, `169.254.169.254`, `100.64.0.1`, `0.0.0.0`, `::1`, `fc00::1`, `fe80::1`, `::ffff:127.0.0.1`, `::ffff:169.254.169.254`.
   - Rejects redirect from public HTTPS URL to `https://169.254.169.254/...` or `http://127.0.0.1/...`.
   - Rejects > `MaxRedirects` hops.
   - Rejects response > `MaxBytes` mid-stream without loading full body into RAM.
   - Rejects HTML/SVG/EXE payload even when remote sends `Content-Type: image/jpeg`.
   - Accepts valid JPEG/PNG/PDF over HTTPS, verifies `id == sha256(bytes)`, `sniffed_mime`, `final_url`, `redirect_count`.
3. **`scripting_http_binary_test`**:
   - Verifies `H.http.get` preserves embedded `\0` bytes via `lua_pushlstring`.

### 7.2 Live Multi-Pod Verification (Amanapada, after rollout)

1. Mint upload token on Pod A, `PUT` a 2 MB JPEG via `curl` hitting Pod B -> `201`, replay on Pod C -> `409` (when `ReplayStore: "database"`).
2. Call `import_photo_from_url` with an `archive.org` image -> stored in `media` store with `sourceUrl` recorded; call with `https://169.254.169.254/` -> `ssrf_blocked`.
3. Confirm existing `/api/blob/media/<sha256>` GET still requires a signed-in browser JWT (returns `401` without it).
4. Confirm non-configured Hydrogen deployments are completely unchanged.
