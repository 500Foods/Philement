<!-- markdownlint-disable MD024 -->

# Hydrogen Blob Cells and Blob Authorization

**Date:** 2026-12-29 (PCT)
**Author:** Amaranth (for Andrew)
**Status:** Complete 2026-12-30. Phases 0–6 are closed. Phase 1 remains packet handed over: `acuranzo_1535.lua` through `acuranzo_1543.lua`, caller-facing QueryRefs #185–#191. The eight test databases last reported `APPLY = 1543`. SchemaTool was not run. Phase 5 is Andrew's live report for t-amanapada. Phase 6 docs are in the blob and configuration pages. Suite `20261230_001321_346757160_3876132` is 8,637 pass and 1 fail. Andrew fixed that Test 90 failure. The 00:48:35 re-run is 2/2. The orchestrator was not re-run. Blob Auth added no migration. The Phase 4 file and QueryRef snapshot is stale. Re-check both on disk before numbering anything else.
**Target:** Hydrogen Blob API, blob storage core, blob registry, Lua `H.blob`. Adoption by amanapada is an appendix.
**Related:** [`SESSION_CLAIMS_COMPLETE.md`](/docs/H/plans/complete/SESSION_CLAIMS_COMPLETE.md), [`SESSION_CLAIMS_SUPPLEMENT_COMPLETE.md`](/docs/H/plans/complete/SESSION_CLAIMS_SUPPLEMENT_COMPLETE.md), [`blob_endpoints.md`](/docs/H/api/blob/blob_endpoints.md), [`blob_operator.md`](/docs/H/api/blob/blob_operator.md)

## Decision

**Decision (Andrew, 2026-12-29 00:05 PCT).** Store blobs in per-cell folders, not in one shared content-addressed store with a table of references. This replaces the earlier proposed `BlobAccessQueryRef` check. The name of the setting is **`BlobCell`**.

Reasons:

- An unused tree's folder is easy to move to slower or cheaper storage.
- Removing a family on request means deleting its folder.
- Per-family storage accounting is simple.
- Cross-family deduplication is not wanted, and duplication within a family is fine.
- Hydrogen stays project-agnostic. Hydrogen knows only a cell number; amanapada decides that the cell is a tree.

**Decision (Andrew, 2026-12-29).**

1. **Separate storage per database.** Each database connection has its own separately configured blob storage root. There is no single-database restriction and no database segment in the path: blobs stay under `<root>/<cell>/`, preserving the existing hash fan-out below the cell. Data that must not collide is configured under different storage paths, and there is no deduplication across databases. The blob registry is scoped to each database connection.
2. **Cell lifecycle deferred.** v1 has no archive, restore, or cell-delete behavior. Per-cell folders make it easy later to move unused trees to slower or cheaper storage, which is one reason for the hierarchy.
3. **Binary quota units.** 500 MB = 500 × 1,048,576 = 524,288,000 bytes. 5 GB = 5 × 1,073,741,824 = 5,368,709,120 bytes. The interface continues to display "MB" and "GB".

## Problem

The Blob API bypasses Conduit. For a valid JWT, it checks the token's database and, for writes and reconciliation, roles. It does not distinguish callers within the same database. In the amanapada isolation test on t-amanapada (2026-12-28), a Family B token fetched Family A document 5008 through `GET /api/blob/media/<sha256>` (HTTP 200), and the probe confirmed that the blob existed.

This plan covers every blob store and every blob type: photos, documents, audio, video, and any other content.

## Current Behavior

Source paths below are relative to `elements/001-hydrogen/hydrogen/`.

### Existing endpoints

All HTTP routes are dispatched together by `src/api/api_service.c` (every path starting with `blob/`) to `handle_blob_request()` in `src/api/blob/blob_http.c`. Routes are parsed by `blob_api_parse()` in `src/api/blob/blob_token.c`.

| Method | Path | Current access | Planned behavior with `BlobCell` |
| --- | --- | --- | --- |
| `GET` | `/api/blob/{store}/{64 hex}` | Any JWT of the database | Read only the caller's cell |
| `GET` | `/api/blob/{store}/{64 hex}/info` | Any JWT of the database | Metadata only from the caller's cell |
| `POST` | `/api/blob/{store}/probe` | Any JWT of the database; `WriteRoles` may register a hit | Probe only the caller's cell |
| `PUT` | `/api/blob/{store}/{64 hex}` | JWT with `WriteRoles`; `Blob-Token` at or above `ProbeMinBytes` | Write only to the caller's cell, subject to quota |
| `POST` | `/api/blob/{store}/reconcile` | JWT with `AdminRoles` | Check only the administrator's own cell |
| — | Lua `H.blob.get`, `H.blob.info`, `H.blob.probe`, `H.blob.put` | Scripts whose options list the store; no `Blob-Token` or `WriteRoles` check | Same cell rules and quota as HTTP |

There is currently no HTTP blob delete, no byte-range request, and no `HEAD` handler. Other methods return 405. There is no `H.blob.reconcile`.

**Public or unauthenticated routes: none.** No unauthenticated Hydrogen route serves blobs. `blob_api_handle_immediate()` and `blob_api_put_first()` both call `extract_and_validate_jwt()`; a missing or invalid JWT returns 401. This plan adds no public blob route.

amanapada's public In Memoriam pages confirm this. The deployed static web root is `/fvl/tnt/t-amanapada/amanapada/web`, separate from the blob root `/fvl/tnt/t-amanapada/amanapada-blobs`; no symlinks were found from the web root. The public ingress route serves static folders including `memoriam` and `media`. `scripts/build-memoriam.mjs` reads and decrypts a portrait directly from disk during the build and writes an independent `memoriam/.../portrait.png`; public visitors read that copy. The build script itself must be updated to the new layout (see appendix).

### Session claims available to this plan

Session Claims Phase 7 confirmed this on 2026-12-29. That confirmation changed no blob source, migration, or config. `BlobCell` is still not parsed. `src/` does not mention `BlobCell`.

`validate_jwt` deep-copies a JSON object claim named `session` onto `jwt_claims_t.session`. The claims struct owns that object. The pointer is NULL when the token has no object, including every token minted without `ClaimParams`. `blob_api_handle_immediate` and `blob_api_put_first` already hold `jwt.claims` between `extract_and_validate_jwt` and `free_jwt_claims`. They copy `database` and `roles` only. `BlobApiCall` and `BlobUpload` have no session field, so current paths, registry queries, upload tokens, and responses are unchanged. `free_jwt_claims` releases `session`. A later phase that keeps the object past that call must `json_deep_copy` it first. A `session` claim that is not a JSON object is left NULL.

