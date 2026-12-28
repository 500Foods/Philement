<!-- markdownlint-disable MD024 -->

# Hydrogen Lua Standard Helpers (`H.json`, `H.str`, `H.crypto`, `H.uuid`, `H.time`)

**Date:** 2026-12-27 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Draft specification — ready for review.
**Target:** Hydrogen embedded Lua engine (`H.*` namespace).
**Related:** [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md), [`mcp.md`](/docs/H/core/subsystems/mcp/mcp.md)

## Goal

Add a small, zero-bloat set of C-backed utility primitives under `H.*` to eliminate repetitive pure-Lua boilerplate across both **MCP tool scripts** (like `amanapada`'s 27 Lua tools) and Hydrogen's **Lua report/invoicing engine**.

## What Is Already Great (Do Not Duplicate)

The existing `H.*` documentation in `lua_api.md` and `LUA_GUIDE.md` is clear and well-structured, and already covers the heavy lifting cleanly:

- Queries & blobs: `H.query`, `H.authquery`, `H.altquery`, `H.blob.*`
- External & inter-service I/O: `H.http.*`, `H.llm.*`, `H.mail.*`, `H.mcp.*`, `H.nats.*`, `H.notify.*`, `H.scoreboard.*`
- Runtime & timestamps: `H.log.*`, `H.gc.*`, `H.system.now()`, `H.system.now_iso()`, `H.set_result_json`

The gaps below are specifically the small, universal data/string/crypto helpers that every Lua app otherwise ends up hand-rolling.

## Phases

| Phase | Namespace | Effort |
| --- | --- | --- |
| 1 | `H.json` (`encode`, `decode`, `array`, `null`) | Easy |
| 2 | `H.str` (UTF-8 case/accent folding, `trim`, `html_escape`, `url_encode`/`url_decode`) | Easy |
| 3 | `H.crypto` & `H.uuid` (`sha256_hex`, `hmac_sha256_hex`, `random_hex`, `base64_*`, `uuid.v4`) | Easy |
| 4 | `H.time` (`parse_iso`, `format_utc`, `format_tz` complementing `H.system.now_iso`) | Easy |
| 5 | Docs (`lua_api.md`, `LUA_GUIDE.md`) & Unity/Test 43 coverage | Easy |

---

## Phase 1 — `H.json`

Right now `H.set_result_json` handles the final script output, but scripts frequently need to parse JSONB columns returned from Conduit (such as `collection` or `action` fields) and construct JSON strings for write parameters (`:COLLECTION`, `:ACTION_JSON`), without tripping over Lua's `{}` ambiguity.

- **`H.json.decode(str)`** → Lua table/value, or `nil, err` on invalid JSON.
  - Decodes JSON arrays into 1-indexed Lua tables tagged with the array metatable (see `H.json.array`), so round-tripping an empty `[]` preserves `[]` instead of turning into `{}`.
- **`H.json.encode(val)`** → compact JSON string (reusing Hydrogen's existing Jansson serializer).
- **`H.json.array(tbl)`** → marks `tbl` (default `{}`) with a lightweight array metatable so `H.json.encode` and `H.set_result_json` **always** serialize it as a JSON array (`[]` when empty) rather than `{}`.
- **`H.json.null`** → sentinel userdata that serializes as JSON `null` (useful when a tool needs to explicitly clear a field in a JSON payload).

---

## Phase 2 — `H.str`

Standard Lua's `string.lower` / `string.upper` are ASCII-only, which breaks on accented names (`É`, `ç`, `ü`, `ñ`) in search tools and report sorting, and escaping helpers are needed in nearly every MCP tool and HTML/PDF report template.

- **`H.str.trim(s)`** → trims leading/trailing ASCII + common Unicode whitespace.
- **`H.str.lower_utf8(s)` / `H.str.upper_utf8(s)`** → UTF-8 aware case conversion.
- **`H.str.fold_accents(s)`** → lowercases and strips diacritics (e.g. `"Émile Gamache"` → `"emile gamache"`, `"François"` → `"francois"`) for accent-agnostic search and sorting.
- **`H.str.html_escape(s)`** → escapes `&`, `<`, `>`, `"`, `'` (essential for Lua report/invoice HTML templates).
- **`H.str.url_encode(s)` / `H.str.url_decode(s)`** → RFC 3986 percent-encoding for building links and query strings.

---

## Phase 3 — `H.crypto` & `H.uuid`

Hydrogen already links OpenSSL / crypto primitives in C; exposing a minimal subset saves every app from shell-outs or weak Lua PRNGs.

- **`H.crypto.sha256_hex(bytes)`** → 64-char lowercase hex SHA-256 digest (useful for blob hashes, token hashing, idempotency keys).
- **`H.crypto.hmac_sha256_hex(key, msg)`** → 64-char lowercase hex HMAC-SHA256 (webhook verification, signed links).
- **`H.crypto.random_hex(n_bytes)`** → cryptographically secure random hex string (e.g. minting `pat_` tokens or nonces).
- **`H.crypto.base64_encode(bytes)` / `H.crypto.base64_decode(str)`** → standard Base64 (plus optional URL-safe flag) for binary/blob payloads and basic auth headers.
- **`H.uuid.v4()`** → RFC 4122 random UUID v4 string (portable entity IDs, invoice IDs, correlation IDs).

---

## Phase 4 — `H.time`

`H.system.now()` and `H.system.now_iso()` already cover "right now". Two small additions make date math and localized report/invoice headers clean without manual offset arithmetic:

- **`H.time.parse_iso(str)`** → UTC epoch seconds (number), or `nil, err` on invalid ISO-8601 input.
- **`H.time.format_utc(epoch, fmt)`** → formatted UTC string (strftime-style).
- **`H.time.format_tz(epoch, tz_name, fmt)`** → formatted string in an IANA timezone (e.g. `"America/Vancouver"`), falling back to UTC on unknown timezone.

---

## Phase 5 — Docs & Tests

1. Add a compact section for each new namespace to [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) and short usage snippets to [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md).
2. Add unit/integration assertions in Test 43 (`test_43_scripting.md`) covering:
   - `H.json.encode(H.json.array({})) == "[]"` and round-trip decode/encode of `[]` vs `{}` and `H.json.null`.
   - `H.str.fold_accents("Émile François Müller") == "emile francois muller"` and `H.str.html_escape`.
   - Known-vector checks for `H.crypto.sha256_hex`, `H.crypto.hmac_sha256_hex`, `H.crypto.base64_*`, and `H.uuid.v4` format.
   - `H.time.parse_iso` + `H.time.format_tz` round-trip.

## Non-Goals

- Do **not** pull in heavy external Lua rock ecosystems or domain-specific libraries (ORM, templating frameworks, genealogy/accounting helpers) — keep those as small per-app Lua modules.
