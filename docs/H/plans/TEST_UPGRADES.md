# Test upgrades

Coverage campaign for the Hydrogen source files whose Focus score was
non-zero after the suite that finished on 2026-12-31 at 18:12. One work
item per conversation. Read this file before the code.

This is not a reopen of
[`BLOB_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md),
[`BLOB_AUTH_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md),
or
[`OAUTH_21_PLAN_COMPLETE.md`](/docs/H/plans/complete/OAUTH_21_PLAN_COMPLETE.md).
Those stay archived. This file only says which existing blackbox script
to extend, and which product bug to fix if the test is right and the
code is wrong.

## Work list

One item per conversation. Item 4 is the next one.

| Item | Work | Status |
| --- | --- | --- |
| 74 | Test 74 blob | Done |
| 1 | Test 42 back-channel logout | Done |
| 2 | Test 42 account proxy and `H.idp.request` | Done |
| 3 | Test 42 refresh | Done |
| 4 | Test 42 post-login hook and one callback failure | Ready |
| 5 | Test 47 MCP uploads, elicitation, and bind | Not started |
| 6 | Test 53 or Test 55 claim mismatch | Not started |
| 7 | Test 17 API launch No-Go | Not started |
| 8 | Re-measure, then Unity only where blackbox cannot reach | After items 1–7 |

## Goal

- Focus is 0 for every file in the baseline table.
- Blackbox coverage is above 60% on a fresh Test 89.

Focus is 0 when combined coverage meets the gate: at least 50% when the
file has 100 or fewer instrumented lines, and at least 75% when it has
100 or more. Combined coverage counts a line when either Unity or the
blackbox run hit it. Unity tests do not raise the blackbox percentage.

The 18:12 suite recorded blackbox 55.967% (50802 of 90772). Sixty
percent is at least 54464 covered lines. The gap at that snapshot was
3662 lines.

## How a session runs

1. Read the work item below. Confirm the previous item's Status.
2. Run `extras/add_coverage.sh` on that item's source files, one file
   at a time. The script uses fixed temp names in the current directory.
   Do not run two copies at once. Trust its line numbers. Its function
   labels sometimes belong to the previous function.
3. Extend the named script. Do not add a test number.
4. Aim at paths an operator or a client hits on a normal day. A failed
   assertion that matches the code's contract is a product bug. Fix the
   code. Do not weaken the assertion to match a wrong status or a wrong
   error string.
5. Skip malloc, `pthread_create`, `EINTR`, and other floors that need
   fault injection. `add_coverage.sh` will still list them. Leave them.
6. Close the item here: Status, what passed, and what `add_coverage.sh`
   still lists. Then stop. The next item starts in a new conversation.

Official blackbox percentage comes from Test 89, not from one script.
`find_hydrogen_binary` prefers `hydrogen_coverage`. After a C edit,
rebuild that target before the blackbox script:

```bash
zsh -ic 'mkq'
cmake --build build --target hydrogen_coverage
zsh -ic 'mkp'
```

After a bash change, bump `CHANGELOG` and `TEST_VERSION` at the top of
the script and run `zsh -ic 'mks'`. After a docs change, run
`zsh -ic 'mkl'`. Do not bump `VERSION` in a C or header file. Do not
commit unless asked.

`tests/test_99_code_size.sh` rejects a file over 1000 lines. That cap
covers `.sh`, `.c`, `.h`, `.md`, and `.lua`. A script already near the
cap gets a helper under `tests/lib/`. Source the helper after
`setup_test_environment`. `print_message` is not defined until then.
A `# shellcheck source=...` line needs a trailing `# justification`
comment on the same line. `tests/test_92_shellcheck.sh` fails the run
when that comment is missing.

`TEST_COUNTER` belongs to the library. Call `print_subtest`, then
exactly one `print_result`. Do not print a TEST line from inside
another open subtest. `jq //` treats JSON `false` and `null` as empty.
Print booleans and zero counts with `| tostring`.

## Locks

- Do not add a test script. Extend Test 74, Test 42, Test 47, Test 53
  or Test 55, and Test 17.
- Do not apply a database migration. Do not run SchemaTool or
  SchemaHelper apply. A private SQLite copy with `AutoMigration` true
  is existing test behavior.
- Do not weaken SSRF checks, SSL verification, or redirect pinning.
- Do not lower `ProbeMinBytes` below 1048576.
- Do not add a loopback allowlist or a test-only port exception.
- No `static` functions in `src/`, including `static inline`. `static`
  inside a Unity test file is fine.
- Engines stay distinct. MySQL is not MariaDB. PostgreSQL is not
  YugabyteDB.