A script or MCP tool invoked with a Hydrogen JWT already stores `user_id`, the database, and that session object in the trusted table in [`scripting_session.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_session.c), keyed by `lua_State`. `scripting_session_export` returns an owned copy. The script cannot change the stored object. A bound job whose session object is NULL is still bound, so a later cell check can fail closed. Orchestrator and webhook jobs are not bound. [`H_lua_blob_snapshot_database`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_blob.c) still stores only the database name. This plan extends that snapshot with a cell taken from the trusted store. It does not read a cell from Lua `params`.

### Existing configuration and disk layout

`Blobs` is a top-level Hydrogen section (`src/config/config_blobs.h`). Each store has `Name`, `Root`, an encryption `Key`, size and concurrency limits, `WriteRoles`, and `AdminRoles`. The existing operator documentation also allows two stores to share a root and a key. For cell-enabled storage, each database has its own separately configured root, as recorded in the decisions above.

On disk, as implemented by `src/blob/blob_path.c` and `src/blob/blob_store.c`:

```text
<Root>/.blob-unlock
<Root>/sha256/<hex 0-1>/<hex 2-3>/<remaining 60 hex>
<Root>/tmp/<uuid>.part
<Root>/quarantine/<...>
```

Files are encrypted with AES-256-GCM. Each file is the plaintext length plus 36 bytes. The encryption authenticates the file header, not the file path, so encrypted files can be moved byte for byte without re-encrypting.

The live amanapada configuration (`/fvl/tnt/t-amanapada/amanapada/hydrogen/hydrogen-amanapada.json`) has one store, `media`, rooted at `/tnt/amanapada-blobs` inside the containers, and one database connection, schema `amanapada`. The web deployment has three replicas and the MCP deployment has one; they share this filesystem.

### Existing registry

Every database keeps metadata in a `blobs` table (Acuranzo 1528). Its primary key is only `id`. It has no cell or store column. QueryRefs 181, 182, and 183 register, get, and list rows. `created` in upload and probe responses comes from inserting this row.

`blob_get()` reads the registry first. If the row exists but the file cannot be loaded, it returns an error (500). `blob_probe()` looks directly at the file. Therefore moving files alone is not enough: a request for another cell's sha would currently produce 500 instead of 404, revealing a difference.

## Goal

1. Optionally place every blob under a cell derived from the caller's validated session.
2. Make the cell itself the authorization boundary for reads, metadata, probes, uploads, and reconciliation.
3. Provide per-cell usage and quota enforcement.
4. Leave deployments without this configuration unchanged.

## Non-Goals

- No cross-cell deduplication and no cross-cell reference counts.
- No public blob route.
- No application concepts in Hydrogen, such as trees, families, or billing plans.
- No per-document permissions within one cell. Every authenticated member of a cell can read that cell's blobs, as members of one database can today.
- No override that lets a request choose another cell.
- No cross-database deduplication.
- No archive, restore, or cell-delete feature in v1 (see Lifecycle).

## Design

### 1. Configuration

Put `BlobCell` in **`Databases.Connections.<Name>`**, next to `ClaimParams` and `RequiredAuthParams`, parsed in `src/config/config_databases.c`. This is the location Andrew preferred and matches the 2026-12-28 decision that blob protection applies per database to every store and every blob type. A per-store setting would let one forgotten store remain unprotected.

Example for amanapada:

```json
{
  "Databases": {
    "Connections": [
      {
        "Name": "AMANAPADA",
        "ClaimParams": {
          "ACCOUNT_ID": "user_id",
          "TREE_ID": "session.tree_id"
        },
        "RequiredAuthParams": ["ACCOUNT_ID", "TREE_ID"],
        "SessionClaimsQueryRef": 184,
        "BlobCell": "tree_id",
        "BlobCellQuotaQueryRef": 190
      }
    ]
  },
  "Blobs": {
    "Enabled": true,
    "Stores": [
      {
        "Name": "media",
        "Root": "/tnt/amanapada-blobs"
      }
    ]
  }
}
```

The example omits the existing connection and encryption fields. The query number 190 is illustrative; numbering is listed below.

| Key | Location | Meaning |
| --- | --- | --- |
| `BlobCell` | `Databases.Connections.<Name>` | Name of one key in the token's `session` object. `"tree_id"` resolves `session.tree_id`. This differs from `ClaimParams`, whose values are full paths such as `session.tree_id`. Accept only a plain identifier; reject `"session.tree_id"` as a configuration error rather than guessing. |
| `BlobCellQuotaQueryRef` | `Databases.Connections.<Name>` | Optional internal query that returns the current quota for a cell. Requires `BlobCell`. |

Validation:

- `BlobCell` requires `ClaimParams` on the same database, so every mint path already runs Get Session Claims. No change is needed to the condition that mints session claims.
- `BlobCell` applies to all stores available to that database.
- **Decision (Andrew, 2026-12-29).** Multiple databases may run on one Hydrogen instance. Each database connection uses its own separately configured blob storage root, and every request and registry operation uses the storage and registry of the token's database. Data that must not collide does not belong in the same storage path. The path contains no database segment: `<root>/<cell>/<sha...>`. There is no deduplication across databases.
- When `BlobCell` is unset, keep existing paths, registry queries, upload tokens, and responses exactly as they are.

### 2. Layout and cell resolution

```text
<Root>/.blob-unlock
<Root>/<cell>/sha256/<hex 0-1>/<hex 2-3>/<remaining 60 hex>
<Root>/<cell>/tmp/<uuid>.part
<Root>/<cell>/quarantine/<...>
```

For amanapada, a blob of tree 1 moves from `<Root>/sha256/ab/cd/<rest>` to `<Root>/1/sha256/ab/cd/<rest>`.

- Resolve the cell only from the validated JWT selected by the token's own `database` claim. The object is already on `jwt.claims->session` at the two HTTP call sites, and on the trusted Lua store for a script or MCP job. See [Session claims available to this plan](#session-claims-available-to-this-plan). Never read it from the URL, query string, headers, request body, or a Lua argument.
- The value must be a JSON integer under the same rules as `SESSION_CLAIMS_COMPLETE.md`. A missing claim, null, 0, string, boolean, float, array, or object returns the existing security error: **403** `{"error":"Authenticated parameter mismatch","code":"auth_param_mismatch"}`. Log at `LOG_LEVEL_ALERT` with the store, account, and claim name, never the claimed value or blob content.
- Also reject negative values and values outside the range accepted for the cell directory and registry (positive 32-bit integer) with the same security error, because this value becomes a path. Render the directory name as a canonical decimal number.
- Check the claim before reading any blob metadata or touching the filesystem. For uploads, check it in `blob_api_put_first()` before buffering the body, and save the resolved cell and user id in `BlobUpload`, which currently saves only database, roles, and upload-token data.
- Carry a cell context through `blob_get()`, `blob_probe()`, `blob_put()`, and `blob_reconcile()`. A per-request copy of the store settings can point a request at `<Root>/<cell>`, but the unlock check and free-space check must continue to use the actual store root. Do not mutate the shared global store configuration.
- Create a cell directory on its first upload. A read or probe of a cell that does not exist yet returns not found and creates nothing.
- Refuse symlinks for cell directories and their subdirectories. Startup sweeps expired temp files in each active cell as well as the legacy locations.
- One unlock file remains at `<Root>/.blob-unlock`, and all cells use the same store key.
- There is no fallback from a cell to the old flat layout.

### 3. Registry per cell

Create a separate Acuranzo table, proposed **`blob_cell_objects`**, in each database connection's own database and schema, with primary key `(store, cell_id, id)` and columns `byte_len`, `content_type`, and the usual creation fields. Create a small **`blob_cell_locks`** table in the same database, primary key `cell_id`, holding only the per-cell lock lease used to serialize uploads and quota checks.

Because each database connection has its own registry tables, two databases can use the same store name, cell number, and sha without colliding. Hydrogen always runs registry and lock queries against the connection named by the validated token's `database` claim, as it does for the existing registry. There is no shared cross-database registry.

These tables do not track references between cells or between databases. Each row belongs to one physical copy in one store and one cell of that database.

Leave the existing `blobs` table and QueryRefs 181–183 unchanged for deployments without `BlobCell`. Add internal queries for the new tables. Phase 0 re-checked the disk on 2026-12-29: the highest file was `acuranzo_1534.lua` (QueryRef #184), and #185–#199 were free. Phase 1 wrote the band below the same day. The next free file is `acuranzo_1544.lua`. The next caller-facing QueryRef is #192. Re-check both before writing another file.

| Migration | QueryRef | Purpose |
| --- | --- | --- |
| `acuranzo_1535.lua`, `acuranzo_1536.lua` | — | Create `blob_cell_objects` and `blob_cell_locks` |
| `acuranzo_1537.lua` | #185 | Register cell blob |
| `acuranzo_1538.lua` | #186 | Get cell blob |
| `acuranzo_1539.lua` | #187 | List cell blobs |
| `acuranzo_1540.lua` | #188 | Ensure the cell lock row |
| `acuranzo_1541.lua` | #189 | Acquire or extend the cell lock |
| `acuranzo_1542.lua` | #190 | Release the cell lock |
| `acuranzo_1543.lua` | #191 | Read the cell lock |

The application's quota query is supplied by the application under its own QueryRef, for example one of amanapada's application query numbers.

### 4. Authorization by cell

| Request | Caller's own cell has the blob | Blob exists only in another cell | Blob exists nowhere |
| --- | --- | --- | --- |
| `GET /{sha}` | 200, bytes | **404** `{"error":"not found"}` | Same 404 |
| `GET /{sha}/info` | 200, own metadata | **404** `{"error":"not found"}` | Same 404 |
| `POST /probe` | 200; register in own cell if writer | **404**, normal probe-miss body | Same 404 |
| `PUT /{sha}` | Keep existing own file | Store an independent copy in own cell | Store in own cell |

Use **404, not 403**, for a blob that exists only in another cell. The response must be the same as for a blob that does not exist, so it does not reveal existence. The probe-miss body still contains the requested id and length and, at or above `ProbeMinBytes`, the same upload-token fields as any other miss.

If the caller's registry row exists but its file is missing, return 404 and log the inconsistency internally. Genuine I/O errors and bad encryption tags remain server errors, logged as today.

Reconcile lists only the calling administrator's cell. It must not list the whole database registry, which would expose other cells' ids.

Lua: extend `H_lua_blob_snapshot_database()` in `src/scripting/scripting_api_blob.c` with a trusted cell context taken from the verified session carried with the script job. That store is already filled for a Hydrogen JWT. Export it with `scripting_session_export`. See [Session claims available to this plan](#session-claims-available-to-this-plan). Do not trust a cell supplied in mutable Lua `params`. Verify during implementation that clients cannot supply or replace `_hydrogen`. A Lua call on a cell-enabled database without a valid session cell fails with the security error. Unlike ordinary Lua queries, there is no unrestricted unscoped read for scripts without a session; background jobs have no exception.

Future masquerade tokens, described in `SESSION_CLAIMS_COMPLETE.md`, carry the target account's session claims. Blob enforcement therefore applies unchanged.

### 5. Uploads

- Write to `<Root>/<cell>/sha256/...` and register the row for that store and cell.
- Uploading the same sha again within the same cell keeps one file and returns `created: false`, once the file and registry row both exist.
- Uploading the same sha from another cell writes an independent encrypted file and a separate registry row, with `created: true` for that cell.
- Preserve existing `WriteRoles`, `MaxBytes`, `MinFreeBytes`, and hash checks. Keep `MaxConcurrent` per store.
- For cell-enabled databases, include the database and cell in the signed `Blob-Token` text. A token issued in one cell then cannot be used in another. Even if such a token were accepted, the upload would still go only to the caller's own cell. Unconfigured databases keep the current token format.
- Add `Cache-Control: private, no-store` to cell-enabled blob responses so shared proxies do not cache private content.

### 6. Usage and quotas

Add two optional ways to read usage:

- **`GET /api/blob/{store}/usage`**: returns usage of the caller's own cell in that store. Does not accept a cell from the request.
- **Lua `H.blob.usage(store)`**: same result for the script's own cell.

Response:

```json
{
  "store": "media",
  "cell": 1,
  "files": 169,
  "bytes": 41574188,
  "stored_bytes": 41580272,
  "quota_bytes": 524288000
}
```

The numbers above illustrate the current amanapada data with a proposed Free quota. In the response:

- `files`: number of published object files.
- `bytes`: sum of plaintext bytes (`stored length - 36`). This is the quota measure.
- `stored_bytes`: sum of encrypted file sizes.
- `quota_bytes`: omitted when no quota is configured.

Calculate usage by walking the cell's `sha256/` directory, which is also the way to recover if a file was published but its registry write failed. Use 64-bit counters: 5 GB exceeds a signed 32-bit integer. The current store has no per-file delete, so objects that are no longer referenced by application records still count until the cell is deleted.

**Recommended enforcement: Hydrogen enforces the quota on every upload, using the current limit returned by an internal query.** `BlobCellQuotaQueryRef` receives the cell id and returns one row with the allowed plaintext bytes. The query runs in the token's database. The application still decides the limits.

Why:

- A client can call the Blob API directly, so an application-only pre-check cannot enforce a hard limit.
- A quota claim in the JWT can be stale after a purchase or a plan change until renewal or revocation. The query sees the change immediately.
- Both HTTP and Lua uploads pass through `blob_put()`, giving one enforcement point.
- Hydrogen remains generic: the query returns only a number.

The application may still call the usage endpoint before uploading to show a friendly warning. That pre-check is advisory.

Enforcement rules:

1. Acquire the cell lock. Validate the plaintext, hash, and existing size limits.
2. If the same healthy blob already exists in this cell, allow the duplicate upload without adding bytes, even if the cell is at or over quota. Still register a missing registry row if needed.
3. Otherwise compute usage across **all stores of that database** for that cell and add the new plaintext size. If the result exceeds the quota, return **507** `{"error":"quota exceeded","code":"blob_cell_quota_exceeded"}` and write nothing. A result exactly equal to the quota is allowed.
4. Publish the file and registry row, then release the lock.

If a quota query is configured and it fails or returns an invalid value, fail closed and do not store the blob. A quota of 0 from the query is valid and allows no new bytes; it is a limit, not a session claim. If `BlobCellQuotaQueryRef` is unset, there is no quota beyond the existing limits. Lowering a quota below current usage blocks further new uploads but does not delete files or block reads.

**Decision (Andrew, 2026-12-29).** Quota units are binary, which is the more generous choice. amanapada returns the total for Free (**500 MB** = 500 × 1,048,576 = **524,288,000 bytes**), Family Intro Package (**5 GB** = 5 × 1,073,741,824 = **5,368,709,120 bytes**), plus **5,368,709,120 bytes** per storage add-on. Display values in these binary units but keep the labels **"MB"** and **"GB"**. The pricing page describes media storage as photos, video, audio, and documents, so one total covers all blob types.

### 7. Lifecycle

**Decision (Andrew, 2026-12-29).** Deferred. Per-cell folders make it easy to move an unused tree to slower or cheaper storage, and make removing a family as simple as removing its folder. This is one of the reasons for the folder hierarchy. v1 implements no archive, restore, or cell-delete behavior: there is no "archived" response and no read-through to an archive. The details will be decided when they are needed.

### 8. Concurrency for uploads

amanapada runs several Hydrogen replicas on one shared filesystem. The existing in-flight counter in `src/blob/blob_core.c` limits concurrency only within one process. The per-cell lease in that database's `blob_cell_locks` serializes uploads, writing probes, and quota checks across replicas. The upload returns its database connection to the pool and does filesystem work between queries, so the lease is a row that stays held across that gap.

**Decision (Andrew, 2026-12-29).** `blob_cell_locks` has three columns:

| Column | Type | Meaning |
| --- | --- | --- |
| `cell_id` | `${INTEGER}` | Primary key. One row per cell in that database. |
| `owner` | `${VARCHAR_100}`, nullable | Uuid text of the holder. |
| `expires_unix` | `${INTEGER_BIG}`, nullable | Unix seconds. A null or elapsed value is free to take. |

- Acquire is one conditional `UPDATE` that sets `owner` and `expires_unix` when `owner` is null, already this holder, or `expires_unix` is at or before now. `affected_rows` 1 means the lease is held. `affected_rows` 0 means busy. A missing row is inserted, and a primary-key conflict means another replica created it. Either way the `UPDATE` is retried.
- The same `UPDATE` extends a lease the holder already owns. The lease lasts 30 seconds.
- Release clears `owner` and `expires_unix` only when `owner` still matches.
- Publish re-reads `owner`. An expired lease that another replica has taken does not publish.
- A request retries the acquire for up to 2 seconds. It then returns the existing blob busy response: **503** `{"error":"busy"}`. There is no new error code.

## Backward Compatibility

- No `BlobCell`: unchanged blob behavior.
- Existing tokens without `session` receive the security error after `BlobCell` is enabled. Enable session claims first, and require users to sign in again or renew before enabling cells.
- Existing registry tables and QueryRefs 181–183 remain for databases without cells.
- Enabling cells on a store that already contains blobs requires the offline migration below. There is no dual-read period.

## Phases

| Phase | Scope | Effort | Status |
| --- | --- | --- | --- |
| 0 | Baseline and numbering | Easy | Complete 2026-12-29 |
| 1 | Acuranzo cell registry and locks | Medium | Packet handed over 2026-12-29 |
| 2 | Configuration and cell paths | Medium | Complete 2026-12-29 |
| 3 | Cell enforcement for HTTP and Lua | Medium | Complete 2026-12-29 |
| 4 | Usage and quotas | Medium | Complete 2026-12-29 |
| 5 | amanapada preparation and migration | Medium | Complete 2026-12-30, owner report |
| 6 | Docs and full regression | Easy | Complete 2026-12-30 |

How a phase runs: [`/docs/PLANNING.md`](/docs/PLANNING.md). Each phase waits for approval before source edits.

## Phase 0 — Baseline

**Goal.** Record a green baseline and confirm implementation details.

**Entry gate.** Andrew has reviewed this plan.

**Work items.**

- [x] Re-check the next free Acuranzo migration files and QueryRefs.
- [x] Run the baseline blob tests.
- [x] Confirm a cross-engine implementation for the per-cell lock lease, and confirm that Lua `_hydrogen` context cannot be forged by a client.

**Done means.** Baseline results and confirmed details are recorded.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_74_blob.sh`, `tests/test_31_migrations.sh`.

**Status.** Complete 2026-12-29. No source, migration, or config change. Next file is `acuranzo_1535.lua`. Next caller-facing QueryRef is #185. Variance: Test 10 served every Unity executable from cache and executed none.

**Accomplished.**

- On disk, the highest Acuranzo file is `acuranzo_1534.lua` (Get Session Claims, caller-facing QueryRef #184). #185–#199 are unused. `acuranzo_1532.lua` and `acuranzo_1533.lua` store their migration numbers in `query_ref` and do not take a small QueryRef. The table in [Registry per cell](#3-registry-per-cell) is still the next band.
- Andrew confirmed the lease in [Concurrency for uploads](#8-concurrency-for-uploads): `cell_id`, `owner`, `expires_unix`; a 30-second lease the holder may extend; 2 seconds of retries, then **503** `{"error":"busy"}`.
- A client cannot supply `_hydrogen`. `POST /api/conduit/script` rejects `params._hydrogen`, then writes the JWT claims. An MCP tool argument named `_hydrogen` is rejected, and the parent table is copied. `scripting_submit_in_session` copies the trusted session from `scripting_session_export`. The script can change the Lua-visible `params._hydrogen` copy. It cannot change the C table. Orchestrator and webhook jobs are unbound. The webhook path rejects a params string that contains `"_hydrogen"`.
- `H_lua_blob_snapshot_database` still reads `_hydrogen.database` from the params JSON at inject time, before the chunk runs. A later write to `params._hydrogen` does not move that snapshot. A child tool's params JSON is built from the Lua table, so the visible database string in the child can differ from the trusted session. Cell enforcement reads `scripting_session_export`.
- Test 31, version 1.15.0, run `test_31_20261229_162332_620217682_952413`: 5297 pass, 0 fail, 159.214s. 5296 validations, all cached, 0 failed. 3 designs, 662 migrations.
- Test 10, version 3.5.0, run `test_10_20261229_162612_453717398_1020069`: harness 4/4, 13.577s. Cached result 13,492/13,492 unit tests, 0 failing, 1,432 executables, 0 executed. Coverage 77.823% (63,682/81,829 lines, 466/467 files).
- Test 74, version 1.0.2, run `test_74_20261229_162626_246599590_1023835`: 22/22, 2.168s.

**Lessons learned.**

- Test 10 reports a green cache without re-running binaries when every executable is already cached. That is a valid no-change baseline. A later phase that edits C has to rebuild, or the cache is not evidence for the new code.
- The cell has to come from `scripting_session_export`. The JSON snapshot is the visible copy, and a child job can be given a different `_hydrogen.database` string in that copy.
- `expires_unix` is `${INTEGER_BIG}` so the comparison is the same on every engine. `${TIMESTAMP_TZ}` is text on SQLite, `datetime(3)` on MySQL and MariaDB, and `timestamptz` on PostgreSQL.

**Handoff.**

- Phase 1 adds `blob_cell_objects`, `blob_cell_locks`, and their internal queries. Re-check the next free file and QueryRef on disk before writing. Prepare the packet. Do not apply it.
- Table creates stay `acuranzo_1535.lua` and `acuranzo_1536.lua`. Register, get, and list stay #185–#187. Lock queries start at `acuranzo_1540.lua` and #188: ensure the row, conditional acquire-or-extend, release when `owner` matches, and read `owner` before publish.
- The lease lasts 30 seconds. The holder extends it with the same conditional `UPDATE`. A request retries for up to 2 seconds, then returns **503** `{"error":"busy"}`.
- Cell checks read the trusted session. Do not read a cell from Lua `params` or from the JSON snapshot. An unbound job on a cell-enabled database fails closed.
- Leave the existing `blobs` table and QueryRefs 181–183 unchanged.

## Phase 1 — Acuranzo Cell Registry and Locks

**Goal.** Add reversible migrations for per-cell metadata and locks.

**Entry gate.** Phase 0 complete.

**Work items.**

- [x] Add `blob_cell_objects`, `blob_cell_locks`, and their internal queries for every supported database engine.
- [x] Update `elements/002-helium/acuranzo/README.md`.

**Done means.** Migrations apply and reverse cleanly; existing blob tables are unchanged.

**Exit gate.** `tests/test_31_migrations.sh`, engine migration tests `test_32` through `test_39`, `tests/test_98_luacheck.sh`.

**Status.** Packet handed over 2026-12-29. Exit gate green. Files `acuranzo_1535.lua` through `acuranzo_1543.lua`. Caller-facing QueryRefs #185 Register Cell Blob, #186 Get Cell Blob, #187 List Cell Blobs, #188 Ensure Cell Lock, #189 Acquire Cell Lock, #190 Release Cell Lock, and #191 Read Cell Lock. The seven query rows are `TYPE_INTERNAL_SQL`. The eight test databases report `AVAIL = LOAD = APPLY = 1543`. SchemaTool and SchemaHelper were not run. This phase is complete when Andrew reports the apply on the databases he owns. Variance: tests 32–39 log `Test Migration disabled` and skip the reverse phase. Reverse SQL is in the files. A live reverse was not run.

**Accomplished.**

- `acuranzo_1535.lua` creates `blob_cell_objects` with primary key `(store, cell_id, id)`, columns `byte_len` and `content_type`, and `${COMMON_CREATE}`. `store` is `${VARCHAR_100}`. `BLOBS_NAME_MAX` is 32 and there is no `${VARCHAR_32}`. The summary records the 1–32 character store-name rule. There is no `CHECK`. Reverse is `DROP_CHECK` then `DROP TABLE`, after 1539, 1538, and 1537.
- `acuranzo_1536.lua` creates `blob_cell_locks` with only `cell_id` `${INTEGER}` primary key, nullable `owner` `${VARCHAR_100}`, and nullable `expires_unix` `${INTEGER_BIG}`. There is no `${COMMON_CREATE}`. Reverse is `DROP_CHECK` then `DROP TABLE`, after 1543, 1542, 1541, and 1540.
- `acuranzo_1537.lua` is QueryRef #185, insert-if-absent on `(store, cell_id, id)`, same engine split as `acuranzo_1529.lua`. A conflict does not update `content_type` or `created_at`. Binds `STORE`, `CELL_ID`, `ID`, `BYTE_LEN`, and `CONTENT_TYPE` once each. Inner queue `QTC_SLOW`.
- `acuranzo_1538.lua` is QueryRef #186. It returns `id`, `byte_len`, `content_type`, and `created_at` for one store, cell, and id. `acuranzo_1539.lua` is QueryRef #187. It returns `id` and `byte_len` for one store and cell, ordered by `id`. Both use inner queue `QTC_MEDIUM`.
- `acuranzo_1540.lua` is QueryRef #188. It inserts `cell_id` with `owner` and `expires_unix` null when the row is absent. A duplicate is success. `acuranzo_1541.lua` is QueryRef #189. It does not insert. One source `SELECT` binds `CELL_ID`, `OWNER`, `EXPIRES_UNIX`, and `NOW_UNIX` once, and the `UPDATE` or `MERGE` copies those aliases. `TRIM` is on `OWNER` only. `acuranzo_1542.lua` is QueryRef #190. It clears `owner` and `expires_unix` when `owner` still matches. `acuranzo_1543.lua` is QueryRef #191. It returns `owner` and `expires_unix` for one `cell_id`. Lock queries use inner queue `QTC_MEDIUM`.
- The existing `blobs` table and QueryRefs 181–183 are unchanged. `acuranzo_1528.lua` was not edited.
- `elements/002-helium/scripts/migration_index.sh` rewrote the Acuranzo table. Totals are 468 files, 2785 statements, 468 diagram cells. 1535 and 1536 are 6 statements with a diagram. 1537–1543 are 4 statements each.
- Payload regenerated with `payloads/payload-generate.sh`. `hydrogen_coverage` was deleted and rebuilt with the coverage target so the archive was embedded once. Tests 32–39 used that binary.
- Test 98, version 1.1.1, run `test_98_20261229_170444_744723479_1129830`: 2 pass, 0 fail, 9.886s. 756 Lua files.
- Test 31, version 1.15.0, run `test_31_20261229_170444_737362986_1129823`: 5369 pass, 0 fail, 131.310s. 3 designs, 671 migrations, 5368 combinations.
- Engine tests, each 6 pass and 0 fail, and each log `APPLY = 1543`: PostgreSQL 1.1.2 `test_32_20261229_170742_182382733_1261257` in 4.779s, MySQL 1.1.2 `test_33_20261229_170742_188153096_1261262` in 7.912s, SQLite 1.1.2 `test_34_20261229_170742_214734194_1261277` in 4.082s, DB2 1.1.2 `test_35_20261229_170742_230810370_1261300` in 11.572s, MariaDB 1.1.2 `test_36_20261229_170742_305661870_1261327` in 16.913s, Firebird 1.4.2 `test_37_20261229_170742_319399764_1261361` in 6.506s, YugabyteDB 1.1.1 `test_38_20261229_170742_402403806_1261400` in 12.628s, MSSQL 1.0.2 `test_39_20261229_170742_376191986_1261401` in 8.025s. YugabyteDB applied 9 migrations in 10.719s and did not run a second cycle.

**Lessons learned.**

- The parameter binder stores each name once. On engines that use `?`, a repeated `:NAME` becomes two placeholders and one bound value. Acquire, register, and ensure put each name in one source `SELECT`.
- `TRIM` belongs on `OWNER` only. `CAST AS char(100)` can pad, and a later string compare of the holder has to match. Store, id, and content type keep the casts from `acuranzo_1529.lua`.
- MySQL and MariaDB report changed rows. A second extend in the same unix second can report `affected_rows` 0 while this holder still owns the lease. Read QueryRef #191 before treating 0 as busy.
- Test 31 lints the outer expanded migration. `replace_query` stores the inner statement as base64, and a block over 1024 bytes as brotli, so sqruff does not see the acquire or register SQL. A green Test 31 is not proof of that inner DML. The eight live applies are.
- `PAYLOAD_MARKER` is compiled into the binary from `src/globals.h`. A marker count of 3 after one embed is the code copies plus the trailer. The file tail is one marker and the 8-byte size. `embed_payload.sh` appends, so a second embed on an already-embedded binary stacks a payload. Delete the binary and relink, then embed once.
- A cycle under 10 seconds makes tests 32–39 run a second time. The footer time includes both. `mig: 0` counts reverse lines. These configs log `Test Migration disabled` and skip the reverse phase. Apply still reached 1543.
- These migrations are Lua. This project does not use Python to generate them.

**Handoff.**

- Phase 2 waits until Andrew reports the apply on the databases he owns. Do not start it in this sitting.
- The next free file is `acuranzo_1544.lua`. The next caller-facing QueryRef is #192. Re-check both on disk before writing.
- QueryRef #188 inserts the lock row. QueryRef #189 does not. Call #188 first, then retry #189. A missing row updates nothing.
- Phase 4 must not treat a MySQL or MariaDB `affected_rows` of 0 on a same-second extend as busy until QueryRef #191 says another holder owns the row.
- Cell checks read `scripting_session_export`. An unbound job on a cell-enabled database fails closed.
- Leave the existing `blobs` table and QueryRefs 181–183 unchanged.
- `hydrogen`, `hydrogen_debug`, and `hydrogen_release` may still carry the payload from before this packet. The migration tests used `hydrogen_coverage`.

## Phase 2 — Configuration and Cell Paths

**Goal.** Add opt-in configuration and resolve cell paths.

**Entry gate.** Phase 1 complete; `SESSION_CLAIMS_COMPLETE.md` Phases 3–5 complete.

**Work items.**

- [x] Parse and validate `BlobCell` and `BlobCellQuotaQueryRef`.
- [x] Add cell-aware paths for objects, temp files, and quarantine, and per-cell temp sweeping.
- [x] Test path safety and symlinks, and test two databases with separate roots that use the same cell number and sha without colliding.

**Done means.** Paths resolve to the caller's cell when configured and to the existing layout otherwise.

**Exit gate.** `tests/test_10_unity.sh`, `tests/test_74_blob.sh`.

**Status.** Complete 2026-12-29. Exit gate green. Variance: Phase 1 is still packet handed over, and Andrew continued before reporting the apply on the databases he owns. No new migration file and no new QueryRef. The next file is still `acuranzo_1544.lua`. The next caller-facing QueryRef is still #192. SchemaTool was not run. HTTP and Lua do not pass a cell yet, so current call sites and Test 74 stay on the legacy layout.

**Accomplished.**

- `BlobCell` and `BlobCellQuotaQueryRef` are read in `load_database_claim_config` before the absent-key return. `BlobCell` must be a plain identifier, and it requires `ClaimParams`. `BlobCellQuotaQueryRef` requires `BlobCell`, must be a JSON integer from 1 to 999999, and stays 0 when omitted. It is not defaulted to 190. Cleanup frees `blob_cell`. The dump logs the key, the quota, or `BlobCell: off`.
- `blob_cell_object_path`, `blob_cell_temp_path`, and `blob_cell_quarantine_path` prefix a positive cell. Cell 0 is the legacy path. The unlock file stays at `<root>/.blob-unlock`. A missing cell directory is a valid path and is not created. `lstat` refuses a symlink or a non-directory at the cell or at its `sha256`, `tmp`, or quarantine slot.
- `blob_sweep_temp` still sweeps `<root>/tmp` with the old failure rules, then walks immediate children whose names are a canonical positive 32-bit decimal. A missing cell `tmp` is skipped. A refused cell is logged and does not take the store down. `blob_stores_open` still ignores the sweep result.
- `put`, `get`, `probe`, and `reconcile` signatures are unchanged. No payload was regenerated.
- Trial build `mkq` completed in 4m 46s. The dead-function list is 359. The new cell helpers are not on it.
- Unity: `config_databases_test_blob_cell` 5/5, `blob_path_test_cell` 3/3, `blob_store_test_cell_sweep` 4/4, `config_databases_test_claim_config` 45/45.
- Test 91, version 3.2.0, run `test_91_20261229_174402_643522827_1385506`: 2 pass, 0 fail, 162.755s. 2,366 files.
- Test 10, version 3.5.0, run `test_10_20261229_174716_844714343_1396185`: harness 1438 pass, 0 fail, 97.894s. 13,504/13,504 unit tests. 0 cached. 1,435 executables ran.
- Test 74, version 1.0.2, run `test_74_20261229_174704_261504270_1395203`: 22 pass, 0 fail, 4.269s. The binary was `hydrogen`.

**Lessons learned.**

- The claim loader returned before optional keys that sit beside `ClaimParams`. Read `BlobCell` before that return, or a connection that sets only the new key is accepted and stored as off.
- Cell 0 wrappers call the new path functions. That keeps them in the hydrogen link and leaves every current caller on the old layout.
- `lstat` is the symlink check. A symlink to a real directory is refused, and the sweep does not open it, so a `.part` in the target stays.
- A missing cell `tmp` is success. A missing legacy `tmp` is still failure, and that failure returns before the cell walk.
- `BlobCellQuotaQueryRef` has no default. 190 is Release Cell Lock. The accepted range is 1..999999, the same bound as `SessionClaimsQueryRef`.
- `mkt` deletes `hydrogen_*`. Test 74 then uses `./hydrogen`.
- `-Wwrite-strings` rejects a string literal assigned to `connection_name`. The Unity fixture uses a `char` array. Cleanup does not free that field.

**Handoff.**

- Phase 3 passes the resolved cell into the new path functions. Do not mutate the shared store `Root`. Unlock and free-space checks stay on the real root. One unlock file serves every cell.
- Create the cell directory on the first upload only. A read or probe of a missing cell returns not found and creates nothing. There is no fallback from a cell path to the flat layout.
- Check the claim before metadata or filesystem work. For uploads, check in `blob_api_put_first()` before buffering, and save the cell and user id on `BlobUpload`.
- Read the cell from `scripting_session_export`. Do not trust the JSON copy of `params._hydrogen`. An unbound job on a cell-enabled database fails closed.
- A missing, null, zero, string, boolean, float, array, object, negative, or out-of-range cell is 403 `{"error":"Authenticated parameter mismatch","code":"auth_param_mismatch"}`. Log at `LOG_LEVEL_ALERT` with the store, account, and claim name. Do not log the claimed value or the blob content.
- The directory name is the canonical decimal of a positive 32-bit integer, from 1 through 2147483647.
- The MySQL and MariaDB same-second `affected_rows` of 0 stays a Phase 4 rule. Read QueryRef #191 before treating 0 as busy.
- `configuration.md` does not list these keys. Phase 6 owns that page. `lua_api.md` still says per-cell storage is not enabled, which remains true until Phase 3 passes a cell.
- Do not default `BlobCellQuotaQueryRef`. Do not assign file 1544 or QueryRef #192 unless a later phase needs them, and re-check the disk first. Do not run SchemaTool. Phase 1 is still waiting on Andrew's apply report.

## Phase 3 — Cell Enforcement

**Goal.** Enforce cells on every blob entry point.

**Entry gate.** Phase 2 complete.

**Work items.**

- [x] Carry validated claims through immediate HTTP requests and buffered uploads.
- [x] Enforce cells for GET, info, probe, PUT, reconcile, and all Lua `H.blob` functions.
- [x] Return identical 404 responses for another cell's blob and a nonexistent blob.
- [x] Return the session-claims security error for a missing or invalid cell claim.
- [x] Bind upload tokens to database and cell; make `created` reflect the caller's cell.

**Done means.** Two cells are isolated in both directions for photos, documents, and audio; unconfigured stores pass existing tests.

**Exit gate.** `tests/test_74_blob.sh`, `tests/test_10_unity.sh`, `tests/test_43_scripting.sh`, `tests/test_11_leaks_like_a_sieve.sh`, `tests/test_91_cppcheck.sh`.

**Status.** Complete 2026-12-29. Exit gate green. Variance: Phase 1 is still packet handed over, and Andrew has not reported the apply on the databases he owns. No new migration file and no new QueryRef. The next file is still `acuranzo_1544.lua`. The next caller-facing QueryRef is still #192. SchemaTool was not run. No payload was regenerated. `configuration.md` and `lua_api.md` were left for Phase 6.

**Accomplished.**

- HTTP resolves the cell from `jwt.claims->session` while that session is alive. `blob_api_put_first` does it before buffering and stores the cell and user id on `BlobUpload`. A missing store stays 404. A method that is not allowed stays 405. A down store still resolves the cell, so a bad claim is 403 before 503. The denial body is `{"error":"Authenticated parameter mismatch","code":"auth_param_mismatch"}`.
- GET, info, probe, PUT, and reconcile pass the cell. Lua `H.blob` put, probe, get, and info call `H_lua_blob_select_cell`, which reads `scripting_session_export`. An unbound job on a cell-enabled database returns `Authenticated parameter mismatch`. A bound job uses the trusted database. Cell 0 and an unset `BlobCell` call `blob_put`, `blob_probe`, `blob_get`, `blob_reconcile`, `blob_register_row`, and the legacy token sign and accept.
- A positive cell uses `<root>/<cell>/` for objects, temp, and quarantine. The directory is created on the first accepted upload. A read or probe of a missing cell returns not found and creates nothing. Symlinks are refused. Unlock and free-space checks stay on the real store root. The shared `BlobStoreConfig` is not mutated.
- Registry queries switch only when the cell is positive: #185 register, #186 get, #187 list. QueryRefs 181–183 stay the cell-0 path. `created` follows `affected_rows`: a same-cell duplicate is false, and the same sha in another cell is an independent file and true. A cell row whose file is missing is 404. A legacy get of a bad tag stays 500.
- Another cell's blob and a missing blob both return 404 `{"error":"not found"}`. A cell-enabled response queues `Cache-Control: private, no-store`. A cell token's canonical text includes the database and the cell. A cell-0 token keeps the existing text.
- Unity covers two-cell isolation for a PNG (`image/png`), a PDF (`application/pdf`), and a WAV body (`application/octet-stream`), plus the claim rules, the token binding, the identical 404 bodies, and the Lua trusted-database path. `blob_cell_test_session` 3/3, `blob_core_test_cell` 3/3, `blob_token_test_cell` 2/2, `blob_http_test_cell` 2/2, `scripting_api_blob_test_cell` 4/4.
- Trial build `mkq` completed in 2m 58s. The dead-function list is 359 of 3654. The only blob names on it are `blob_repo_set_executor`, `blob_repo_set_hooks`, `blob_set_free_space_fn`, and `blob_set_inflight_hook`.
- Test 74, version 1.0.2, run `test_74_20261229_184534_421631899_1754400`: 22 pass, 0 fail, 2.061s, binary `hydrogen_debug`.
- Test 10, version 3.5.0, run `test_10_20261229_184536_553675220_1755113`: harness 1443 pass, 0 fail, 85.130s. 13,518/13,518 unit tests. 0 cached. 1,440 executables ran. Unity coverage 77.821% (64,006/82,248 lines, 467/468 files).
- Test 43, version 2.10.0, run `test_43_20261229_184701_883342769_1798941`: 55 pass, 0 fail, 19.280s. 16/16 engine variants. Binary `hydrogen_debug`.
- Test 11, version 4.3.0, run `test_11_20261229_184721_557675050_1754354`: 6 pass, 0 fail, 0.597s. Direct leaks 0. Indirect leaks 0.
- Test 91, version 3.2.0, run `test_91_20261229_184515_352408951_1751069`: 2 pass, 0 fail, 8.295s. 2,372 files.

**Lessons learned.**

- A JSON integer from 1 through 2147483647 is a ready cell. The log check has to reject some other value, such as the string `424242`, and then assert that text is absent from the alert. The alert names the store, the account, and the claim.
- Calling only the `*_in` functions drops `blob_put`, `blob_get`, `blob_probe`, `blob_reconcile`, `blob_register_row`, `blob_api_token_sign`, and `blob_api_token_accept` from the hydrogen link. The cell-0 branch has to call those wrappers. The dead count returned to 359.
- `snprintf` of a `PATH_MAX` root plus a suffix into a `PATH_MAX` buffer fails `-Werror=format-truncation`. `blob_join` is the path builder.
- `scripting_session_export` takes `const lua_State *`. `H_lua_blob_select_cell` has to match, or cppcheck reports `constParameterPointer`.
- Once `hydrogen_debug` exists, `find_hydrogen_binary` selects it ahead of `./hydrogen`. Test 74 on that binary stayed 22/22.
- A probe-miss token is unstable across a one-second boundary. The identity test raises `ProbeMinBytes` above the body so the miss has no token field.

**Handoff.**

- Phase 4 adds the usage endpoint and the Lua usage function, and enforces `BlobCellQuotaQueryRef` on uploads, including concurrent uploads. Do not default that ref. 190 is Release Cell Lock.
- The lease is still the Phase 0 decision: call #188, then retry #189; 30 seconds; the holder may extend; 2 seconds, then 503 `{"error":"busy"}`. On MySQL and MariaDB, read #191 before treating a same-second `affected_rows` of 0 as busy.
- Re-check the next file and QueryRef on disk before writing. They are `acuranzo_1544.lua` and #192 until something else lands. Do not run SchemaTool. Phase 1 is still waiting on Andrew's apply report.
- `docs/H/core/subsystems/scripting/lua_api.md` still says `H.blob` does not read `session`, that a configured `ClaimParams` object does not change these calls, and that per-cell storage is not enabled. Those three claims are now false when `BlobCell` is set. Phase 6 owns that page and `configuration.md`.
- Keep the cell-0 branches calling the legacy wrappers. The dead-function list stays 359. Do not add the four blob names above to `tests/.static-baseline.txt`.
- Unlock and free-space checks stay on the real root. One unlock file serves every cell. Create the cell directory on the first accepted upload only.

## Phase 4 — Usage and Quotas

**Goal.** Report usage and enforce optional quotas.

**Entry gate.** Phase 3 complete.

**Work items.**

- [x] Add the usage endpoint and Lua usage function.
- [x] Enforce `BlobCellQuotaQueryRef` in shared upload code, including concurrent uploads.
- [x] Test binary quota values and "MB"/"GB" display.
- [x] Test duplicate uploads, exact quota, quota exceeded, query failure, and values above 2 GiB.

**Done means.** No HTTP or Lua upload can exceed a configured quota.

**Exit gate.** `tests/test_74_blob.sh`, `tests/test_10_unity.sh`, `tests/test_11_leaks_like_a_sieve.sh`.

**Status.** Complete 2026-12-29. Exit gate green. Variance: Phase 1 is still packet handed over, and Andrew has not reported the apply on the databases he owns. No new migration file and no new QueryRef. The next file is still `acuranzo_1544.lua`. The next caller-facing QueryRef is still #192. SchemaTool was not run. No payload was regenerated. `configuration.md` and `lua_api.md` were left for Phase 6.

**Accomplished.**

- `GET /api/blob/{store}/usage` and `H.blob.usage` report the caller's own cell. The path does not accept a cell. Any JWT of the database may call it. The JSON fields are `store`, `cell`, `files`, `bytes`, `stored_bytes`, and, when a quota is configured, `quota_bytes`. `quota` is added only when the byte count is an exact binary unit: `0` is `0 MB`, an exact multiple of 1,073,741,824 at or above 1 GiB is `N GB`, and any other exact multiple of 1,048,576 is `N MB`. `500 MB` is 524,288,000 bytes. `5 GB` is 5,368,709,120 bytes.
- `bytes` is the plaintext sum (stored length minus 36) and is the quota measure. The walk uses the cell's `sha256/` tree, skips a regular file shorter than 36 bytes, and refuses a symlink. A missing cell directory is zero usage. Cell 0 walks `<root>/sha256`, omits `quota_bytes`, and does not take a lock.
- The operator quota query is not a Helium migration. It binds `INTEGER` `CELL_ID` once and returns one JSON row whose integer column is `quota_bytes`. Zero is valid and allows no new bytes. A value above `INT32_MAX` is valid. Zero rows, multiple rows, a missing column, a non-integer, or a negative value is `BLOB_STATUS_ERROR` (HTTP 500). An unset ref, a NULL connection, or cell 0 means there is no quota. A ref outside 1..999999 is an error. 190 stays Release Cell Lock.
- Every cell upload takes the lease (#188 ensure, #189 acquire, #191 read-back, #190 release) before the cell directory is created. The lease is 30 seconds. The holder may extend. `blob_cell_lock_wait_sec` is 2. After that the upload returns 503 `{"error":"busy"}`. A same-second `affected_rows` of 0 is held when #191 still names this owner. A confirm read with zero or multiple rows is an error. A one-row null or different owner is busy. A writer probe takes the same lease. A non-writer probe does not.
- A healthy existing file is a duplicate. It is allowed at or over quota, including quota 0, and it does not call the quota query, so a missing registry row can still be healed. New bytes are refused with 507 `{"error":"quota exceeded","code":"blob_cell_quota_exceeded"}` and nothing is written. A failed quota query also writes nothing. Usage sums every store of this process for that cell and counts each root once.
- Unity `blob_quota_test_enforce` is 9/9. It covers the labels, the usage JSON, an exact quota, quota 0, a duplicate over quota, six invalid query results, 5,368,709,120 bytes, a busy lease, a same-second extend, a stolen confirm, two roots summed once, and `H.blob.usage`.
- Trial build `mkt` completed in 3m 30s after the new files, and the following `mkq` completed in 2m 58s. The dead-function list is 359 of 3680. The only blob names on it are `blob_repo_set_executor`, `blob_repo_set_hooks`, `blob_set_free_space_fn`, and `blob_set_inflight_hook`.
- Test 74, version 1.0.2, run `test_74_20261229_193629_828168066_2037527`: 22 pass, 0 fail, 2.129s, binary `hydrogen_debug`.
- Test 10, version 3.5.0, run `test_10_20261229_193634_907518653_2038310`: harness 1444 pass, 0 fail, 99.256s. 13,527/13,527 unit tests. 0 cached. 1,441 executables ran. Unity coverage 77.818% (64,373/82,723 lines, 468/469 files).
- Test 11, version 4.3.0, run `test_11_20261229_193819_540039842_2088710`: 6 pass, 0 fail, 0.682s. Direct leaks 0. Indirect leaks 0.
- Test 91, version 3.2.0, run `test_91_20261229_193607_197252492_2032242`: 2 pass, 0 fail, 15.483s. 2,374 files.

**Lessons learned.**

- `H.blob.usage` returns one Lua value. `lua_pcall` with two result slots pads a nil on top, so the table sits at index -2 and `lua_istable` on -1 fails.
- A confirm read of zero or multiple rows has to be an error. Treating every failed owner match as busy hides a bad #191 result behind 503.
- The duplicate check has to run before the quota query. Otherwise a healthy file whose registry row is missing cannot be healed while the query is down.
- `blob_json_int` rejects a value above `INT_MAX`. The quota column is read with `json_integer_value` so 5,368,709,120 stays valid.
- Cell-0 wrappers stay on the hydrogen link. The dead count stayed 359 after the new file.

**Handoff.**

- Phase 5 is the amanapada cutover. It waits for Andrew to approve the maintenance window and for session claims to be enabled on that database. Do not move files. Do not apply migrations.
- The application quota query binds `INTEGER` `CELL_ID` once and returns one row whose integer column is `quota_bytes`. Hydrogen does not ship that query. 190 remains Release Cell Lock. `quota` appears in the usage JSON only for an exact binary MB or GB.
- `docs/H/core/subsystems/scripting/lua_api.md` still says `H.blob` does not read `session`, that a configured `ClaimParams` object does not change these calls, and that per-cell storage is not enabled. Those claims are false when `BlobCell` is set. Phase 6 owns that page, `configuration.md`, `blob_endpoints.md`, `blob_operator.md`, and `test_74_blob.md`. The usage route is recorded in this phase and is not in the design table.
- Keep the cell-0 branches calling the legacy wrappers. The dead-function list is 359 of 3680. Do not add the four blob names above to `tests/.static-baseline.txt`.
- `blob_cell_lock_wait_sec` is the retry window. Production reads the default of 2 seconds. Tests set it to 0.
- Re-check the next file and QueryRef on disk before writing. They are `acuranzo_1544.lua` and #192 until something else lands. Do not run SchemaTool. Phase 1 is still waiting on Andrew's apply report.

## Phase 5 — amanapada Preparation and Migration

**Goal.** Move t-amanapada blobs into cells and prove isolation.

**Entry gate.** Phase 4 complete, and amanapada session claims are enabled. Andrew approves the maintenance window.

**Work items.**

- [x] Perform every step in the appendix.
- [x] Update and run `npm run test:isolation`.

**Done means.** Checksums match, both families can read their own blobs, and cross-family blob tests return 404.

**Exit gate.** Migration manifest verification and `npm run test:isolation`.

**Status.** Complete 2026-12-30 on Andrew's report from the live t-amanapada cutover on 2026-12-29. Migration `019_blob_cells.sql`. Blobs moved to per-tree cells. `BlobCell` is `"tree_id"`. `BlobCellQuotaQueryRef` is 4651. Isolation is 84/84. This agent did not re-run isolation and was not given checksums.

**Accomplished.** The owner reported the cutover. Hydrogen already enforced the cell. No Hydrogen source change belongs to this phase.

**Lessons learned.** The amanapada migration number `019` is not an Acuranzo file number. The plan's earlier isolation note of 98 passed and 2 failed was the pre-cutover expectation. The live result is 84/84. Do not invent a checksum the owner did not give.

**Handoff.** Phase 6 writes the docs. The Acuranzo packet stays handed over. SchemaTool was not run.

## Phase 6 — Docs and Full Regression

**Goal.** Finish documentation and prove nothing else changed.

**Entry gate.** Phase 4 complete; documentation may be written before or alongside Phase 5.

**Work items.**

- [x] Update `docs/H/api/blob/blob_endpoints.md`, `docs/H/api/blob/blob_operator.md`, `docs/H/core/configuration.md`, Lua docs, and `docs/H/tests/test_74_blob.md`.
- [x] Run the full suite.

**Done means.** The full test suite passes and docs describe the feature.

**Exit gate.** `tests/test_00_all.sh`, `tests/test_90_markdownlint.sh`.

**Status.** Complete 2026-12-30. Andrew accepted the suite result after fixing the only failure. Variance: `tests/test_00_all.sh` run `20261230_001321_346757160_3876132` exited 1 with 8,637 pass and 1 fail. The fail was Test 90, 11 issues, all in `OAUTH_21_PLAN.md`. Andrew fixed that file. `tests/test_90_markdownlint.sh` at 2026-12-30 00:48:35 is 2/2, no issues in 398 files. The orchestrator was not re-run.

**Accomplished.** `blob_endpoints.md` documents `GET /api/blob/{store}/usage` and the cell behaviour. `blob_operator.md` documents QueryRefs 181–183, 185–187, and the lease 188–191. `configuration.md` documents `BlobCell` and `BlobCellQuotaQueryRef`. `lua_api.md` documents `H.blob` usage, the mismatch string, and `"quota exceeded"`. `test_74_blob.md` says that config does not set `BlobCell`. In the same suite, Test 10 is 13,541/13,541, Test 11 is 5/5, Test 21 is 11/11, Test 23 is 23/23, Test 26 is 40/40, Test 74 is 21/21, and Test 91 is 1/1. The log has no `free(): invalid pointer`.

**Lessons learned.** A header-only change to `SystemMetrics` does not rebuild `status.o`, because the coverage rule depends on the `.c` file. The old allocator and the new layout abort in `free_system_metrics`. Delete the stale objects and `build/.last_build_timestamp` together. Test 01 otherwise keeps the previous executables. The blob pages had falsely said that `H.blob` does not read `session` and that per-cell storage is not enabled. Those sentences are gone.

**Handoff.** This plan is finished. OAuth 2.1 remains open. Blob Auth added no migration file and no QueryRef. Re-check the next free Acuranzo file and QueryRef on disk. The OAuth plan already names `acuranzo_1544.lua`. Do not add blob function names to `tests/.static-baseline.txt`. The dead-code count after the session-claims helper was 359. `payloads/swagger.json` was not regenerated.

## Appendix — amanapada Migration

Andrew reported this cutover done on t-amanapada on 2026-12-29. The steps below are the plan as written. Scope is **t-amanapada only**. Leave the t-500nodes rollback copy completely untouched: do not move, copy over, delete, reconfigure, or test against its files or database.

### Inventory checked on 2026-12-29

Root: `/fvl/tnt/t-amanapada/amanapada-blobs`.

| Item | Count | Bytes | Action |
| --- | --- | --- | --- |
| `sha256/` encrypted objects | 169 | 41,580,272 | Move to `1/sha256/` |
| `.blob-unlock` | 1 | 59 | Leave at the root |
| `tmp/`, `quarantine/` | 0 | 0 | Nothing to move; recheck at cutover |
| **Total** | **170** | **41,580,331** | |

The 169 object files match the 169 rows in `amanapada.blobs` exactly, with no missing or extra files. Those rows total 41,574,188 plaintext bytes; 169 × 36 bytes of encryption overhead accounts for the difference.

A read-only search of amanapada's database found these hashes in `documents` (104 rows), `notes` (1 row), and `actions` (134 rows). The matching document and note rows belong to tree 1; `actions` is an audit log. Two registry blobs are not referenced by `documents`. Move all 169, including those two, into tree 1, consistent with the stated inventory.

**Fixture.** Family B (tree 9001) currently has **no blob file**. Live document `900001` stores its preview and content inline as `data:text/plain;base64,...` in `file_preview` and `file_data`, and has no blob hash. `tests/isolation/fixture.mjs` creates it that way. The fixture's documents, notes, and memorials contain no blob references. No existing file therefore moves to `9001/`; create a new, distinct Family B blob after cutover.

**Database references.** Confirmed: amanapada stores content identifiers, not filesystem paths. Uploaded documents keep the sha in `collection.amanapada.blobSha256` and `collection.amanapada.previewSha256` (see `docBlobHashes()` in `src/api.js`); note audio similarly stores a blob reference. **No change to `amanapada.documents` or other amanapada application data is needed.** Only Hydrogen's own registry needs the new cell tables described above.

### Prepare before the maintenance window

1. Update `scripts/build-memoriam.mjs`. Its `blobFilePath()` builds `<root>/sha256/...` directly. Pass the memorial's `tree_id` through `exportPortrait()` and `loadPhotoBytes()` and read only `<root>/<tree_id>/sha256/...`. Public copies remain where they are.
2. Update `src/blob-store.js`. The browser Cache API store `amanapada-blobs-v1` and the in-memory object URLs are keyed by blob sha or URL alone, and `fetchBlob()` returns a cached blob before contacting the server. Key and clear these caches by signed-in account and tree, delete the old cache version on upgrade, and clear memory when the account or tree changes. Show a clear message for quota errors.
3. Add amanapada's quota query and the fixture support described below. Prepare the fixture upload so it can run through the authenticated Blob API as Family B.
4. Recheck live counts during the dry run.

### Cutover

1. **Stop writers.** Pause or stop all t-amanapada web and MCP Hydrogen replicas, and pause memorial builds and other jobs that read the blob directory. Record each deployment's replica count. Do not run a rolling deployment that leaves old and new replicas serving different layouts.
2. **Dry-run listing.** Write a manifest, outside the blob root, listing every file: relative source path, destination path, size, owner, mode, and SHA-256 of the encrypted bytes. Expected mapping:
   - `sha256/ab/cd/<rest>` → `1/sha256/ab/cd/<rest>`
   - `.blob-unlock` → unchanged.
   - Any nonempty `tmp/` or `quarantine/` entry is reported and reviewed before proceeding.
   Abort if `1/` or `9001/` already exists, if a symlink or unexpected file exists, or if object files and registry rows disagree.
3. **Backup.** Copy the entire root, preserving ownership and modes, to a timestamped directory such as `/mnt/extra/backups/amanapada-blobs-<timestamp>-pre-cells/`. Use independent copies, not hard links. Verify the backup against the manifest. Back up the Hydrogen registry tables and the configuration separately. Back up the encryption key only through its existing separate backup procedure.
4. **Move.** Create `<root>/1/` with owner `hydrogen:festival` and mode `2775`, then rename the whole `<root>/sha256` directory to `<root>/1/sha256`. Create `<root>/1/tmp` and `<root>/1/quarantine` with the same ownership and mode. Leave `.blob-unlock` in place.
5. **Backfill registry.** Apply the Acuranzo migrations and insert one `blob_cell_objects` row per existing registry row, with store `media` and `cell_id` 1, preserving length, content type, and timestamps. Keep the legacy registry rows until the backup is retired.
6. **Verify checksums.** Run `sha256sum -c` against the manifest mapped to the new paths. Compare file count and total bytes with the manifest, and confirm that `<root>/sha256` no longer contains objects. Once Hydrogen is running, decrypt sample files through authenticated requests and compare their plaintext SHA-256 with their ids.
7. **Enable.** Add `"BlobCell": "tree_id"` and the quota query to the amanapada database connection. Start only enough service for verification, with public traffic still closed if possible. Reconcile must report no problems for cell 1.
8. **Create Family B fixture blobs.** Activate the fixture as the isolation test does and upload a small, unique Family B file through `PUT /api/blob/media/<sha256>` as the Family B owner, producing a file under `<root>/9001/`. Keep document `900001` inline unless a separate change is wanted; the test can store the fixture blob id in its test code. Park the fixture again afterward.
9. **Deploy and test.** Deploy the updated amanapada frontend and memorial build. Users need tokens containing session claims. Run the isolation tests, check a Family A read of document 5008, and confirm a public In Memoriam portrait still loads without signing in.
10. **Reopen** traffic and restore the original replica counts.

Keep the backup and legacy registry until verification is complete and Andrew approves their removal. After that, remove the legacy registry rows that were migrated, so deleting a family later leaves no legacy metadata for it. The backup itself remains subject to normal backup retention.

### Rollback

1. Stop all t-amanapada web and MCP replicas and pause memorial builds again.
2. If any writes occurred after cutover, first make a separate snapshot of the current root and of both registries.
3. Move `<root>/1/sha256` back to `<root>/sha256`. The live cell 1 contains the original files plus any later Family A uploads. Verify original files against the initial manifest.
4. If the moved files are damaged or missing, restore the original `sha256/` from the verified backup copy, then reapply later Family A files from the snapshot.
5. Do **not** merge Family B or other cells into the flat store, because that would make their files readable by every family. Preserve those cells separately and report them for a decision.
6. Restore the legacy registry where needed, and copy later Family A registry rows into the legacy `blobs` table.
7. Remove `BlobCell` and its quota setting, restore the previous frontend and memorial build, restart, verify Family A reads, and reopen.
8. Leave t-500nodes untouched during rollback as well.

### Isolation test changes

Update `tests/isolation/verify-isolation.mjs`, `tests/isolation/fixture.mjs`, and `tests/isolation/README.md`:

- The B→A tests for `GET /api/blob/media/<Family A sha256>` and `POST /api/blob/media/probe` change from leak to **pass**, and must expect **exactly 404**. The current assertions accept any status other than 200, which would let a 500 or 403 pass incorrectly.
- Get the probe's `byte_len` from the registry. The current probe test uses the byte length returned to Family B; after the fix that response is only an error body.
- Add B→A and A→B checks for GET, info, and probe, using Family A's document 5008 and the new Family B blob.
- Add positive checks: each family gets 200 for its own blob.
- Add a missing-claim or invalid-claim check expecting the security error, using a controlled test token.
- Add an upload test on synthetic content: Family B uploading the same bytes as a Family A blob creates its own copy, and deduplicates within Family B. Run this separately so it does not invalidate the cross-family 404 checks.
- The fixture setup creates its blob when missing. Teardown removes only `<root>/9001/`, its cell registry rows, and its fixture data, and never touches `<root>/1/`.

## Working Log

### 2026-12-29 — Phase 0

Andrew opened Blob Auth and confirmed the lease: `cell_id` `${INTEGER}`, `owner` `${VARCHAR_100}`, `expires_unix` `${INTEGER_BIG}`; 30-second lease the holder may extend; 2 seconds of retries, then 503 `{"error":"busy"}`. Disk check: next file `acuranzo_1535.lua`, next caller-facing QueryRef #185. Test 31 `test_31_20261229_162332_620217682_952413` is 5297/5297 in 159.214s. Test 10 `test_10_20261229_162612_453717398_1020069` is harness 4/4 in 13.577s, with 13,492/13,492 unit tests served from cache and 0 binaries executed. Test 74 `test_74_20261229_162626_246599590_1023835` is 22/22 in 2.168s. No source change. Phase 1 is next.

### 2026-12-29 — Phase 1

Packet handed over. Files `acuranzo_1535.lua` through `acuranzo_1543.lua`. QueryRefs #185–#191. No C change. SchemaTool was not run. Test databases report `APPLY = 1543`. Test 98 `test_98_20261229_170444_744723479_1129830` is 2/2 in 9.886s. Test 31 `test_31_20261229_170444_737362986_1129823` is 5369/5369 in 131.310s. Engine tests are 6/6: PostgreSQL `test_32_20261229_170742_182382733_1261257` 4.779s, MySQL `test_33_20261229_170742_188153096_1261262` 7.912s, SQLite `test_34_20261229_170742_214734194_1261277` 4.082s, DB2 `test_35_20261229_170742_230810370_1261300` 11.572s, MariaDB `test_36_20261229_170742_305661870_1261327` 16.913s, Firebird `test_37_20261229_170742_319399764_1261361` 6.506s, YugabyteDB `test_38_20261229_170742_402403806_1261400` 12.628s (9 migrations in 10.719s), MSSQL `test_39_20261229_170742_376191986_1261401` 8.025s. Live reverse was not run. Phase 2 waits on Andrew's apply report. Next file is `acuranzo_1544.lua`. Next caller-facing QueryRef is #192.

### 2026-12-29 — Phase 2

Andrew continued before reporting the owner apply. Phase 1 stays packet handed over. `BlobCell` and `BlobCellQuotaQueryRef` are parsed on the database connection. Cell 0 keeps the legacy paths. A positive cell prefixes object, temp, and quarantine paths. Symlinks are refused. Temp sweep covers canonical cell directories and still sweeps `<root>/tmp`. No new file and no new QueryRef. Test 91 `test_91_20261229_174402_643522827_1385506` is 2/2 in 162.755s. Test 10 `test_10_20261229_174716_844714343_1396185` is 13,504/13,504 in 97.894s, with 0 cached and 1,435 executables run. Test 74 `test_74_20261229_174704_261504270_1395203` is 22/22 in 4.269s on `hydrogen`. Phase 3 has not started.

### 2026-12-29 — Phase 3

HTTP and Lua enforce the cell when `BlobCell` is set. Cell 0 and an unset key stay on the legacy layout. The denial is 403 `{"error":"Authenticated parameter mismatch","code":"auth_param_mismatch"}`. Another cell and a missing blob both return 404 `{"error":"not found"}`. A cell token includes the database and the cell. `created` follows `affected_rows` on #185. No new file and no new QueryRef. SchemaTool was not run. `mkq` is 2m 58s with 359 dead of 3654. Test 91 `test_91_20261229_184515_352408951_1751069` is 2/2 in 8.295s. Test 74 `test_74_20261229_184534_421631899_1754400` is 22/22 in 2.061s on `hydrogen_debug`. Test 10 `test_10_20261229_184536_553675220_1755113` is 13,518/13,518 in 85.130s, with 0 cached and 1,440 executables run. Test 43 `test_43_20261229_184701_883342769_1798941` is 55/55 in 19.280s. Test 11 `test_11_20261229_184721_557675050_1754354` is 6/6 in 0.597s with 0 direct and 0 indirect leaks. Phase 4 has not started.

### 2026-12-29 — Phase 4

`GET /api/blob/{store}/usage` and `H.blob.usage` report the caller's cell. A configured `BlobCellQuotaQueryRef` refuses a new upload over that quota with 507 `{"error":"quota exceeded","code":"blob_cell_quota_exceeded"}`. The operator query binds `CELL_ID` and returns one integer `quota_bytes`. A healthy duplicate is allowed without calling it. Uploads and writer probes hold the #188–#191 lease. No new file and no new QueryRef. SchemaTool was not run. `mkt` is 3m 30s and the following `mkq` is 2m 58s, both 359 dead of 3680. Test 91 `test_91_20261229_193607_197252492_2032242` is 2/2 in 15.483s. Test 74 `test_74_20261229_193629_828168066_2037527` is 22/22 in 2.129s on `hydrogen_debug`. Test 10 `test_10_20261229_193634_907518653_2038310` is 13,527/13,527 in 99.256s, with 0 cached and 1,441 executables run. Test 11 `test_11_20261229_193819_540039842_2088710` is 6/6 in 0.682s with 0 direct and 0 indirect leaks. Phase 5 has not started.

### 2026-12-30 — Phases 5 and 6

Andrew reported Phase 5 live on 2026-12-29: `019_blob_cells.sql`, per-tree cells, `BlobCell: "tree_id"`, `BlobCellQuotaQueryRef: 4651`, isolation 84/84. No checksum was recorded. SchemaTool was not run. Phase 6 updated the five doc pages. Suite `20261230_001321_346757160_3876132` is 8,637/8,638. The one fail was Test 90 on `OAUTH_21_PLAN.md`. Andrew fixed it. Test 90 at 00:48:35 is 2/2. The suite was not started again. The plan is closed.
