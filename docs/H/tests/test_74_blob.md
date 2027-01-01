# Blob REST Blackbox Test

Test: [`test_74_blob.sh`](/elements/001-hydrogen/hydrogen/tests/test_74_blob.sh)

Exercises probe, put, get, info, reconcile, usage, signed upload, and URL import on `/api/blob/{store}/...`. The script header sets `TEST_NAME` to Blob REST, `TEST_ABBR` to BLB, and `TEST_VERSION` to 1.0.4. The later cases live in [`blob_coverage.sh`](/elements/001-hydrogen/hydrogen/tests/lib/blob_coverage.sh).

## What It Does

1. Copies [`hydrodemo.sqlite`](/elements/001-hydrogen/hydrogen/tests/artifacts/database/sqlite/hydrodemo.sqlite) to a private file and creates an archive directory. Hydrogen does not create `Root`.
2. Generates a 32-byte key, base64-encodes it, and exports `HYDROGEN_TEST_BLOB_KEY`.
3. Launches Hydrogen with a runtime copy of [`hydrogen_test_74_sqlite.json`](/elements/001-hydrogen/hydrogen/tests/configs/hydrogen_test_74_sqlite.json). `WebServer.Port` is 15750. `AutoMigration` is true. `Scripting` is enabled with `DefaultDatabase` `Acuranzo`. Two stores, `mail` and `share`, use that one root. `WriteRoles` is `1`. `AdminRoles` is `1`. `ProbeMinBytes` is 1048576. `MinFreeBytes` is 0. The `mail` store enables `SignedUploads` for `image/png` and `UrlImport` for `http` and `https`, with `www.w3.org` and `example.com` allowlisted, `example.com` denylisted, and `image/png` as the only accepted type. `share` leaves both off.
4. Logs in as mailadmin. That account's JWT `roles` claim includes `1`.
5. After reconcile, reads usage, dumps app config, seeds `Blob.Exercise` into the live SQLite copy, and exercises signed upload and URL import through that script.
6. Stops that server and starts a second config on the same port, the same SQLite copy, and the same root, with `WriteRoles` empty.

Group 7 runs in parallel. Test 73 holds WebServer 15730–15738 and MCP 15740–15748.

The config does not set `BlobCell`. Objects stay under `sha256/` at the store root, so usage reports cell 0 and omits `quota_bytes`. Cell isolation and a configured `BlobCellQuotaQueryRef` stay Unity coverage under `tests/unity/src/blob/` and `tests/unity/src/api/blob/`. Configured lease timings, `Blobs.CellLockLeaseSeconds` and `Blobs.CellLockWaitMs`, are covered by `config_blobs_test_load_blobs_config` and `blob_quota_test_enforce`. The design is [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md).

## Cases

| Case | Request | Result |
| --- | --- | --- |
| Missing JWT | `GET /api/blob/mail/{hex}` with no `Authorization` header | 401 |
| Small put | `PUT` of [`sample.png`](/elements/001-hydrogen/hydrogen/tests/artifacts/images/sample.png) (186 KB, under the probe threshold) | 200, `created` true, `content_type` `image/png`, one file under `sha256/` |
| Second put | The same PNG again | 200, `created` false, still one file |
| Get | `GET` of that id | 200 and the original bytes |
| Info | `GET .../info` | One object: `id`, `byte_len`, `content_type`, `created_at` |
| Second store | `PUT` of the same PNG to `share` | 200, `created` false, still one file |
| Probe and large put | `POST /api/blob/mail/probe` for [`3DBenchy.3mf`](/elements/001-hydrogen/hydrogen/tests/artifacts/uploads/3DBenchy.3mf) (2.9 MB), then `PUT` with the returned `Blob-Token` | Probe 404 carries `token`. Put is 200, `created` true, `content_type` `application/zip`. Get returns the original bytes. The archive then has two files |
| Tampered ciphertext | Flip the last byte of the PNG ciphertext, then `GET` | 500, and the body is not the PNG |
| Reconcile | Delete that PNG ciphertext, then `POST /api/blob/mail/reconcile` | 200, one object: the PNG `id`, its `byte_len`, and `problem` `missing`. The 3MF id is absent. One file remains |
| Usage | `GET /api/blob/mail/usage` | 200, `cell` 0, at least one file, plaintext `bytes` at least the 3MF size, no `quota_bytes` |
| App config | `GET /api/system/appconfig` | 200 text. The dump strips a fixed prefix from each line. The surviving tails include the mail signed-upload and URL-import settings |
| Lua usage | `POST /api/conduit/script` for `Blob.Exercise` with `action` `usage` | `status` `completed`, `result.usage.cell` 0 |
| Signed upload | `H.blob.mint_upload_token`, then `PUT /api/blob/upload/{token}` with no session JWT | POST is 405. An empty body is 400 `empty_body` and does not consume the token. Text declared as `image/png` is 415 and does not consume the token. `sample.png` is 200 or 201. A second PUT of that token is 409 |
| URL import | `H.blob.fetch` on `mail` | The W3C PNG over `http` follows one redirect, stores 1848 `image/png` bytes, and GET matches the PNG magic. `example.net` and `example.com` are `host_denied`. `http://127.0.0.1/` is `ssrf_blocked`. `file:///etc/hostname` is `invalid_url`. The W3C HTML page is `unsupported_media_type`. The same PNG URL on `share` is `url_import_disabled` |
| Empty `WriteRoles` | `PUT` of the PNG on the second config | 403, and the file count does not change |

## Prerequisites

- A built Hydrogen binary (`hydrogen`, `hydrogen_debug`, `hydrogen_release`, or `hydrogen_coverage`) under the project root.
- `PAYLOAD_KEY`, `HYDROGEN_DEMO_JWT_KEY`, `HYDROGEN_DEMO_API_KEY`, `HYDROGEN_MAILADMIN_NAME`, and `HYDROGEN_MAILADMIN_PASS`.
- `jq`, `curl`, `openssl`, `sqlite3`, and `sha256sum`.
- Outbound HTTP to `www.w3.org` for the PNG import. The allowlist and denylist cases do not connect.

## Running

```bash
# From the project root (HYDROGEN_ROOT defined)
bash tests/test_74_blob.sh
```

## Related

- Plan: [`BLOB_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md)
- Cells: [`BLOB_AUTH_PLAN.md`](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md)
- Suite index: [`TESTING.md`](/docs/H/tests/TESTING.md)