- Do not regenerate the payload unless a work item says the embedded
  archive is missing a migration that is already on disk. Stop and ask
  before `payloads/payload-generate.sh` or `zsh -ic 'mka'`.
- Group 7 ports stay put. Test 73 uses WebServer 15730–15738 and MCP
  15740–15748. Test 74 uses 15750. Test 75 uses 15760.

## Lessons

These came out of item 1. Later items should follow them.

`tests/test_42_oidc_rp.sh` is 998 lines. Test 99 fails at 1000. Items
2, 3, and 4 must not add another `source` line or another call. Extend
[`oidc_rp_helpers_backchannel.sh`](/elements/001-hydrogen/hydrogen/tests/lib/oidc_rp_helpers_backchannel.sh)
and keep the single call that is already in the orchestrator. Port
5253 is the back-channel server. A new listener in this test takes
5254 or higher.

The discovery cache exists only after `oidc_rp_runtime_lazy_init()`.
Unity `setUp` calls `oidc_rp_discovery_init()` itself, so a missing
call is invisible there and the blackbox result is HTTP 400
`discovery_unavailable`. Put the call on the HTTP handle. Leave the
function Unity calls directly alone, or the fetch-failure test stops
meaning what it says. Start, callback, handoff, end-session,
debug-inject, and back-channel already call it.
`oidc_rp_account_handle_post` does not, and
`oidc_rp_idp_ensure_access` calls `oidc_rp_discovery_get`. A server
that already handled `/start` or `/callback` has the cache. A new
server whose first OIDC request is the account proxy does not.

`hydrogen_coverage` embeds `payloads/payload.tar.br.enc` at link time.
`mka` skips generation when that file is already present. QueryRefs
207 and 208 were already in the archive. The valid logout token still
returned HTTP 503 `temporarily_unavailable` with `QueryRef 207 not
found in cache` until a clean link of `hydrogen_coverage`. Read that
server log for `acuranzo/acuranzo_1563.lua` in the payload listing and
for `Migration acuranzo_1563.lua APPLY was successful`. Absent from
the listing means the binary is stale. Relink it. Do not regenerate
the archive unless the listing from a freshly linked binary omits the
file.

`mkt` deletes `.gcda`. `add_coverage.sh` after only the item's script
is that script plus Unity, not the suite blackbox percentage. Say so
in the close-out. Official blackbox percentage stays Test 89.

These came out of item 2.

The account proxy is a second server inside
[`oidc_rp_helpers_backchannel.sh`](/elements/001-hydrogen/hydrogen/tests/lib/oidc_rp_helpers_backchannel.sh),
port 5254. The orchestrator still has one `source` line. Checked-in
configs stay unchanged. The generated config turns on
`IdpTokens.Store` with a 64-hex-zero test key and one allowlisted
path, `GET /realms/test/_test/account`. The issuer origin is
`http://localhost:<mock port>`, so the path includes `/realms/test`.

Login is `test_oidc_callback_happy_path_end_to_end` on that server.
The mock access token is the literal
`phase11-placeholder-access-token`, and the hit counter moves only
when `Authorization` carries that token. A path outside the list and
a path containing `..` are both HTTP 403 `path_not_allowed`, and the
counter does not move. `Idp.Exercise` is cloned from `Api.Echo` with
`readfile()` before the server starts. `options` is `{}`. The conduit
body names `Idp.Exercise` and passes `params.method` and `params.path`.

The private database is locked while Hydrogen is up. An expiry update
needs `PRAGMA busy_timeout`, the same way Test 74 seeds a script.
QueryRef #198 was already in the coverage binary. The allowed path
returned 200. Do not regenerate the payload.

These came out of item 3.

The authorization-code bundle now includes
`phase11-placeholder-refresh-token`. `grant_type=refresh_token` is
accepted only for that token and returns
`phase11-refreshed-access-token` with `expires_in` 300.
`client_credentials` stays `unsupported_grant_type`. The account JSON
adds `token`: `original` or `refreshed`. `refresh_hits` counts
accepted refresh grants.

Expire with `access_exp_unix = 1` where `refresh_exp_unix > 0`. Do
not set `refresh_exp_unix` to 0. Sweep deletes that row, and
`ensure_access` then returns expired without calling the token
endpoint. The forced `invalid_grant` is
`mock_keycloak_set_mode`. Reset the mock after that case. The helper
is 881 lines. Item 4 still must not add a `source` line.

## Baseline

