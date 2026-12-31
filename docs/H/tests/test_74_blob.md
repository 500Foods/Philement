# Blob REST Blackbox Test

Test: [`test_74_blob.sh`](/elements/001-hydrogen/hydrogen/tests/test_74_blob.sh)

Exercises probe, put, get, info, and reconcile on `/api/blob/{store}/...`. The script header sets `TEST_NAME` to Blob REST, `TEST_ABBR` to BLB, and `TEST_VERSION` to 1.0.2.

## What It Does

1. Copies [`hydrodemo.sqlite`](/elements/001-hydrogen/hydrogen/tests/artifacts/database/sqlite/hydrodemo.sqlite) to a private file and creates an archive directory. Hydrogen does not create `Root`.
2. Generates a 32-byte key, base64-encodes it, and exports `HYDROGEN_TEST_BLOB_KEY`.
3. Launches Hydrogen with a runtime copy of [`hydrogen_test_74_sqlite.json`](/elements/001-hydrogen/hydrogen/tests/configs/hydrogen_test_74_sqlite.json). `WebServer.Port` is 15750. `AutoMigration` is true. Two stores, `mail` and `share`, use that one root. `WriteRoles` is `1`. `AdminRoles` is `1`. `ProbeMinBytes` is 1048576. `MinFreeBytes` is 0.
4. Logs in as mailadmin. That account's JWT `roles` claim includes `1`.
5. Stops that server and starts a second config on the same port, the same SQLite copy, and the same root, with `WriteRoles` empty.

Group 7 runs in parallel. Test 73 holds WebServer 15730–15738 and MCP 15740–15748.

The config does not set `BlobCell`. Objects stay under `sha256/` at the store root. Cell isolation, `GET /api/blob/{store}/usage`, and the quota response are Unity coverage under `tests/unity/src/blob/` and `tests/unity/src/api/blob/`. Configured lease timings, `Blobs.CellLockLeaseSeconds` and `Blobs.CellLockWaitMs`, are covered by `config_blobs_test_load_blobs_config` and `blob_quota_test_enforce`. The design is [BLOB_AUTH_PLAN.md](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md).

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
| Empty `WriteRoles` | `PUT` of the PNG on the second config | 403, and the file count does not change |

## Prerequisites

- A built Hydrogen binary (`hydrogen`, `hydrogen_debug`, `hydrogen_release`, or `hydrogen_coverage`) under the project root.
- `PAYLOAD_KEY`, `HYDROGEN_DEMO_JWT_KEY`, `HYDROGEN_DEMO_API_KEY`, `HYDROGEN_MAILADMIN_NAME`, and `HYDROGEN_MAILADMIN_PASS`.
- `jq`, `curl`, `openssl`, and `sha256sum`.

## Running

```bash
# From the project root (HYDROGEN_ROOT defined)
bash tests/test_74_blob.sh
```

## Related

- Plan: [`BLOB_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md)
- Cells: [`BLOB_AUTH_PLAN.md`](/docs/H/plans/complete/BLOB_AUTH_PLAN_COMPLETE.md)
- Suite index: [`TESTING.md`](/docs/H/tests/TESTING.md)
