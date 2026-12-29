<!-- markdownlint-disable MD024 -->

# Hydrogen Lua Standard Helpers (`H.json`, `H.str`, `H.crypto`, `H.uuid`, `H.time`)

**Date:** 2026-12-27 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Complete (2026-12-29). Phases 1–5 closed. Test 43 2.10.0 `test_43_20261229_003106`: 55 pass, 0 fail, 17.633s.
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

| Phase | Namespace | Effort | Status |
| --- | --- | --- | --- |
| 1 | `H.json` (`encode`, `decode`, `array`, `null`) | Easy | Complete 2026-12-28 |
| 2 | `H.str` (UTF-8 case/accent folding, `trim`, `html_escape`, `url_encode`/`url_decode`) | Easy | Complete 2026-12-28 |
| 3 | `H.crypto` & `H.uuid` (`sha256_hex`, `hmac_sha256_hex`, `random_hex`, `base64_*`, `uuid.v4`) | Easy | Complete 2026-12-28 |
| 4 | `H.time` (`parse_iso`, `format_utc`, `format_tz` complementing `H.system.now_iso`) | Easy | Complete 2026-12-28 |
| 5 | Docs (`lua_api.md`, `LUA_GUIDE.md`) & Unity/Test 43 coverage | Easy | Complete 2026-12-29 |

---

## Phase 1 — `H.json`

Right now `H.set_result_json` handles the final script output, but scripts frequently need to parse JSONB columns returned from Conduit (such as `collection` or `action` fields) and construct JSON strings for write parameters (`:COLLECTION`, `:ACTION_JSON`), without tripping over Lua's `{}` ambiguity.

- **`H.json.decode(str)`** → Lua table/value, or `nil, err` on invalid JSON.
  - Decodes JSON arrays into 1-indexed Lua tables tagged with the array metatable (see `H.json.array`), so round-tripping an empty `[]` preserves `[]` instead of turning into `{}`.