Numbers are from `build/tests/results/coverage_data.json` written at
18:13 on 2026-12-31, before the Test 74 extensions. A later Test 74 run
updated `hydrogen_coverage` counters for the files it executed.
`add_coverage.sh` on those files can look better than the 18:12 table.
It can also look worse where a coverage rebuild discarded the suite's
`.gcda`. Re-measure. Do not treat this table as the live gap.

Columns are focus, combined percent, instrumented lines, blackbox
covered, and lines still missing from blackbox.

| Focus | Combined | Lines | Blackbox | Missing | File |
| --- | --- | --- | --- | --- | --- |
| 173.9 | 10.3% | 87 | 9 | 78 | `src/scripting/scripting_api_idp.c` |
| 162.7 | 40.1% | 519 | 0 | 519 | `src/blob/blob_url_fetch.c` |
| 124.5 | 48.7% | 267 | 8 | 259 | `src/api/auth/oidc_rp/oidc_rp_account.c` |
| 122.3 | 54.4% | 480 | 0 | 480 | `src/api/blob/blob_signed_http.c` |
| 118.3 | 54.4% | 390 | 0 | 390 | `src/mcp/mcp_bind.c` |
| 109.2 | 54.0% | 237 | 68 | 169 | `src/config/config_blobs_url.c` |
| 94.7 | 56.6% | 152 | 0 | 152 | `src/scripting/scripting_api_mcp_uploads.c` |
| 85.0 | 66.2% | 325 | 177 | 148 | `src/api/auth/oidc_rp/oidc_rp_token.c` |
| 82.2 | 59.6% | 109 | 61 | 48 | `src/launch/launch_api.c` |
| 78.3 | 67.9% | 274 | 168 | 106 | `src/scripting/worker_pool.c` |
| 73.8 | 72.2% | 449 | 6 | 443 | `src/api/auth/oidc_rp/oidc_rp_backchannel.c` |
| 72.9 | 69.9% | 266 | 6 | 260 | `src/mcp/mcp_uploads.c` |
| 72.1 | 64.5% | 107 | 0 | 107 | `src/scripting/scripting_api_blob_upload.c` |
| 69.1 | 73.7% | 426 | 0 | 426 | `src/blob/blob_quota.c` |
| 68.4 | 73.6% | 386 | 241 | 145 | `src/api/auth/oidc_rp/oidc_rp_callback.c` |
| 64.1 | 74.4% | 316 | 22 | 294 | `src/api/conduit/helpers/claim_params.c` |
| 62.4 | 72.4% | 181 | 6 | 175 | `src/api/auth/oidc_rp/oidc_rp_callback_hook.c` |
| 61.0 | 74.5% | 247 | 163 | 84 | `src/scripting/scripting_session.c` |

`claim_params.c` is two combined lines short of the gate and still
about 294 blackbox lines short. That is why it stays ahead of files
with a higher focus score. `worker_pool.c` cannot be cleared by
blackbox. It is last.

## Done: Test 74 blob

**Status.** Done on 2026-12-31. `tests/test_74_blob.sh` is 1.0.4.
`tests/lib/blob_coverage.sh` is 1.0.0. The run was 39/39 in 2.691s.
Page: [`test_74_blob.md`](/docs/H/tests/test_74_blob.md).

Config: [`hydrogen_test_74_sqlite.json`](/elements/001-hydrogen/hydrogen/tests/configs/hydrogen_test_74_sqlite.json).
WebServer port 15750. `AutoMigration` true.
`PAYLOAD:acuranzo+courses+argent`. `Scripting` is the Test 46 block
with `DefaultDatabase` `Acuranzo`. Stores `mail` and `share` share one
root. `ProbeMinBytes` is still 1048576. The mail store enables
`SignedUploads` for `image/png` and `UrlImport` for `http` and `https`,
allowlists `www.w3.org` and `example.com`, denylists `example.com`, and
accepts `image/png`. The share store leaves both off. The empty
`WriteRoles` process inherits those objects. Its only assertion is
still JWT PUT 403.

What the new cases proved:

- `GET /api/blob/mail/usage` is cell 0, at least one file, plaintext
  bytes at least the 3MF size, and no `quota_bytes`. There is no
  `BlobCellQuotaQueryRef`. Do not invent one.
- `GET /api/system/appconfig` returns 200 text. `dumpAppConfig` is not
  called at startup. The handler strips a fixed prefix from every log
  line, so the body contains tails such as `t.HostAllowlist: www.w3.org`
  rather than the full key. That strip is existing behavior.
- `Blob.Exercise` is cloned from `Api.Echo` with `sqlite3` `readfile()`
  while the server is up. The Lua file lives under `DIAG_TEST_DIR` so
  Test 98 does not scan it. `scripts.options` lists both `mail` and
  `share`. `PRAGMA busy_timeout` prints the timeout. The seed helper
  keeps the last line, which is the count. Conduit has no inline
  `source` field. The body is
  `{"script":"Blob.Exercise","params":{},"wait":true,"timeout_seconds":15}`.
- One signed token, ttl 120, max_bytes 2000000, single use,
  `content_type` `image/png`. POST is 405. Empty PUT is 400
  `empty_body`. Text declared as `image/png` is 415. `sample.png` is
  200 or 201. The second PUT is 409. The 400 and 415 must not consume
  the token.
- `H.blob.fetch` of the W3C PNG
  `http://www.w3.org/assets/logos/w3c-2025-transitional/w3c-72x48.png`
  follows one redirect to the https URL, stores 1848 bytes, sniffs
  `image/png`, and GET matches the PNG magic. `example.net` and
  `example.com` are `host_denied` and do not connect. `http://127.0.0.1/`
  is `ssrf_blocked`. `file:///etc/hostname` is `invalid_url`.
  `https://www.w3.org/` is `unsupported_media_type`. The same PNG URL
  on `share` is `url_import_disabled`.

Two product bugs were fixed. Do not revert them to make an old
assertion pass.

- `PUT /api/blob/upload/{token}` never reached `blob_signed_handle`.
  The web server forwarded a PUT only when `blob_api_object_put_url`
  was true, and that predicate is an object hex path. Anything else
  got HTTP 400 and `<html><body>Method not supported</body></html>`.
  POST always uses `get_endpoint_for_url`, which is why POST 405
  already worked. `blob_api_signed_put_url` now forwards
  `/api/blob/upload/{token}`. Object puts stay on
  `blob_api_object_put_url`. Probe, usage, info, and reconcile stay
  rejected. Unity: `blob_token_test_accept`.
- A literal private address was classified only inside DNS resolve,
  and an allowlist miss returned first. With an allowlist set,
  `http://127.0.0.1/` was `host_denied` while a decimal IP was already
  `ssrf_blocked`. `blob_url_literal_denied` rejects a literal private
  address before the allowlist. A public address that is simply absent
  from the allowlist stays `host_denied`. Unity: `blob_url_test_ssrf`.

`blob_url_fetch.c`, `blob_signed_http.c`, `blob_quota.c`,
`config_blobs_url.c`, and `scripting_api_blob_upload.c` were the reason
for Test 74. Re-measure them before writing more blob tests. The quota
query path stays uncovered on purpose. `config_blobs_url.c` load
rejection of a bad scheme is still a useful operator case if
`add_coverage.sh` shows the validators. Put that on an existing config
test. Do not add a test number.

## 1. Done: Test 42 back-channel logout

**Status.** Done on 2026-12-31. `tests/test_42_oidc_rp.sh` is 2.6.0.
`tests/lib/oidc_rp_helpers_backchannel.sh` is 1.0.0. The mock signs
the token at `POST /realms/test/_test/logout-token`. `mkt` passed
(360 dead functions). `mka` passed and skipped payload generation
because `payloads/payload.tar.br.enc` was already present. Test 42
was 96/96 in 29.538s on `hydrogen_coverage`. The three new cases
passed: HTTP 400 `invalid_request`, HTTP 200 with an empty body and
`Cache-Control: no-store`, and HTTP 400 `error_description`
`replayed_jti`. Unity `oidc_rp_backchannel_test_logout` stayed 21/21.

One product bug was fixed. A logout can be the first OIDC RP request.
`oidc_rp_backchannel_handle` now calls `oidc_rp_runtime_lazy_init()`
before `oidc_rp_backchannel_process`. Without that call the discovery
cache is missing and a valid token is HTTP 400 `discovery_unavailable`.
Init failure is HTTP 500 `oidc_internal_error`. `process()` is
unchanged, so the Unity fetch-failure case still expects 400
`discovery_unavailable`.

`extras/add_coverage.sh api/auth/oidc_rp/oidc_rp_backchannel.c` after
that Unity run and this Test 42 run: unit 71%, blackbox 59%, combined
82%. The file is over the 75% gate. The blackbox figure is this Test
42 run only. `mkt` had cleared the suite `.gcda`. Lines still missing
from both:

- Path and form decode: 43, 52, 96, 97, 103.
- Payload decode: 181, 182, 186, 187, 195, 196, 208, 209.
- Accept failures not hit by either suite: 271, 274, 279–286,
  290–292, 310, 311, 315–318, 330–333, 348–351, 383–386.
- `sid` revoke through QueryRefs 19 and the account-revoke miss:
  469–480, 493–497. Unknown-`sid` and query errors: 522, 523, 526,
  527, 532, 533. This item used an unknown `sub` only.