- **`H.json.encode(val)`** → compact JSON string (reusing Hydrogen's existing Jansson serializer).
- **`H.json.array(tbl)`** → marks `tbl` (default `{}`) with a lightweight array metatable so `H.json.encode` and `H.set_result_json` **always** serialize it as a JSON array (`[]` when empty) rather than `{}`.
- **`H.json.null`** → sentinel userdata that serializes as JSON `null` (useful when a tool needs to explicitly clear a field in a JSON payload).

The bullets above stay the contract. The block below is the close-out.

### Status

- **State:** complete
- **Date:** 2026-12-28
- **Result:** `H.json.encode`, `H.json.decode`, `H.json.array`, and `H.json.null` are installed on every Lua state. Encode returns a compact string. Decode round-trips arrays, objects, scalars, and null.
- **File / QueryRef / lookup:** none assigned.
- **Variances:** The qualifying questions were declined, so these defaults were implemented. Unity tests for `H.json` landed in this phase. Phase 5 still owns [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md), and Test 43. `H.json.decode` maps JSON null to the `H.json.null` sentinel, including nulls inside arrays and objects. Query-result conversion (`push_json_value_as_lua`) still pushes Lua nil. A tagged-array hole becomes JSON null. Length is the highest integer key in `1..1000000` (`H_LUA_JSON_MAX_ARRAY`). Any other key (string, `0`, negative, or past the cap) fails encode. The array tag and the null sentinel are honored by every caller of `H_lua_value_to_json`: `H.json.encode`, `H.set_result_json`, MCP, and NATS. A top-level Lua nil encodes as `null`. Depth stays 64 (`H_LUA_JSON_MAX_DEPTH`). `H.json.encode` takes any JSON value. No arguments returns `nil, "missing value"`. Failure returns `nil, "encode failed"`. `H.json.array()` with no argument or nil allocates a fresh table. A table argument is tagged in place and its previous metatable is replaced. `H.json.null` is one userdata per Lua state. `tostring` is `"null"`. There is no `H.json.is_array`. Decode requires a Lua string. A non-string returns `nil, "bad json"`. Invalid JSON returns jansson's `err.text`, or `"bad json"` when that text is empty. A decode failure after a successful parse returns `nil, "decode failed"`. `array()` without the registry metatable returns `nil, "array unavailable"`. A non-table argument returns `nil, "bad table"`. An integral JSON real may become a Lua integer on the round trip (`1.0` becomes `1`). `1.5` stays `1.5`. An untagged empty table still encodes as `{}`. The existing dense `1..n` heuristic is unchanged. Re-install reuses the registry metatable and the null singleton. `H.json.encode` dumps with `JSON_COMPACT | JSON_ENCODE_ANY`. `H.json.decode` loads with `JSON_DECODE_ANY`. Trailing junk still fails. `H_lua_table_to_json_string` stays `JSON_COMPACT` only, because its roots are containers.

### Accomplished

- New translation unit [`scripting_api_json_host.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_json_host.c): `H_lua_json_encode`, `H_lua_json_decode`, `H_lua_json_array`, `H_lua_json_push_value`, `H_lua_install_json`. Registry keys are `"H.json.array"` and `"H.json.null"`.
- [`scripting_api_json.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_json.c): `H_lua_value_to_json` checks the stack, emits the null sentinel, and routes a tagged table through `H_lua_tagged_array_to_json`. Query results still push nil for JSON null.
- Prototypes in [`scripting_api.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api.h) and [`scripting_api_internal.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_internal.h). [`lua_context.c`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) calls `H_lua_install_json` after `H_lua_install_set_result_json`.
- Unity: [`scripting_api_json_host_test_H_lua_json_encode.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_json_host_test_H_lua_json_encode.c) (18), [`scripting_api_json_host_test_H_lua_json_decode.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_json_host_test_H_lua_json_decode.c) (14), [`scripting_api_json_host_test_H_lua_json_array.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_json_host_test_H_lua_json_array.c) (9). Existing [`scripting_api_json_test.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_json_test.c) (19) and [`scripting_api_json_test_affected_rows.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_json_test_affected_rows.c) (7) still pass.
- `zsh -ic 'mkq'` on 2026-12-28: Trial Build Complete (2m 42s), Shutdown Test Passed, 353 dead functions. None of the new `H_lua_json`, `H_lua_tagged_array`, or `H_lua_install_json` symbols are in `build/deadcode/dead_functions.txt`. The configure that picked up the new files was the earlier `mkt`. No source file was added or removed after that, so `mkq` was the green trial.
- `zsh -ic 'mkp'` the same day: cppcheck, 2,328 files, no issues (17.3s).
- `zsh -ic 'mku …'` the same day: the five Unity binaries above, 0 failures each.

### Lessons learned

- Jansson 2.14 returns NULL from `json_dumps` and `json_loadb` for a root that is not an object or an array unless `JSON_ENCODE_ANY` or `JSON_DECODE_ANY` is set. Container roots already succeed without those flags. Trailing junk such as `"1 2"` still fails when `JSON_DISABLE_EOF_CHECK` is left unset.
- Release Lua does not grow the stack on `lua_push*` (`api_incr_top` only checks in a debug build). A 66-deep encode past `LUA_MINSTACK` corrupts the heap, and the crash shows up later in `lua_close`. `H_lua_value_to_json`, `H_lua_tagged_array_to_json`, and `H_lua_json_push_value` call `lua_checkstack(L, 4)` and fail the encode or decode when growth fails.
- Unity builds with `-Wpedantic` as `-Werror`. A `lua_CFunction` compared through `(const void*)` does not compile. Compare the function pointers with `==`.
- A direct C call leaves its arguments on the stack. `H_lua_json_encode` reads absolute index 1. A test that decodes and then encodes has to `lua_remove` the source string first, or encode re-encodes the JSON text.
- `json_array_append_new` steals the reference and decrefs the element when the append fails. The caller decrefs only the array.
- `JSON_PARSER_MAX_DEPTH` in this jansson is 2048, so a document deeper than 64 parses and then our cap returns `"decode failed"`.
- The array cap stops one huge index from allocating a million nulls. A single key at `H_LUA_JSON_MAX_ARRAY + 1` is a hash slot and fails before that allocation.
- `1.0` collapses to the Lua integer `1` on a round trip. Pin scalar tests on `1.5` and on a non-ASCII string such as `"Émile"` when the bytes must survive.

### Handoff

Phase 2 is `H.str`: `trim`, `lower_utf8`, `upper_utf8`, `fold_accents`, `html_escape`, `url_encode`, `url_decode`. Re-read that phase and ask before editing. Leave the `H.json` error strings alone. Phase 5 still owns the two docs and Test 43.

Re-check before touching the serializer: registry keys `"H.json.array"` and `"H.json.null"`, query results still push nil for JSON null, the array tag is shared, the cap is 1000000, integral reals collapse, and the two jansson `*_ANY` flags apply only to `H.json.encode` and `H.json.decode`. Install follows the NATS pattern: the installer creates the subtable, callables are non-static, and each has a header prototype. A new `src/` or `tests/unity/src/` file needs `mkt` once, then `mkq`. The text before `_test` in a Unity filename is the source basename.

---

## Phase 2 — `H.str`

Standard Lua's `string.lower` / `string.upper` are ASCII-only, which breaks on accented names (`É`, `ç`, `ü`, `ñ`) in search tools and report sorting, and escaping helpers are needed in nearly every MCP tool and HTML/PDF report template.

- **`H.str.trim(s)`** → trims leading/trailing ASCII + common Unicode whitespace.
- **`H.str.lower_utf8(s)` / `H.str.upper_utf8(s)`** → UTF-8 aware case conversion.
- **`H.str.fold_accents(s)`** → lowercases and strips diacritics (e.g. `"Émile Gamache"` → `"emile gamache"`, `"François"` → `"francois"`) for accent-agnostic search and sorting.
- **`H.str.html_escape(s)`** → escapes `&`, `<`, `>`, `"`, `'` (essential for Lua report/invoice HTML templates).
- **`H.str.url_encode(s)` / `H.str.url_decode(s)`** → RFC 3986 percent-encoding for building links and query strings.

The bullets above stay the contract. The block below is the close-out.

### Status

- **State:** complete
- **Date:** 2026-12-28
- **Result:** `H.str.trim`, `lower_utf8`, `upper_utf8`, `fold_accents`, `html_escape`, `url_encode`, and `url_decode` are installed on every Lua state. Success returns one string. Failure returns `nil` and an error string.
- **File / QueryRef / lookup:** none assigned.
- **Variances:** Bad input is split by function, as chosen. `trim`, `lower_utf8`, `upper_utf8`, and `fold_accents` return `nil, "bad utf8"` on invalid UTF-8. `html_escape`, `url_encode`, and `url_decode` accept any byte string. A missing value or a non-string returns `nil, "bad string"`. An empty string returns `""`. Allocation failure returns `nil, "out of memory"`. The apostrophe entity is `&#39;`. The other four are `&amp;`, `&lt;`, `&gt;`, and `&quot;`. `&` is escaped on its own byte, so `&amp;` becomes `&amp;amp;`. Case is Unicode 17.0.0 simple case (UnicodeData fields 12 and 13): one code point in, one code point out. It is not full casefold and it is not locale-sensitive. `I` becomes `i`. `ß` stays `ß`. `Σ` becomes `σ`. `ς` stays `ς` and uppercases to `Σ`. `æ`, `œ`, `ø`, `ł`, `đ`, and `þ` stay those letters. `fold_accents` is that simple lowercase, then canonical decomposition, then combining marks (class ≠ 0) are dropped. Decomposition parts are not lowercased again. Hangul syllables are not decomposed. A compatibility-only fold such as `ﬁ` stays. Two canonical starters are both kept (Bengali `U+09CB`). `trim` removes the 25 Unicode White_Space scalars at the ends and keeps interior whitespace. It does not treat U+200B, U+FEFF, or U+180E as space. URL encoding is RFC 3986: unreserved bytes stay, space is `%20`, `+` encodes as `%2B` and decodes as `+`, encode hex is uppercase, decode hex is case-insensitive, and a truncated or non-hex `%` returns `nil, "bad url"`. Unity tests landed in this phase. Phase 5 still owns [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md), and Test 43.

### Accomplished

- New translation units [`scripting_api_str.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_str.c) (741 lines), [`scripting_api_str_case.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_str_case.c) (789), [`scripting_api_str_decomp.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_str_decomp.c) (778), and [`scripting_api_str_ccc.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_str_ccc.c) (271). The tables are committed C from Unicode 17.0.0 `UnicodeData.txt`. There is no build-time generator.
- Prototypes in [`scripting_api.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api.h) and [`scripting_api_internal.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_internal.h). [`lua_context.c`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) calls `H_lua_install_str` after `H_lua_install_json`.
- Unity: [`scripting_api_str_test_H_lua_str_trim.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_str_test_H_lua_str_trim.c) (8), [`scripting_api_str_test_H_lua_str_lower_utf8.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_str_test_H_lua_str_lower_utf8.c) (6), [`scripting_api_str_test_H_lua_str_upper_utf8.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_str_test_H_lua_str_upper_utf8.c) (6), [`scripting_api_str_test_H_lua_str_fold_accents.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_str_test_H_lua_str_fold_accents.c) (7), [`scripting_api_str_test_H_lua_str_html_escape.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_str_test_H_lua_str_html_escape.c) (5), [`scripting_api_str_test_H_lua_str_url_encode.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_str_test_H_lua_str_url_encode.c) (5), [`scripting_api_str_test_H_lua_str_url_decode.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_str_test_H_lua_str_url_decode.c) (5).
- `zsh -ic 'mkq'` on 2026-12-28: Trial Build Complete (2m 52s), Shutdown Test Passed, 353 dead functions. None of the new `H_str_` or `H_lua_str_` or `H_lua_install_str` symbols are in `build/deadcode/dead_functions.txt`. The configure that picked up the new files was the `mkt` earlier the same day. That `mkt` stopped in the Unity compile. `mkq` is the completed trial. Later edits were test-only and were rebuilt by `mku`.
- `zsh -ic 'mkp'` the same day: cppcheck, 2,339 files, no issues (9.987s).
- `zsh -ic 'mku …'` the same day: the seven Unity binaries above, 0 failures each.

### Lessons learned

- A `\x` escape consumes every following hex digit. `\x8BA` is one out-of-range escape because `A` is hex. Split the literal (`"\xE2\x80\x8B" "A"`).
- `TEST_ASSERT_EQUAL_MEMORY` with a length of 0 fails. The length assert already covers an empty result, so skip the memory compare when the expected length is 0.
- Count bytes. `"  A  B  "` is 8. `"Émile"` is 6 (`C3 89` plus four ASCII letters).
- Do not call `api_url_encode`. It writes `+` for a space. `H.str` is RFC 3986.
- Simple case is one code point to one code point, and the UTF-8 length can still grow. `U+023A` is 2 bytes. Its simple lower `U+2C65` is 3. Measure, then allocate the exact size.
- `U+00DF` has empty simple-case fields, so `ß` stays `ß`. Full upper `SS` is SpecialCasing and is not in these tables.
- Fold lowercases the original code point, then decomposes, then drops marks. It does not lowercase the decomposition parts. Hangul is absent from the UnicodeData canonical mappings and stays intact. Bengali `U+09CB` keeps both starters.
- The tables are split across three files so each stays under the Test 99 cap of 1000 lines. The numbers in those files are the source of truth.

### Handoff

Phase 3 is `H.crypto` and `H.uuid`: `sha256_hex`, `hmac_sha256_hex`, `random_hex`, `base64_encode` / `base64_decode` (optional URL-safe flag), and `uuid.v4`. Re-read that phase and ask before editing. Leave the `H.json` and `H.str` error strings alone. Phase 5 still owns the two docs and Test 43.

`H.str` error strings are `"bad string"`, `"bad utf8"`, `"bad url"`, and `"out of memory"`. Install follows the same pattern as `H.json`: the installer creates the subtable, callables are non-static, and each has a header prototype. A new `src/` or `tests/unity/src/` file needs `mkt` once, then `mkq`. The text before `_test` in a Unity filename is the source basename. Current sizes: `scripting_api_str.c` 741, `scripting_api_str_case.c` 789, `scripting_api_str_decomp.c` 778, `scripting_api_str_ccc.c` 271, `scripting_api.h` 479, `scripting_api_internal.h` 290.

---

## Phase 3 — `H.crypto` & `H.uuid`

Hydrogen already links OpenSSL / crypto primitives in C; exposing a minimal subset saves every app from shell-outs or weak Lua PRNGs.

- **`H.crypto.sha256_hex(bytes)`** → 64-char lowercase hex SHA-256 digest (useful for blob hashes, token hashing, idempotency keys).
- **`H.crypto.hmac_sha256_hex(key, msg)`** → 64-char lowercase hex HMAC-SHA256 (webhook verification, signed links).
- **`H.crypto.random_hex(n_bytes)`** → cryptographically secure random hex string (e.g. minting `pat_` tokens or nonces).
- **`H.crypto.base64_encode(bytes)` / `H.crypto.base64_decode(str)`** → standard Base64 (plus optional URL-safe flag) for binary/blob payloads and basic auth headers.
- **`H.uuid.v4()`** → RFC 4122 random UUID v4 string (portable entity IDs, invoice IDs, correlation IDs).

The bullets above stay the contract. The block below is the close-out.

### Status

- **State:** complete
- **Date:** 2026-12-28
- **Result:** `H.crypto.sha256_hex`, `hmac_sha256_hex`, `random_hex`, `base64_encode`, `base64_decode`, and `H.uuid.v4` are installed on every Lua state. Success returns one string. Failure returns `nil` and an error string.
- **File / QueryRef / lookup:** none assigned.
- **Variances:** A missing value or a non-string is `nil, "bad string"`. An empty string is valid. SHA-256 of `""` is the empty digest. HMAC of an empty key or an empty message is valid. Base64 of `""` is `""`. String length is the Lua length, so an embedded NUL is part of the input. `sha256_hex` is 64 lowercase hex characters from `SHA256`. `utils_sha256_hash` stays base64url. `hmac_sha256_hex(key, msg)` is 64 lowercase hex characters. The key is first. The bytes come from `utils_hmac_sha256`, whose C order is message then key. A NULL result from that call, or a key or message longer than `INT_MAX`, is `nil, "out of memory"`. `random_hex` requires a Lua integer from 1 through 4096. Zero, a missing value, a float, a non-integer, or a value past 4096 is `nil, "bad count"`. The result is `2 * n_bytes` lowercase hex characters from `RAND_bytes`. `RAND_bytes` failure is `nil, "random failed"`, and `utils_random_bytes` still logs that failure once. The Base64 flag is optional. Absent or `false` is standard RFC 4648 with `+`, `/`, and `=` padding. `true` is base64url: `-`, `_`, and no padding on encode. Any other type, including an explicit nil, is `nil, "bad flag"`. Decode uses the same flag, accepts optional padding on both alphabets, and rejects the other alphabet. Space, tab, CR, and LF are `nil, "bad base64"`. A length of 1 mod 4, more than two trailing `=`, a `=` that is not trailing, and non-zero unused bits are `nil, "bad base64"`. Decode returns a Lua string, so a NUL in the decoded bytes survives. `utils_base64_encode`, `utils_base64_decode`, and the URL-safe pair are unchanged. `H.uuid.v4()` ignores extra arguments. The result is 36 lowercase hex characters with hyphens, version nibble `4`, and variant `10xx`, filled from `RAND_bytes`. `generate_uuid` stays on its current callers. Allocation failure is `nil, "out of memory"`. Bad input is returned to Lua and is not logged again. Unity tests landed in this phase. Phase 5 still owns [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md), and Test 43.

### Accomplished

- New translation unit [`scripting_api_crypto.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_crypto.c) (542 lines). Prototypes in [`scripting_api.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api.h) and [`scripting_api_internal.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_internal.h). [`lua_context.c`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) calls `H_lua_install_crypto` after `H_lua_install_str`.
- Unity: [`scripting_api_crypto_test_H_lua_crypto_sha256_hex.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_crypto_test_H_lua_crypto_sha256_hex.c) (5, including install), [`scripting_api_crypto_test_H_lua_crypto_hmac_sha256_hex.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_crypto_test_H_lua_crypto_hmac_sha256_hex.c) (3), [`scripting_api_crypto_test_H_lua_crypto_random_hex.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_crypto_test_H_lua_crypto_random_hex.c) (3), [`scripting_api_crypto_test_H_lua_crypto_base64_encode.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_crypto_test_H_lua_crypto_base64_encode.c) (4), [`scripting_api_crypto_test_H_lua_crypto_base64_decode.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_crypto_test_H_lua_crypto_base64_decode.c) (5), [`scripting_api_crypto_test_H_lua_uuid_v4.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_crypto_test_H_lua_uuid_v4.c) (4).
- `zsh -ic 'mkt'` on 2026-12-28: Trial Build Complete (3m 30s), Shutdown Test Passed, 353 dead functions. That configure picked up the new file. A one-line cppcheck fix followed. `zsh -ic 'mkq'` the same day: Trial Build Complete (2m 49s), Shutdown Test Passed, 353 dead functions. None of the new `H_crypto_`, `H_lua_crypto_`, `H_lua_uuid_v4`, or `H_lua_install_crypto` symbols are in `build/deadcode/dead_functions.txt`. `mkq` is the completed trial.
- `zsh -ic 'mkp'` the same day: cppcheck, 2,346 files, no issues (7.583s).
- `zsh -ic 'mku …'` the same day: the six Unity binaries above, 0 failures each.

### Lessons learned

- After a padded length that is not a multiple of 4 is rejected, and more than two trailing `=` characters are rejected, `len - pad` cannot be 0. `====` fails on the pad count. `=` and `==` fail the alignment check. cppcheck reports `body == 0` as always false. Leave that comparison out.
- `utils_sha256_hash` returns base64url. A hex digest calls `SHA256` and writes the bytes.
- `utils_base64_decode` skips whitespace and stops at the first NUL. The Lua decoder walks the Lua length, rejects whitespace, and rejects the other alphabet.
- `utils_hmac_sha256` takes the message and then the key. The Lua function takes the key and then the message. An empty Lua string is a non-NULL pointer, so an empty key reaches OpenSSL.
- A pointer from `lua_tolstring` dies at the next `lua_settop`. Copy the bytes into a local buffer before the next call when two results must be compared.
- Re-running a Unity binary after that object is rebuilt can print `libgcov profiling error` about a `.gcda` checksum. The `N Tests 0 Failures` line is the result.

### Handoff

Phase 4 is `H.time`: `parse_iso`, `format_utc`, and `format_tz`. Re-read that phase and ask before editing. Leave the `H.json`, `H.str`, and `H.crypto` error strings alone. Phase 5 still owns the two docs and Test 43.

`H.crypto` error strings are `"bad string"`, `"bad count"`, `"bad base64"`, `"bad flag"`, `"out of memory"`, and `"random failed"`. `random_hex` accepts integers 1 through 4096. Base64 whitespace is space, tab, CR, and LF. URL-safe encode omits padding. Decode accepts optional padding on both alphabets and rejects non-zero unused bits. `H.uuid.v4` does not call `generate_uuid`. Install follows the same pattern as `H.str`: the installer creates the subtables, callables are non-static, and each has a header prototype. A new `src/` or `tests/unity/src/` file needs `mkt` once, then `mkq`. The text before `_test` in a Unity filename is the source basename. Current sizes: `scripting_api_crypto.c` 542, `scripting_api.h` 508, `scripting_api_internal.h` 323.

---

## Phase 4 — `H.time`

`H.system.now()` and `H.system.now_iso()` already cover "right now". Two small additions make date math and localized report/invoice headers clean without manual offset arithmetic:

- **`H.time.parse_iso(str)`** → UTC epoch seconds (number), or `nil, err` on invalid ISO-8601 input.
- **`H.time.format_utc(epoch, fmt)`** → formatted UTC string (strftime-style).
- **`H.time.format_tz(epoch, tz_name, fmt)`** → formatted string in an IANA timezone (e.g. `"America/Vancouver"`), falling back to UTC on unknown timezone.

The bullets above stay the contract. The block below is the close-out.

### Status

- **State:** complete
- **Date:** 2026-12-28
- **Result:** `H.time.parse_iso`, `format_utc`, and `format_tz` are installed on every Lua state. Success returns one value. Failure returns `nil` and an error string.
- **File / QueryRef / lookup:** none assigned.
- **Variances:** A missing value or a non-string for `parse_iso` is `nil, "bad string"`. An empty string is `nil, "bad iso"`. `YYYY-MM-DD` is 00:00:00 UTC. `YYYY-MM-DD HH:MM:SS` may omit the zone, and a missing zone means UTC. A zone suffix on that space form still converts. `T` and `t` require `Z`, `z`, `±HH`, `±HHMM`, or `±HH:MM`. One ASCII space only. A fraction is 1–9 digits and is truncated. The result is a Lua integer of UTC seconds. Offset east is subtracted: `+05:30` means the local clock is ahead of UTC. Naive `T` text, trailing junk, a second field of 60, and an invalid calendar date are `nil, "bad iso"`. `format_utc` and `format_tz` take an integral Lua number, so `H.system.now()` works. A numeric string, a fraction, or a value `gmtime_r` rejects is `nil, "bad epoch"`. The format is passed to `strftime`. `""` returns `""`. A missing format, an embedded NUL, a format longer than 8192 bytes, a result longer than 4096 bytes, or a `strftime` failure is `nil, "bad format"`. `format_utc` forces the abbreviation `UTC` and offset 0, so `%z %Z` is `+0000 UTC`. `format_tz` takes one timezone string. A missing or non-string name, an empty name, or a name that is not a relative path of at most 64 characters from `[A-Za-z0-9/_+-]` is `nil, "bad timezone"`. A well-formed name that is not a regular file under `/usr/share/zoneinfo` formats as UTC. The offset is the one in effect at that epoch. The file is read directly. The process `TZ` is left alone. Allocation failure is `nil, "out of memory"`. Bad input is returned to Lua and is not logged again. Unity tests landed in this phase. Phase 5 still owns [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md), and Test 43.

### Accomplished

- New translation units [`scripting_api_time.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_time.c) (419 lines) and [`scripting_api_time_zone.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_time_zone.c) (744 lines). Prototypes in [`scripting_api.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api.h) and [`scripting_api_internal.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_internal.h). [`lua_context.c`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) calls `H_lua_install_time` after `H_lua_install_crypto`.
- Unity: [`scripting_api_time_test_H_lua_time_parse_iso.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_time_test_H_lua_time_parse_iso.c) (5), [`scripting_api_time_test_H_lua_time_format_utc.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_time_test_H_lua_time_format_utc.c) (4), [`scripting_api_time_test_H_lua_time_format_tz.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_time_test_H_lua_time_format_tz.c) (5, including install), [`scripting_api_time_zone_test_H_time_posix_offset.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_time_zone_test_H_time_posix_offset.c) (3), [`scripting_api_time_zone_test_H_time_tzif_lookup.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_time_zone_test_H_time_tzif_lookup.c) (4).
- `zsh -ic 'mkt'` on 2026-12-28 stopped in the default build: `strftime` of the caller format is `-Werror=format-nonliteral`. A scoped pragma around that one call fixed it. `zsh -ic 'mkq'` the same day: Trial Build Complete (3m 13s), Shutdown Test Passed, 353 dead functions. That build linked the new files. A cppcheck cleanup followed. `zsh -ic 'mkq'` again: Trial Build Complete (2m 57s), Shutdown Test Passed, 353 dead functions. None of the new `H_time_`, `H_lua_time_`, or `H_lua_install_time` symbols are in `build/deadcode/dead_functions.txt`. The second `mkq` is the completed trial.
- `zsh -ic 'mkp'` the same day: cppcheck, 2,353 files, no issues (8.844s).
- `zsh -ic 'mku …'` the same day: the five Unity binaries above, 0 failures each. A later rerun of the format and zone binaries warned about a `.gcda` checksum and still passed.

### Lessons learned

- `timegm` returns −1 for the valid instant 1969-12-31 23:59:59. Compare the `gmtime_r` fields with the input. Accept that instant.
- glibc `strftime` returns 0 for an empty result and for a buffer that is too small. Handle an empty format before the call. Any other 0 is `nil, "bad format"`.
- The format pointer from `lua_tolstring` dies at the next Lua stack change. Resolve the timezone first, then read the format, then call `strftime`.
- This machine's `America/Vancouver` file is TZif2. Its POSIX tail is `MST7`, and the last transition is 2026-11-01 09:00 UTC. Pin 2020 dates that sit inside the transition table. A synthetic 59-byte TZif version 1 covers the 32-bit section.
- cppcheck reports `type_index >= typecnt` as an unsigned comparison with zero when it still sees the initial 0. Read the transition index first, then compare. Declare the POSIX `/time` fields inside that block. A function pointer that is initialized and then overwritten before it is read is an unread value.
- A rebuilt Unity binary can print `libgcov profiling error` about a `.gcda` checksum. The `N Tests 0 Failures` line is the result.

### Handoff

Phase 5 is the docs and Test 43. Re-read that phase before editing. It adds the namespace sections to [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) and [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md), and the assertions in Test 43, including a `parse_iso` plus `format_tz` round-trip. Leave the `H.json`, `H.str`, `H.crypto`, and `H.time` error strings alone.

`H.time` error strings are `"bad string"`, `"bad iso"`, `"bad epoch"`, `"bad format"`, `"bad timezone"`, and `"out of memory"`. `parse_iso` accepts a date, a space-separated time with an optional zone, and a `T` time with a required zone. `format_utc` and `format_tz` take an integral epoch and a `strftime` format. An unknown well-formed timezone name formats as UTC. The zone file is read from `/usr/share/zoneinfo`. The process `TZ` stays as it is. Install follows the same pattern as `H.crypto`: the installer creates `H.time`, callables are non-static, and each has a header prototype. A new `src/` or `tests/unity/src/` file needs `mkt` once, then `mkq`. The text before `_test` in a Unity filename is the source basename. Current sizes: `scripting_api_time.c` 419, `scripting_api_time_zone.c` 744, `scripting_api.h` 527, `scripting_api_internal.h` 408.

---

## Phase 5 — Docs & Tests

1. Add a compact section for each new namespace to [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) and short usage snippets to [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md).
2. Add unit/integration assertions in Test 43 (`test_43_scripting.md`) covering:
   - `H.json.encode(H.json.array({})) == "[]"` and round-trip decode/encode of `[]` vs `{}` and `H.json.null`.
   - `H.str.fold_accents("Émile François Müller") == "emile francois muller"` and `H.str.html_escape`.
   - Known-vector checks for `H.crypto.sha256_hex`, `H.crypto.hmac_sha256_hex`, `H.crypto.base64_*`, and `H.uuid.v4` format.
   - `H.time.parse_iso` + `H.time.format_tz` round-trip.

### Status

- **State:** complete
- **Date:** 2026-12-29
- **Result:** Test 43 2.10.0 `test_43_20261229_003106`: 55 pass, 0 fail, 17.633s. 16/16 lifecycles. SQLite and SQLite (no default DB) logged `helpers_probe ok`.
- **File / QueryRef / lookup:** none assigned.
- **Variances:** The probe lives in [`orchestrator.lua`](/elements/001-hydrogen/hydrogen/src/scripting/orchestrator.lua). Test 43 reseeds that file into SQLite only. SQLite and SQLite (no default DB) fail when `Orchestrator: helpers_probe ok` is absent. The other engines keep the scripts-table copy and are not scored on that line. No migration. The time check is `format_tz(1579118400, "America/Vancouver", "%Y-%m-%dT%H:%M:%S%z")` equals `2020-01-15T12:00:00-0800`, and `parse_iso` of that string returns `1579118400`. The formatted text is required so a missing zone file, which formats as UTC, cannot pass. `html_escape` uses `Tom & Jerry's <b>"show"</b>`. Crypto uses the Unity vectors: SHA-256 of `abc`, HMAC-SHA256 of key `key` and the quick-brown-fox message, and Base64 of `hello`.

### Accomplished

- [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) lists `H.json`, `H.str`, `H.crypto`, `H.uuid`, and `H.time`, with a section for each.
- [`LUA_GUIDE.md`](/docs/H/LUA_GUIDE.md) has short snippets for those namespaces.
- [`test_43_scripting.md`](/docs/H/tests/test_43_scripting.md) records the SQLite probe and the pinned checks.
- [`orchestrator.lua`](/elements/001-hydrogen/hydrogen/src/scripting/orchestrator.lua) logs `Orchestrator: helpers_probe ok` only when every check matches.
- [`scripting_helpers.sh`](/elements/001-hydrogen/hydrogen/tests/lib/scripting_helpers.sh) 2.10.0 records `ORCH_HELPERS_PROBE`. [`test_43_scripting.sh`](/elements/001-hydrogen/hydrogen/tests/test_43_scripting.sh) 2.10.0 requires that marker on both SQLite variants.

### Lessons learned

- `format_tz` of an unknown well-formed name formats as UTC. `parse_iso` of that UTC string returns the same epoch, so the equality alone does not prove the Vancouver offset. The probe also requires `2020-01-15T12:00:00-0800`.
- `SCRIPTING_HELPERS_VERSION` is separate from the changelog. The 2.10.0 run announced 2.8.0. The printed version was set to 2.10.0 on 2026-12-29. That run's marker code was already 2.10.0.

### Handoff

Archived. Leave the `H.json`, `H.str`, `H.crypto`, and `H.time` error strings alone. No migration. The other engines still run the scripts-table Orchestrator, so they do not execute this probe until that row is replaced.

## Non-Goals

- Do **not** pull in heavy external Lua rock ecosystems or domain-specific libraries (ORM, templating frameworks, genealogy/accounting helpers) — keep those as small per-app Lua modules.

## Working Log

### 2026-12-28 — Phase 1

- Qualifying questions were declined. The defaults recorded under Phase 1 Status were implemented. Phases 2–5 were not started.
- `H.json` is `scripting_api_json_host.c`. The array tag and the null sentinel live in `H_lua_value_to_json`, so `H.set_result_json`, MCP, and NATS share them. Query results stay on Lua nil.
- Jansson 2.14 needs `JSON_ENCODE_ANY` and `JSON_DECODE_ANY` for a non-container root. A deep encode needs `lua_checkstack` or `lua_close` crashes later. Unity rejects a function-pointer cast to `void*`.
- `zsh -ic 'mkq'`: Trial Build Complete (2m 42s), Shutdown Test Passed, 353 dead functions, new symbols absent from the dead list. `zsh -ic 'mkp'`: cppcheck, 2,328 files, no issues, 17.3s. Unity: `scripting_api_json_test` 19, `scripting_api_json_test_affected_rows` 7, encode 18, decode 14, array 9. All 0 failures.
- No migration. No file number, QueryRef, or lookup id.

### 2026-12-28 — Phase 2

- Bad input is split by function. The apostrophe entity is `&#39;`. Case is Unicode 17 simple case. Fold is simple lowercase, canonical decomposition, then drop combining marks. Hangul stays. URL encoding is RFC 3986 (`%20`, not `+`). Trim is the 25 White_Space scalars. Unity landed in this phase. Docs and Test 43 stay in Phase 5.
- `H.str` is `scripting_api_str.c` plus the case, decomposition, and combining-class tables. `lua_context.c` calls `H_lua_install_str` after `H_lua_install_json`.
- A `\x` escape that is followed by `A`–`F` is one too-long escape. `TEST_ASSERT_EQUAL_MEMORY` rejects a length of 0. `"Émile"` is 6 bytes.
- `zsh -ic 'mkq'`: Trial Build Complete (2m 52s), Shutdown Test Passed, 353 dead functions, new symbols absent from the dead list. `zsh -ic 'mkp'`: cppcheck, 2,339 files, no issues, 9.987s. Unity: trim 8, lower 6, upper 6, fold 7, html 5, url encode 5, url decode 5. All 0 failures.
- No migration. No file number, QueryRef, or lookup id.

### 2026-12-28 — Phase 3

- Digests are lowercase hex. HMAC takes the key first and calls `utils_hmac_sha256`. `random_hex` is a Lua integer from 1 through 4096. Base64 defaults to standard with padding. `true` is base64url and omits padding. Decode accepts optional padding, rejects the other alphabet, rejects whitespace, and rejects non-zero unused bits. `H.uuid.v4` uses `RAND_bytes`. `generate_uuid` stays where it is. Unity landed in this phase. Docs and Test 43 stay in Phase 5.
- `H.crypto` and `H.uuid` are `scripting_api_crypto.c`. `lua_context.c` calls `H_lua_install_crypto` after `H_lua_install_str`.
- cppcheck rejects `body == 0` on the Base64 decoder. A short all-equals string fails earlier. `lua_tolstring` is invalid after `lua_settop`. A rebuilt Unity binary can warn about a `.gcda` checksum and still pass.
- `zsh -ic 'mkt'`: Trial Build Complete (3m 30s), Shutdown Test Passed, 353 dead functions. `zsh -ic 'mkq'` after the cppcheck fix: Trial Build Complete (2m 49s), Shutdown Test Passed, 353 dead functions, new symbols absent from the dead list. `zsh -ic 'mkp'`: cppcheck, 2,346 files, no issues, 7.583s. Unity: sha256 5, hmac 3, random 3, base64 encode 4, base64 decode 5, uuid 4. All 0 failures.
- No migration. No file number, QueryRef, or lookup id.

### 2026-12-28 — Phase 4

- `parse_iso` accepts a date, a space-separated time with an optional zone, and a `T` time with a required zone. A fraction is truncated. `format_utc` and `format_tz` take an integral epoch and a `strftime` format. An unknown well-formed timezone name formats as UTC. The zone file is read from `/usr/share/zoneinfo`. The process `TZ` stays as it is. Unity landed in this phase. Docs and Test 43 stay in Phase 5.
- `H.time` is `scripting_api_time.c` plus `scripting_api_time_zone.c`. `lua_context.c` calls `H_lua_install_time` after `H_lua_install_crypto`.
- `strftime` of the caller format needs a scoped `-Wformat-nonliteral` pragma. `timegm` returns −1 for 1969-12-31 23:59:59. Vancouver tests pin 2020 dates inside the transition table. A rebuilt Unity binary can warn about a `.gcda` checksum and still pass.
- `zsh -ic 'mkq'`: Trial Build Complete (2m 57s), Shutdown Test Passed, 353 dead functions, new symbols absent from the dead list. `zsh -ic 'mkp'`: cppcheck, 2,353 files, no issues, 8.844s. Unity: parse_iso 5, format_utc 4, format_tz 5, posix offset 3, tzif lookup 4. All 0 failures.
- No migration. No file number, QueryRef, or lookup id.

### 2026-12-28 — Phase 5

- Docs and the SQLite helper probe landed. Test 43 has not been run. The time check requires the formatted string `2020-01-15T12:00:00-0800` so a UTC fallback cannot pass. Archive waits on that run.
- No migration. No file number, QueryRef, or lookup id.

### 2026-12-29 — Phase 5 close

- Test 43 2.10.0 `test_43_20261229_003106`: 55 pass, 0 fail, 17.633s. Both SQLite variants logged `helpers_probe ok`. 16/16 lifecycles.
- `SCRIPTING_HELPERS_VERSION` set to 2.10.0. The passing run had announced 2.8.0.
- Plan moved to `docs/H/plans/complete/LUA_SUPPORT_COMPLETE.md`.
- No migration. No file number, QueryRef, or lookup id.