- Empty token, JWKS failure, and jti-hash failure: 572, 573, 598,
  599, 606–608.
- HTTP buffer, content type, empty form, runtime-init failure, and
  the 503 response: 646, 650, 655, 661, 662, 669–672, 680.
- Ingress falling through to account proxy: 698. That is item 2.

**Why first.** `oidc_rp_backchannel.c` was 443 blackbox lines short, the
largest remaining file. Account proxy and back-channel share
`oidc_rp_ingress_handle` in that file, so this item also opens the
door for item 2.

**Script.** [`test_42_oidc_rp.sh`](/elements/001-hydrogen/hydrogen/tests/test_42_oidc_rp.sh)
is 992 lines. New cases go in a new helper under `tests/lib/`, sourced
after `setup_test_environment`. The mock is
[`tests/lib/mock_keycloak/server.js`](/elements/001-hydrogen/hydrogen/tests/lib/mock_keycloak/server.js).
It already signs RS256 tokens and exposes `POST /realms/test/_test/set-mode`.

**Turn on.** `OIDC_RP.Providers[].BackchannelLogout.Enabled`. Defaults
when the object is present: path `/api/auth/oidc/backchannel-logout`,
`JtiTtlSeconds` 3600, `MaxClockSkewSeconds` 60. The feature stays off
when `Enabled` is absent. No Bearer token. The body is form field
`logout_token`.

**Day-to-day cases.**

- A body that is not a logout token is 400. This is the request an IdP
  misconfiguration actually sends.
- One valid token returns 200, an empty body, and
  `Cache-Control: no-store`.
- The same token again is 400 `replayed_jti`.

A valid token is RS256 with the mock's `kid`. Claims: `iss` matches the
provider issuer, `aud` contains the client id, `iat` is inside the
clock skew, `jti` is present, `events` contains the object key
`http://schemas.openid.net/event/backchannel-logout`, and `sub` or
`sid` is present. `nonce` must be absent. Add a mock route that mints
this token. Do not hand-build a signature in the shell.

**Database.** Success records the SHA-256 hex of `jti` through
QueryRef #207 and can sweep with #208. The files are
[`acuranzo_1563.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1563.lua)
and
[`acuranzo_1564.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1564.lua).
They are written and have not been applied to an owner database. Do
not apply them. If Test 42's private database uses `AutoMigration` and
the embedded payload already contains those files, the test copy
picking them up is existing behavior. If the payload does not contain
them, a correct token returns 503 `temporarily_unavailable`. That
result means the archive is stale. Stop and ask before regenerating
the payload.

**Do not.** Require all eight engines for this item. One engine that
already completes the Test 42 login is enough. Do not lower clock-skew
checks to make a stale fixture pass.

## 2. Done: Test 42 account proxy and H.idp.request

**Status.** Done on 2026-12-31. `tests/lib/oidc_rp_helpers_backchannel.sh`
is 1.1.0 (720 lines). The orchestrator stayed 2.6.0. No C file changed,
so `mkt` and `mkp` were not run. `mks` was 3/3. Test 42 was 104/104 in
37.116s on `hydrogen_coverage`. The new cases passed: HTTP 200 with
the upstream `account` body, `Cache-Control: no-store`, and one mock
hit; HTTP 403 `path_not_allowed` for a path outside the list and for
a path containing `..`, with the hit count unchanged; `Idp.Exercise`
returned the same upstream body through `H.set_result_json`. Ingress
fall-through at `oidc_rp_backchannel.c` line 698 ran 9 times.
Unity `oidc_rp_account_test_proxy` stayed 8/8.

`extras/add_coverage.sh` after that Unity run and this Test 42 run:

- `oidc_rp_account.c`: unit 48%, blackbox 60%, combined 67%. The file
  has more than 100 lines, so the gate is 75%. Still short.
- `scripting_api_idp.c`: unit 0%, blackbox 41%, combined 41%. There is
  no Unity test. The gate for 87 lines is 50%. Still short.
- `scripting_session.c`: blackbox 48%. The Unity note for this file
  was not refreshed, so the combined figure is not the suite number.
  The 18:13 baseline was 74.5%. `scripting_session_jwt_hash` was hit.
  Its function body was not among the lines uncovered in both files.

The blackbox figure is this Test 42 run plus whatever `.gcda` the
coverage binary already had. It is not Test 89.

Lines still missing from both on `oidc_rp_account.c`:

- `claims_post` overflow: 65.
- Zero HTTP status that is not a timeout: 87, 90.
- Request rejects and store failures: 129, 134, 135, 143–145, 169,
  170, 181–183, 188–190, 195–200, 216, 232, 233. Expired access is
  173, 174. That is item 3. Timeout from `ensure_access` is 177, 178.
- HTTP errors this item did not send: 269, 273, 277–280, 284–288,
  296–303, 307–311, 316–321, 327–331, 334–339, 356, 357, 360, 361,
  365–377.

Lines still missing from both on `scripting_api_idp.c`:

- `H_lua_idp_push_error`: 20–27. The success return does not call it.
- Optional `query` and `timeout`: 43–48.
- Proxy off and no session: 51, 52, 56, 57.
- Empty JSON body: 75–78.
- Error code map: 84–111. Missing `H` table: 118, 119.

**Files.** `oidc_rp_account.c` (about 259 blackbox lines missing),
`scripting_api_idp.c` (about 78), and the `scripting_session_jwt_hash`
path inside `scripting_session.c` (the file was 2 combined lines short
of the gate and about 84 blackbox lines missing).

**Turn on.** `IdpTokens.Store` true, or there is nothing to send.
`AccountProxy.Enabled` true and `AllowedPaths` non-empty. The proxy
returns not-configured when the flag is off. `H.idp.request` calls
`oidc_rp_account_request` with the trusted session hash. A client
cannot supply that hash.

**Day-to-day cases.**

- After the existing callback has stored a token, one allowed path
  returns the upstream status and body.
- A path outside `AllowedPaths`, or a path with `..`, is rejected and
  does not call the IdP.
- One named script, seeded the way Test 74 seeds `Blob.Exercise`,
  calls `H.idp.request` and returns the same result through
  `H.set_result_json`. Options do not need blob stores. The script
  reads the global `params`. It does not get an inline `source` field.

Use the mock for the upstream response. Do not point the proxy at a
host outside the test.

## 3. Done: Test 42 refresh

**Status.** Done on 2026-12-31. `tests/lib/oidc_rp_helpers_backchannel.sh`
is 1.2.0 (881 lines). The orchestrator stayed 2.6.0. No C file
changed, so `mkt` and `mkp` were not run. `mks` was 3/3. `node --check`
passed on the mock. Test 42 was 107/107 in 38.122s on
`hydrogen_coverage`. The new cases passed: a refresh token the mock
did not issue is HTTP 400 `invalid_grant`; after `access_exp_unix`
was set to 1, the proxy returned HTTP 200 with `token` `refreshed`,
one new account hit, and one accepted refresh grant; with the mock
forced to `invalid_grant`, the same proxy returned HTTP 409
`idp_session_expired` and the account hit count did not move.
`client_credentials` stayed HTTP 400 `unsupported_grant_type`.

`extras/add_coverage.sh` after this Test 42 run. The Unity notes are
the `.gcda` already on disk, not a fresh Unity suite. This is not
Test 89.

- `oidc_rp_token.c`: unit 2%, blackbox 72%, combined 72%. The file
  has more than 100 lines, so the gate is 75%. Still short on this
  measurement. No Unity test calls `oidc_rp_refresh_tokens`. The
  refresh success path and the `invalid_grant` path ran. Lines still
  missing from both notes, inside that function: 484, 487, 490,
  498–502, 505–506, 510–511, 524–528, 530–532, 535–537, 543,
  552–554, 558–560, 571, 575–577. Those are a missing client, the
  client-secret-post branch, transport and HTTP 500, a 4xx that is
  not `invalid_grant`, a body with no access token, and
  `refresh_expires_in`. Earlier lines in the same file that this run
  did not hit: 65–66, 70–71, 83–85, 140–144, 164–166, 174–176,
  204–205, 224–229, 276, 284, 297, 303, 328–331, 333–337, 369–373,
  378–382, 411, 419, 426, 429, 432, 435, 442.
- `oidc_rp_account.c`: unit 48%, blackbox 62%, combined 70%. The gate
  is 75%. Still short. Lines 173–174 and the HTTP 409 mapping ran.
  They are not in the missing list. Still missing: 65, 87, 90, 129,
  134–135, 143–145, 169–170, 177–178, 181–183, 188–190, 195–200, 216,
  232–233, 269, 273, 277–280, 284–288, 296–301, 303, 307–311,
  316–321, 327–331, 334–339, 356–357, 360–361, 367–368, 372–377.
- `oidc_rp_idp_access.c` is not in the baseline table. This
  measurement: unit 24%, blackbox 50%, combined 53%.
  `oidc_rp_idp_refresh_won` returned success and expired. The missing
  lines are login failures, the refresh hook, a lost claim, and
  revoke.
- `scripting_api_idp.c` combined stayed 41%. The gate for 87 lines is
  50%. This item did not add a path through it.

**File.** `oidc_rp_refresh_tokens` in `oidc_rp_token.c` was entirely
uncovered by blackbox (the file was about 148 blackbox lines missing).
Test 45 refreshes as the IdP. That is a different function.

**Mock gap.** `handleTokenPost` rejects every `grant_type` other than
`authorization_code`, and the success bundle omits `refresh_token`.
The comment in the mock that says Hydrogen does not consume a refresh
token is stale. `oidc_rp_idp_capture` stores `refresh_token` when the
token response includes one. Keep the existing assertion that
`client_credentials` is `unsupported_grant_type`. Accept
`grant_type=refresh_token` only for a refresh token the mock itself
issued, and return a new access token plus `expires_in`.

**Case.** Complete the login so the row has a refresh token. Move that
row's access expiry into the past. Call the account proxy from item 2
again. The proxy must succeed with the new access token. An
`invalid_grant` from the mock must surface as an expired IdP session,
not as a 200 with the old token.

Do not sleep for `expires_in`. Update the stored expiry.

## 4. Test 42 post-login hook and one callback failure

**Status.** Ready. Item 3 is done. Use the same helper. Do not add a
`source` line. Do not start this item in the same conversation that
closed item 3.

**Files.** `oidc_rp_callback_hook.c` (about 175 blackbox lines missing)
and one more outcome in `oidc_rp_callback.c` (about 145 missing).
`tests/lib/oidc_rp_helpers_callback_errors.sh` already drives several
callback failures through `/_test/set-mode`. Read it before adding
another mode.

**Hook.** `OIDC_RP.Providers[].PostLoginHook` runs only when that
provider sets `QueryRef` or `Script`. It runs after roles and before
the session JWT is minted. A deny redirects with
`oidc_error=post_login_failed`. `OnFailure` `continue` still mints.
`RequireEmailVerified` defaults true and skips the hook when the ID
token is not verified. Pick one real deny and one continue. A named
script is preferable to a new QueryRef. Do not add a migration.

**Callback.** Add one failure the current helper does not already
cover and that a real IdP produces. Do not add a second test for a
mode `/_test/set-mode` already exercises.

## 5. Test 47 MCP uploads, elicitation, and bind

**Status.** Not started.

**Why here.** `mcp_bind.c` was 390 blackbox lines short,
`mcp_uploads.c` about 260, and `scripting_api_mcp_uploads.c` about 152.
Together they are the largest cluster outside OIDC.

**Script.** [`test_47_mcp.sh`](/elements/001-hydrogen/hydrogen/tests/test_47_mcp.sh)
is 947 lines. Use a helper. SQLite only. Do not require the other
seven engines. WebServer ports are 15470–15478 and MCP ports are
1548x. Do not move them.

**Current initialize.** Protocol `2025-06-18` and
`"capabilities":{}`. That never enters URL elicitation.

**Elicitation.** Set `Elicitation.UrlMode.Enabled`. Initialize with
protocol `2025-11-25` and `capabilities.elicitation.url` as an object.
A tool result that contains `_mcp_url_elicitation` must be rewritten
to JSON-RPC `-32042`. With the flag off, or with the old protocol,
`H.mcp.elicit_url` returns nil and `elicitation_unavailable`.

**Upload target.** `H.mcp.upload_target` returns nil and
`files_disabled` until `Extensions.Files.Enabled`. After the flag is
on it mints through `SignedUploads`, so the SQLite config needs one
blob store with `SignedUploads.Enabled`. The mint path is the same
one Test 74 now covers over REST. Here the caller is MCP. Assert the
returned path is `PUT /api/blob/upload/{token}` and that a PUT of a
small PNG without a session JWT stores the bytes. Reuse the Test 74
rules: empty body does not consume the token, a non-PNG is 415, a
second PUT is 409.

**Bind.** `mcp_bind_wanted` stays false unless the MCP config has
`OidcAccountQueryRef` greater than 0, `OidcProvisionOnFirstUse`,
`ConnectionPolicyQueryRef` greater than 0, or the named database
connection has `claim_param_count` greater than 0. Test 47 currently
uses a Hydrogen JWT and sets none of those. Turn on one of them and
complete one initialize that either binds the account or refuses it
with the real 403 `connection_denied` body. A SQL failure is 503
`auth_backend_unavailable`. Do not fall through to the OIDC linker
when `OidcAccountQueryRef` is set. That is the bug this case is for.

## 6. Test 53 or Test 55 claim mismatch

**Status.** Not started.

**File.** `claim_params.c` was two combined lines short of 75% and
about 294 blackbox lines missing. Tests 52–55 never set `ClaimParams`.
Either authenticated batch script can host the case.
[`test_53_conduit_auth_queries.sh`](/elements/001-hydrogen/hydrogen/tests/test_53_conduit_auth_queries.sh)
is 569 lines.
[`test_55_conduit_alt_queries.sh`](/elements/001-hydrogen/hydrogen/tests/test_55_conduit_alt_queries.sh)
is 731 lines. Prefer 53 unless 55's override path is the one
`add_coverage.sh` shows as uncovered.

**Case.** One `ClaimParams` entry maps a query parameter to a JWT
claim. v1 compares integers. Send a batch where that parameter does
not match the claim. The refused item is HTTP 403, error
`Authenticated parameter mismatch`, code `auth_param_mismatch`. A
missing required claim is 400 `missing_auth_param`. A sibling item in
the same batch is not executed. Its error text is
`Batch not executed`.

One mismatched item is the case operators hit. After it passes, run
`add_coverage.sh`. Add the missing-claim request only when the file is
still short of the gate or the blackbox percentage still needs those
lines. Do not add a claim query. The check is local to the JWT.

`scripting_session.c` also logs this mismatch. If item 2 did not clear
that file, a script invoke that trips the same `ClaimParams` entry is
the blackbox path. Conduit script invoke is Test 46. Extend 46 only
when 53's HTTP batch does not reach the session check.

## 7. Test 17 API launch No-Go

**Status.** Not started.

**File.** `launch_api.c` was 17 combined lines short of the gate and
about 48 blackbox lines missing. The uncovered block is the readiness
decision: API disabled, prefix missing or not starting with `/`, JWT
secret missing, JWT shorter than 32 bytes when a strong secret is
required, and an OIDC store or IdP feature left half-configured.

**Script.** [`test_17_startup_shutdown.sh`](/elements/001-hydrogen/hydrogen/tests/test_17_startup_shutdown.sh)
is 219 lines. One extra config fits. Copy the existing min config.
Break one check. Assert the log contains the matching `No-Go` line and
the process does not become ready.

Prefer a short `API.JWTSecret` with the strong-secret requirement, or
`OIDC_RP` `StoreBackend` `database` without `Database` and
`StoreEncryptionKey`. Those are the mistakes an operator config
actually contains. The registry-not-running line and the
outside-startup-phase line are not practical here. Leave them.

The half-configured IdP message is
`No-Go:   OIDC IdP token store, account proxy, or back-channel logout is incomplete`.
Use it only for a config that enables one of those features and omits
a required field. A config that leaves them off must still launch.

## 8. Re-measure, then Unity only where blackbox cannot reach

**Status.** Not started. Runs after items 1–7.

Run `extras/add_coverage.sh` on every baseline file. For
`blob_url_fetch.c`, `blob_signed_http.c`, `blob_quota.c`,
`config_blobs_url.c`, and `scripting_api_blob_upload.c`, expect Test 74
to have covered the operator paths. Remaining lines that are allocation
or third-party failures stay uncovered.

`worker_pool.c` was already 61% blackbox. The lines neither suite hit
are allocation failure, `pthread_create` failure, a full queue, and
session-copy failure. The file needs about 20 more combined lines for
Focus 0. Write Unity for a reachable branch that production hits: a
failed job is logged, and an invalid worker count is rejected. Add a
harder failure only when Focus is still non-zero after that. Do not
start with a malloc fault.

Then rebuild `hydrogen_coverage` and run Test 89. The campaign is done
when every baseline file has Focus 0 and blackbox is above 60%. Record
the Test 89 totals in this section. A single script's run is not that
measurement.

## Working log

- 2026-12-31. Test 74 closed at 39/39, version 1.0.4. Signed PUT
  routing and literal-private SSRF classification were product bugs.
  `mkq`, `mkp`, `mks`, and `mkl` passed. `blob_token_test_accept` was
  6/6. `blob_url_test_ssrf` was 11/11. Items 1–8 were not started.
  Suite-level blackbox was still the 18:12 figure of 55.967%.
- 2026-12-31. This plan was written and linked from the plans index
  and the sitemap. `mkl` passed: 381 files, 3367 links, none missing.
  markdownlint was clean on this file. No source was edited.
- 2026-12-31. Item 3 closed at 107/107, helper 1.2.0, 38.122s.
  Expired access refreshed to `phase11-refreshed-access-token`.
  Forced `invalid_grant` was HTTP 409 `idp_session_expired`. No C
  change. `mks` passed. Suite-level blackbox was still the 18:12
  figure of 55.967%.
