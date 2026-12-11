<!-- markdownlint-disable MD024 -->

# Blob Storage Plan

**Date:** 2026-12-08 (PCT)
**Author:** Garnet (for Andrew)
**Status:** Proposed. Phase 0 design locks are **proposed, not approved**. No C, Lua, migration, or test has been written. The agent does not apply migrations.
**Design name:** Blob
**Helium path:** `elements/002-helium/acuranzo/migrations/` (Acuranzo base pack, files in 1527 and up)
**Database:** the Acuranzo database. Two new base tables, `blobs` and `blob_links`. Every Acuranzo-based project gets them. Argent is the first consumer.

## Purpose

Give Hydrogen a content-addressed blob store for files that do not belong in a database column: receipts, invoice PDFs, payroll stubs, statements, uploads. Hydrogen does the file work. The database holds only the reference. The same split as Stalwart: Stalwart writes and reads its message bodies under `/fvl/tnt/<tenant>/.../blobs/<hh>/<hh>/<hash>` and Yugabyte only holds ids and metadata. Yugabyte knows nothing about the files.

Three surfaces, one core:

- **C core** (`src/blob/`): hash, atomic write, verified read, orphan and integrity scans.
- **REST** (`/api/blob/...`): upload, download with ranges, info, link and unlink, status.
- **Lua** (`H.blob.*`): put, get, exists, stat, ref, unref. Lua never needs `Scripting.Sandbox.AllowIo`.

This is **not** an object store, a document-management system, or a replacement for the Acuranzo `documents` table (migration `acuranzo_1010`, base64 `file_data` in the row). `documents` may later point at a blob hash. This plan does not touch it. It is also not Argent's attachment schema. Argent keeps its own `attachments` table and links it to a blob (Phase 7 is the one worked example).

Context that led here: [ARGENT_PLAN.md](/docs/H/plans/ARGENT_PLAN.md) (Phase 9 `attachments` stores base64 in `file_data`, which does not scale), `ARGENT_DESIGN_V2.md` section 2.7, and the Garnet review Q-G4 plus the 2026-12-08 15:35 PCT addendum (Andrew: Hydrogen owns blob I/O, Acuranzo owns the schema, Argent only links).

## How To Use This Document

- Work **one phase at a time**, top to bottom. One phase per conversation. See [PLANNING.md](/docs/PLANNING.md).
- Do not start a phase until the previous phase Status is complete and its Exit gate is green.
- Each phase has one **Done means** line, which is the testable state.
- Mark work items `[x]` only after that item's verification passed. Defer with `[~]` plus one line and the phase it moves to.
- After each phase: fill Status, append the Working Log, stop for review.
- **Never apply a migration.** Prepare it, run Test 31 and Test 98, and hand it to Andrew. He applies and reports. See [Who applies](#who-applies).
- Build aliases: `zsh -ic 'mkq'` (ordinary C), `mkt` (new or removed `src/` files, clean configure), `mku <base>`, `mkp`, `mka` (after Lua or Helium edits), `mks`, `mkl`. See [INSTRUCTIONS.md](/docs/H/INSTRUCTIONS.md).
- No new `static` function in `src/`. Unity tests are one file per function ([TESTING_UNITY.md](/docs/H/tests/TESTING_UNITY.md)). Blackbox scripts are `tests/test_NN_*.sh` ([TESTING.md](/docs/H/tests/TESTING.md)). Do not increment `TEST_COUNTER` in blackbox scripts.
- Never log blob bytes, bearer tokens, or JWTs. Hashes and sizes are fine to log.

## Phases

Effort is the size of the phase. Easy, medium, or hard. Day counts are one focused implementer, rough.

| Phase | Status | Effort | Days |
| --- | --- | --- | --- |
| 0 Design lock and open questions | Proposed. Not approved | Easy | 0.5 |
| 1 Acuranzo schema: lookups, `blobs`, `blob_links`, QueryRefs | Not started | Medium | 1.5 |
| 2 Config and the filesystem core (no database) | Not started | Medium | 2 |
| 3 Store service: put, get, exists, ref, unref with the database | Not started | Medium | 1.5 |
| 4 REST endpoints, streaming, ranges, swagger, Test 74 | Not started | Hard | 3 |
| 5 Lua `H.blob.*`, script opt-in, Lua tests | Not started | Medium | 1.5 |
| 6 Verify, orphan scan, GC, status, maintenance script | Not started | Medium | 2 |
| 7 Argent example, operations hand-off, docs, close | Not started | Easy | 1 |

Rough total: **11 to 13 working days**, about 8 conversations, plus Garnet's operations work in Phase 7 (about half a day, not coding). Phases 1 and 2 are independent and can run in either order. Phase 4 is the risk: Hydrogen's API helpers buffer the whole POST body (limit 10 MiB), so large uploads need their own streaming path.

## Locked decisions (proposed)

### Where things live

| Thing | Location |
| --- | --- |
| Blob bytes | `<Root>/<hh>/<hh>/<sha256>` where `<hh><hh>` are the first four hex characters of the hash. Two-level fan-out, same as Stalwart. Example: `/fvl/tnt/t-500foods/argent-data/blobs/ab/cd/abcd...` |
| Temp files | `<Root>/tmp/<uuid>.part`, same filesystem as the final path so `rename` is atomic |
| Quarantine | `<Root>/quarantine/<sha256>.<utc-timestamp>` for a file that fails its hash check. Never deleted by Hydrogen |
| Metadata | Acuranzo `blobs` (one row per hash) and `blob_links` (who uses it) |
| Code | `src/blob/` core, `src/api/blob/` swagger surface and handlers, `src/scripting/scripting_api_blob.c`, `src/config/config_blobs.c` |

`<Root>` is configured per store. In the Argent pod the tenant share is mounted at `/tnt` (subPath `tnt/t-500foods`), so the Argent store root is `/tnt/argent-data/blobs`, which is `/fvl/tnt/t-500foods/argent-data/blobs` on the Vultr File System share. Do not use `/tnt/argent`, which is the web client root. Pod-local disk is ephemeral and never holds blobs.

### Content addressing

- Hash is **SHA-256**, lowercase hex, 64 characters. Hydrogen already links OpenSSL (`src/utils/utils_crypto.c` uses `SHA256`). Streaming uses `EVP_Digest*` so a large file is hashed as it is written, with no second pass.
- A hash is validated as exactly 64 lowercase hex characters before any path is built. The store name comes from configuration, never from the request path. There is no path traversal surface.
- Blobs are **write-once**. A file is never modified. Identical bytes are one file and one `blobs` row, however many links point at it.
- Dedupe is per store (one store, one database, one `blobs` table). Isolation between Argent organizations is the caller's job: tools resolve a file only through `blob_links` rows the caller's organization owns, so one organization cannot discover another's file by guessing a hash. The REST download endpoint enforces the same rule through the link table when the caller is not a store admin. See [Authorization](#authorization).

### Atomic write

1. Stream the body to `<Root>/tmp/<uuid>.part` (mode 0640), hashing and counting bytes as it goes. Abort and unlink the temp file when the byte count passes `MaxBytes` or the client disconnects.
2. `fsync` the temp file.
3. Sniff the content type from the first bytes (see [Content type](#content-type)).
4. Make the fan-out directories (`mkdir`, `EEXIST` is fine). Setgid directories give group inheritance.
5. Publish with `link(temp, final)` then `unlink(temp)`. `link` fails with `EEXIST` if the file is already there, so a concurrent writer of the same hash never overwrites. On `EEXIST`, compare sizes, discard the temp file, and report `created: false`. Fall back to `renameat2(RENAME_NOREPLACE)` if the filesystem refuses hard links; Phase 2 proves which works on the Vultr File System share.
6. `fsync` the directory.
7. Insert the `blobs` row (insert-if-absent). The **file is written before the row**, so a crash leaves an orphan file, never a row without a file. The orphan scan picks those up.

Put is idempotent: the same bytes any number of times give the same hash, one file, one row, and the response says `created: false` after the first.

### Insert mechanism and collisions

Andrew's insert rule applies: an insert returns an id, and no id back means a collision the client can retry or treat as a duplicate. `blobs` is keyed by hash, so a "collision" means the row already exists, which is success for put. `blob_links.link_id` is an ordinary integer id assigned through the existing insert mechanism, with the unique natural key below as the real guard. Neither path needs a retry loop beyond "no id back, read the row and carry on". Yugabyte's snapshot-isolation conflicts (40001) on the same row are handled the same way (one retry, then report).

### No stored refcount

A counter on `blobs` would be a hot row. Two links to the same blob at once would conflict under Yugabyte's default isolation, and a retried link would double count. The reference count is **derived**: the number of `blob_links` rows for the hash with status active. An index makes it cheap. The brief's "refcount or last-verified" is answered as: no refcount, `last_verified_at` yes.

### Content type

- The client may declare a type. Hydrogen sniffs magic bytes against a small built-in table (PDF, PNG, JPEG, GIF, WebP, TIFF, ZIP and the Office formats that are ZIP, plain text, CSV, JSON, XML). No new library dependency; `libmagic` is not added.
- A store has an **allowlist** (`ContentTypes`, default PDF, PNG, JPEG, GIF, WebP, TIFF, plain text, CSV, JSON, XLSX, DOCX). A sniffed type outside it is rejected with 415. A declared type that contradicts the sniff is rejected with 415 unless the store sets `TrustDeclaredType`. The stored `content_type` is the sniffed type when known, else the declared type when it is on the allowlist.
- Downloads always send `X-Content-Type-Options: nosniff`. Default disposition is `attachment`. `inline` is honoured only for PDF and raster images and only when the caller asks for it.
- No antivirus in this plan. See open question Q5.

### Authorization

- REST uses the existing JWT path: `extract_and_validate_jwt` then `validate_jwt_claims` (`src/api/conduit/helpers/auth_jwt_helper.c`), claims in `jwt_claims_t` (`user_id`, `system_id`, `app_id`, `roles`, `database`).
- A store is bound to one database. The JWT `database` claim must equal the store's `Database`, or the request is 403.
- Each store lists `ReadRoles`, `WriteRoles`, `AdminRoles` (comma-separated role strings matched against `claims->roles`). Defaults: read and write need an authenticated user, admin needs `blob-admin`. The role strings are placeholders to confirm against the real role names. **Open question Q3** is whether Argent's planned permissions layer replaces this.
- `created_id` and `updated_id` on rows are `claims->user_id`. A Lua job without claims writes `0`, as the migrations do.

### What Lua can and cannot do

- Lua gets `H.blob.*` only for scripts that opt in through `scripts.options` JSON (the same mechanism as `sandbox.io`): `{"blob": {"stores": ["argent"]}}`. A script with no `blob` option sees an empty `H.blob` table, as for the existing placeholder sub-tables.
- Lua bytes are capped at `LuaMaxBytes` (default 1 MiB). The Argent pod is 128 MiB and Lua's own memory limit applies. Anything larger goes through REST. The normal pattern is: client uploads over REST, Lua receives the hash, Lua links it.
- There is **no** delete function in Lua and no delete endpoint by default. See [Retention](#retention-and-cra).

### Who applies

Same as Argent: the agent prepares migrations, runs Test 31 (expands SQL, no apply) and Test 98 (luacheck), then hands them over. Andrew applies and reports. SchemaTool and SchemaHelper apply are never run by an agent. The payload is regenerated (`payload-generate.sh` or `mka`) before Tests 30–38 and 71.

## Configuration

New top-level JSON section `Blobs`, loaded by `src/config/config_blobs.c` the way `config_mcp.c` and `config_scripting.c` load theirs: `PROCESS_*` macros, `${env.NAME}` substitution, compiled defaults in `initialize_config_defaults_blobs()`, `dump_` and `cleanup_` functions. Disabled by default.

No new subsystem letter and no launch or landing slot: the feature has no threads of its own. It runs inside the WebServer and Scripting subsystems. The letter W is already reserved by [NOTIFICATIONS_PLAN.md](/docs/H/plans/NOTIFICATIONS_PLAN.md), so a letter, if Phase 0 wants one, takes the next free one.

```json
{
  "Blobs": {
    "Enabled": false,
    "Stores": [
      {
        "Name": "argent",
        "Database": "argent",
        "Root": "${env.BLOB_ARGENT_ROOT}",
        "MaxBytes": 104857600,
        "LuaMaxBytes": 1048576,
        "MinFreeBytes": 1073741824,
        "ContentTypes": ["application/pdf", "image/png", "image/jpeg", "text/csv"],
        "TrustDeclaredType": false,
        "VerifyOnRead": "small",
        "VerifyOnReadMaxBytes": 8388608,
        "AllowDelete": false,
        "OrphanGraceHours": 72,
        "DirMode": "0750",
        "FileMode": "0440",
        "ReadRoles": "user",
        "WriteRoles": "user",
        "AdminRoles": "blob-admin"
      }
    ]
  }
}
```

Notes:

- `Stores` is an array so one Hydrogen can serve more than one tenant or app. A store name must match `[a-z0-9_-]{1,32}`. Duplicate names or two stores with the same `Root` fail validation at load.
- `Root` must exist, be a directory, and be writable at startup. If not, the store is marked unavailable and requests return 503. Hydrogen does not create the root itself; Garnet creates it with the right owner (see Phase 7).
- `AllowDelete` is `false` and not settable to `true` for a store whose `Name` is listed in a `ProtectedStores` array in this section. Argent is protected. This is the CRA guard in config form.
- `MaxBytes` is enforced while streaming, not after. The existing `WebServer.MaxUploadSize` still governs the multipart upload endpoint; the blob endpoints use their own limit.
- Add the section to `docs/H/core/configuration.md`, the config dump, and the Test 12 environment-variable check when `BLOB_ARGENT_ROOT` is documented. Add test configs under `tests/configs/` (`hydrogen_test_74_blob_*.json`).

## Schema (Acuranzo base)

Numbers are re-checked on disk before each file is written ([PLANNING.md](/docs/PLANNING.md), Numbers and migrations). At the time of writing: last Acuranzo file is `acuranzo_1526.lua`, last caller-facing QueryRef is 180, the highest Acuranzo lookup id seen in the migrations is about 80, with 0–199 allowed (re-check). Acuranzo is 1000–1999, so these stay in 1xxx. Argent files stay in 2xxx and do not move. See [`/elements/002-helium/AGENTS.md`](/elements/002-helium/AGENTS.md) and [GUIDE.md](/docs/He/GUIDE.md).

One file, one change, one file for all eight engines. Every file has a forward, a reverse, and a diagram entry. Macros only from [MACRO_REFERENCE.md](/docs/He/MACRO_REFERENCE.md). Lookup columns are named `*_aNNN` with the lookup id.

| File | Change |
| --- | --- |
| `acuranzo_1527.lua` | Seed lookup `blob_status` (next free id; keys 1 present, 2 missing, 3 quarantined) |
| `acuranzo_1528.lua` | Seed lookup `blob_link_status` (next free id; keys 1 active, 2 unlinked) |
| `acuranzo_1529.lua` | Create `blobs` |
| `acuranzo_1530.lua` | Create `blob_links` |
| `acuranzo_1531.lua` onward | One caller-facing QueryRef per file (below), QueryRefs 181 onward |

### `blobs`

| Column | Type | Notes |
| --- | --- | --- |
| `blob_hash` | `${VARCHAR_64}` NOT NULL | Primary key. Lowercase hex SHA-256. `${VARCHAR_64}` exists in all seven engine files. `acuranzo_1159` already stores a hash this way |
| `byte_len` | `${INTEGER_BIG}` NOT NULL | Size in bytes |
| `content_type` | `${TEXT}` | Sniffed type |
| `blob_status_aNNN` | `${INTEGER}` NOT NULL | Lookup `blob_status` |
| `last_verified_at` | `${TIMESTAMP_TZ}` | Set by the verify job. NULL means never verified |
| `collection` | `${JSON}` | Free for later use. Never secrets |
| `${COMMON_CREATE}` | | `created_id` and `created_at` are first-seen user and time |

Indexes (same file, `${TABLE}_idx_...` naming as `acuranzo_1159`):

- `(blob_status_aNNN, last_verified_at)` drives the rolling verify scan.
- `(created_at)` drives the orphan scan and the grace period.

### `blob_links`

| Column | Type | Notes |
| --- | --- | --- |
| `link_id` | `${INTEGER}` NOT NULL | Primary key. Assigned through the existing insert mechanism |
| `blob_hash` | `${VARCHAR_64}` NOT NULL | Not a SQL foreign key, same as the other pack tables. Checked by the service |
| `owner_type` | `${VARCHAR_64}` NOT NULL | Free text naming the owning table, for example `argent.attachments`. A lookup would couple the base pack to one consumer, so it is text |
| `owner_id` | `${INTEGER}` NOT NULL | Owner row id. Open question Q4 asks whether a text owner key is needed |
| `link_role` | `${VARCHAR_50}` NOT NULL | `primary`, `supporting`, `render`, or anything the owner defines |
| `link_name` | `${TEXT}` | Original file name. Names live on the link, not the blob, so dedupe never leaks a name between owners |
| `blob_link_status_aNNN` | `${INTEGER}` NOT NULL | Lookup `blob_link_status`. Unlink is a status change. A link row is **never** deleted |
| `retain_until` | `${TIMESTAMP_TZ}` | NULL means no retention date. Set by the owner (Argent sets tax year end plus six years) |
| `legal_hold` | `${INTEGER}` NOT NULL | 0 or 1. Value set by the caller. No engine `DEFAULT` |
| `collection` | `${JSON}` | |
| `${COMMON_CREATE}` | | |

Unique `(blob_hash, owner_type, owner_id, link_role)`. Linking the same blob to the same owner and role twice is idempotent: the second call finds the row and, if it was unlinked, sets it active again.

Indexes: `(blob_hash)` for the derived refcount and the GC test; `(owner_type, owner_id)` for "show me this record's files".

Yugabyte: index choices follow the review in the Garnet Argent design review (Q-G5). No index here is unusual, and `blob_hash` ranges are not scanned.

### Caller-facing QueryRefs

Each is one file. Names follow the existing `Get ...` / `Set ...` style. Parameters are bound, never concatenated.

| QueryRef (from 181) | Name | Purpose |
| --- | --- | --- |
| 181 | Register Blob | Insert-if-absent into `blobs` (`INSERT ... SELECT ... WHERE NOT EXISTS`, portable across the eight engines). Returns the row either way |
| 182 | Get Blob | One `blobs` row by hash, with the active link count |
| 183 | Link Blob | Insert or reactivate a `blob_links` row by the unique key. Returns `link_id` |
| 184 | Unlink Blob | Set one link to `unlinked`. Refuses nothing, never deletes |
| 185 | List Blob Links | Links for a hash, or for an owner |
| 186 | Set Blob Status | Update status and `last_verified_at` after a verify |
| 187 | List Blobs To Verify | A batch ordered by `last_verified_at` NULLS first, optionally filtered by status |
| 188 | List Orphan Blobs | Rows with no `blob_links` row at all (active or unlinked), older than a cutoff |
| 189 | Delete Blob Row | Only used by GC for a never-linked orphan. Refuses a hash with any link row |

The status endpoint (Phase 6) needs counts by status and totals. Those are two more small QueryRefs (190, 191) or one grouped query; decide in Phase 6.

C reaches them through the same path the auth service uses (`execute_auth_query(query_ref, database, params)` in `src/api/auth/auth_service_database.c`, which looks the QueryRef up in the database queue cache). Lua reaches them through `H.query` by QueryRef number only inside the C implementation of `H.blob.*`; a script never sends the SQL.

## Retention and CRA

A CRA audit is expected in 2027. Nothing referenced by a financial record may ever disappear.

1. **No delete endpoint and no Lua delete function** are in this plan. Phase 6 adds an admin-only GC command, and it can only remove a blob that has **never** had a link row and is older than `OrphanGraceHours`. A blob with any link row, active or unlinked, is never removed by Hydrogen.
2. `AllowDelete` defaults to `false`. A store on the `ProtectedStores` list cannot set it `true` (config validation fails).
3. `blob_links` rows are never deleted. Unlink changes status. `updated_id` and `updated_at` record who and when.
4. `retain_until` and `legal_hold` are stored on the link. Even where `AllowDelete` is true, GC refuses a blob with any link carrying a future `retain_until` or `legal_hold = 1`. (Redundant with rule 1 today; it stays correct if rule 1 is relaxed later.)
5. Quarantined files are kept. A file failing its hash check moves to `quarantine/`, the row goes to status 3, and a human decides.
6. Retention length is the owner's policy. Argent: tax year end plus six years, set by its tool in `retain_until`.

## Integrity, backup, and audit

### The backup story

Blobs live on `/fvl`, a Vultr File System share. They are **not** in the ydb-agent database dumps (`/fvl/tnt/<tenant>/backups/yugabyte/`, Fc plus brotli, about every 3 hours, replay-verified). Per the Garnet review, the share is copied to Andrew's disks on angrin by the Casually VKE job (about 6-hour cadence). That include list was not confirmed. **Phase 7 confirms** that the Argent blob root is inside it, and that it is not excluded.

What Hydrogen adds:

- **Restore pairing rule.** Blobs are append-only. A newer blob folder with an older database dump is safe: the extra files are orphans. The reverse is not safe: rows pointing at files that the older folder copy lacks show up as `missing` and turn the status endpoint red. Restore both together and run verify.
- **Periodic verify job** (Phase 6). Each pass reads a batch from `blobs`, checks that the file exists, the size matches `byte_len`, and (for a rolling subset) that the SHA-256 matches, then updates `blob_status` and `last_verified_at`. Plan: a weekly rolling subset and a full pass monthly. Garnet adds a quarterly restore test: pick N random hashes from the Casually copy and re-hash them.
- **Orphan scan.** Walk the store; report files with no `blobs` row (crash between file and row) and rows whose files are gone. Reports only. It never deletes a file. A file found without a row is registered (hash recomputed first) only on an admin command.
- **Status endpoint** `GET /api/blob/status` (admin): counts by status, total bytes, last verify time, orphan count, free space, and unavailable stores. The CCC report can read it. Missing or quarantined greater than zero is a fault.

### Audit-log hooks

Three layers, smallest first. The plan builds the first two. The third is a Phase 6 decision.

1. **Hydrogen log.** Every put, ref, unref, verify failure, quarantine, and GC action is one `log_this` line under a new `SR_BLOB` constant (hash, size, store, user id; never bytes or tokens).
2. **Row history.** `created_id`, `created_at`, `updated_id`, `updated_at` on both tables, plus status changes instead of deletes, give a who-and-when for every link and unlink.
3. **Caller audit.** Argent's tools write their own hash-chained `audit_log` rows (V2 actions `attach` and `detach`) in the same Lua call, using the `link_id` and hash that `H.blob.ref` returns. No generic Hydrogen audit table in this plan. If Andrew wants one, add an append-only `blob_events` table as its own migration and a store option `EventScript` that Hydrogen submits through `H.scoreboard.submit` for each event. Open question Q6.

## REST API

Service tag `Blob Service`. Thin swagger headers under `src/api/blob/` (the `reporting` pattern: header with `//@ swagger:` annotations, implementation in `src/blob/`), routes added to `handle_api_request_dispatch` in `src/api/api_service.c` beside `reporting/image_scale`. The router matches `service/endpoint` pairs, so the store and hash are **query parameters**, not path segments. All responses use the standard JSON error shape (`success`, `error`, `details`). CORS headers follow `api_add_cors_headers`.

| Endpoint | Method | Purpose |
| --- | --- | --- |
| `/api/blob/put?store=` | POST | Upload. Body is either raw bytes (`Content-Type` is the declared type, `X-Blob-Name` optional) or `multipart/form-data` with a `file` field. Response `{success, hash, size, content_type, created}` |
| `/api/blob/get?store=&hash=` | GET, HEAD | Download or exists. `Range`, `If-None-Match`, `ETag` = the hash, `Content-Length`, `Content-Type`, `Content-Disposition`, `Cache-Control: private, max-age=31536000, immutable`. HEAD returns the same headers and no body. 404 when no row or no file |
| `/api/blob/info?store=&hash=` | GET | JSON: size, type, status, link count, last verified |
| `/api/blob/link?store=` | POST | JSON body `{hash, owner_type, owner_id, role, name, retain_until, legal_hold}`. Returns `link_id` |
| `/api/blob/unlink?store=` | POST | JSON body `{link_id}` |
| `/api/blob/verify?store=` | POST | Admin. Run a verify pass now. `{limit, full}` |
| `/api/blob/status` | GET | Admin. Counts and health, all stores |

Behaviour that needs care:

- **Streaming upload.** The helpers `api_buffer_post_data` / `api_parse_json_body` buffer the whole body and stop at `API_MAX_POST_SIZE` (10 MiB), so `put` cannot use them. `put` takes the per-connection state through `con_cls`, checks auth and size headers on the first callback, opens the temp file, and appends every `upload_data` chunk while updating the digest. Multipart goes through `MHD_create_post_processor` as `src/webserver/web_server_upload.c` already does (it writes chunks to a file, counts bytes against `max_upload_size`, and cleans up on error). Share what can be shared; do not copy the G-code logic.
- **Limits.** `Content-Length` over `MaxBytes` is refused with 413 before any bytes are read. Chunked bodies are cut off at `MaxBytes` and the temp file removed. Free space below `MinFreeBytes` is 507.
- **Download.** Use `MHD_create_response_from_fd_at_offset64` so a ranged response does not load the file. `src/webserver/web_server_request.c` serves static files with `MHD_create_response_from_fd` today but has **no** `Range` handling, so ranges are new work in this plan. Phase 0 confirms the libmicrohttpd version on angrin and in the VKE image exports the 64-bit offset function. `206` and `416` are implemented by hand. Multiple ranges are refused with the full body, which RFC 7233 allows.
- **Verification on read.** Re-hashing every download costs a full read. `VerifyOnRead` is `small` by default: files up to `VerifyOnReadMaxBytes` are hashed before the response is queued; larger files and ranged requests rely on the verify job. `always` and `never` are allowed. On a mismatch the file is quarantined, the row set to 3, and the response is 500 with `blob corrupted` (no bytes sent).
- **Cross-organization read.** For Argent, the file download is allowed only when an active `blob_links` row exists for that hash that the caller's organization owns, unless the caller has the store admin role. The REST layer cannot know "organization", so Phase 4 takes one of two shapes (Q3): a store-level `LinkCheckScript` (a Lua function) or the hash being treated as a capability for any authenticated user of that store. Default for the first release is the second, documented as such, because Argent's own tools never hand a hash to someone else's organization.
- **Rate and concurrency.** Uploads and downloads run on the web server's thread pool, so each holds a thread for the transfer. `MaxConcurrentUploads` per store (default 4) returns 503 beyond that. No new threads.
- **Swagger.** `payloads/swagger.json` is regenerated by `payloads/swagger-generate.sh`. Test 22 checks it.

## Lua API

`H.blob` is added to `placeholder_names` in `src/scripting/lua_context.c` and filled by `H_lua_install_blob(L)` in `src/scripting/scripting_api_blob.c`, called next to `H_lua_install_mcp` and `H_lua_install_nats`. Declare it in `scripting_api.h` and `scripting_api_internal.h` like the others. The `scripts.options` parser (`H_lua_parse_script_options`) learns the `blob.stores` list. Functions follow the `result, err` convention in [LUA_GUIDE.md](/docs/H/LUA_GUIDE.md): no raised errors for expected failures.

| Function | Returns | Notes |
| --- | --- | --- |
| `H.blob.put(store, data, opts?)` | `{hash, size, content_type, created}` or `nil, err` | `data` is a Lua string up to `LuaMaxBytes`. `opts.content_type` is the declared type. Same write path as REST |
| `H.blob.get(store, hash, opts?)` | string or `nil, err` | Verified. `opts.offset` and `opts.length` for a slice. Refuses a blob over `LuaMaxBytes` unless a slice is asked for |
| `H.blob.exists(store, hash)` | `boolean, info` | `info` is `{row, file, status}`. `true` only when the row is present and the file is there |
| `H.blob.stat(store, hash)` | table or `nil, err` | Size, type, status, active link count, `last_verified_at` |
| `H.blob.ref(store, hash, link)` | `link_id` or `nil, err` | Link table: `owner_type`, `owner_id`, `role`, `name`, `retain_until`, `legal_hold`. Refuses a hash with no row and no file |
| `H.blob.unref(store, link_id)` | `boolean` or `nil, err` | Marks the link unlinked |
| `H.blob.links(store, query)` | array | By hash or by owner |

What Lua does **not** get: delete, the file system path, directory listing, and `H.blob.verify` (an admin script may call it; see Phase 6). `AllowIo` stays false.

The calls block the worker, as `H.query_sync` does. Put and get are local file I/O, and the database calls go through the same queue and timeouts as `H.query` (`Scripting.DefaultQueryTimeout`).

## Phase 0 — Design lock

### Goal

Andrew approves the locks above or amends them, and the open questions are answered.

### Work items

- [ ] 0.1 Andrew reads [Locked decisions](#locked-decisions-proposed) and the open questions and answers each.
- [ ] 0.2 Confirm the libmicrohttpd version in the build and in the VKE image exports `MHD_create_response_from_fd_at_offset64`. If not, a fallback is a read loop with `MHD_create_response_from_callback`.
- [ ] 0.3 Confirm hard-link support (`link(2)`) on the Vultr File System share for the Argent root, else use `renameat2(RENAME_NOREPLACE)`. Garnet runs a two-file test on the share, not on production data.
- [ ] 0.4 Re-check the next free migration file, QueryRef, lookup ids, and test number (74 at the time of writing; Tests 65–69 and 74–88 are free) on disk and write them here.
- [ ] 0.5 Decide the subsystem letter question (Q1) and the storage of `owner_id` (Q4).

### Done means

Every locked decision is approved or amended in this file and every open question has an answer.

### Exit gate

Andrew's written approval. Nothing is edited before it.

### Status

**Proposed.** Not approved.

## Phase 1 — Acuranzo schema

### Goal

`blobs`, `blob_links`, both lookups, and the QueryRefs exist as migrations and are applied.

### Work items

- [ ] 1.1 Seed the two lookups, one family per file (`acuranzo_1527.lua`, `acuranzo_1528.lua`).
- [ ] 1.2 Create `blobs` with its two indexes (`acuranzo_1529.lua`), forward, reverse (`${DROP_CHECK}` then `DROP TABLE`), and diagram.
- [ ] 1.3 Create `blob_links` with its unique key and two indexes (`acuranzo_1530.lua`). Same three parts.
- [ ] 1.4 One file per QueryRef 181–189. Each passes on all eight engines: PostgreSQL, YugabyteDB, SQLite, MariaDB, MySQL, DB2, MSSQL, Firebird. Watch the traps in [GUIDE.md](/docs/He/GUIDE.md): MySQL `signed` and `char` casts, DB2 `WITH` and `JOIN`, Firebird `SUM` of `BIGINT` and unbound blobs, SQL Server and `NULLS FIRST`.
- [ ] 1.5 `payload-generate.sh` (or `mka`). Test 31 (expands SQL, no apply). Test 98 (luacheck, 0 warnings). Test 71 diagrams.
- [ ] 1.6 Andrew applies and reports. Reverse of tests 32–39 is run when he asks.

### Done means

The migrations apply and reverse on all eight engines and Test 71 shows both tables.

### Exit gate

Andrew applies and reports the result. The agent does not apply.

### Status

Not started.

## Phase 2 — Config and filesystem core

### Goal

A store can write and read a file by hash on disk, atomically, with no database and no HTTP.

### Work items

- [ ] 2.1 `config_blobs.c/.h`: struct, defaults, validation (names, duplicate roots, protected stores), env substitution, dump, cleanup. Wire into `config.h`, `config_defaults.c`, `config_forward.h`.
- [ ] 2.2 `src/blob/`: hash validation and path building; streaming SHA-256 (`EVP_Digest*`); temp write, `fsync`, `link` or `renameat2`, directory `fsync`; read with verify; quarantine; free-space check; temp-file sweep for files older than a day.
- [ ] 2.3 Content-type sniff table and allowlist check.
- [ ] 2.4 `SR_BLOB` log constant in `globals.h`.
- [ ] 2.5 Unity tests, one file per function under `tests/unity/src/blob/`. Cover: bad hash, traversal strings, EEXIST dedupe, two writers of the same bytes, truncated temp file, corrupt file on read, ENOSPC (mock), a file just over `MaxBytes`. Use a temp directory, not `/fvl`.
- [ ] 2.6 `mkt`, then `mkp`.

### Done means

`mku` on the blob tests passes and `mkt` and `mkp` are clean.

### Exit gate

`zsh -ic 'mkt'` then `zsh -ic 'mkp'`. Combined coverage meets the gates in [CURIOSITIES.md](/docs/H/CURIOSITIES.md).

### Status

Not started.

## Phase 3 — Store service with the database

### Goal

`blob_store_put`, `get`, `exists`, `ref`, `unref`, `stat` work end to end against the database, in C, for REST and Lua to share.

### Work items

- [ ] 3.1 DB wrappers over the nine QueryRefs using the `execute_auth_query` pattern, with an injectable function pointer as `g_auth_service_database_query_fn` does, so Unity can feed canned results.
- [ ] 3.2 `put`: write file, then Register Blob. A response with no row back is read and treated as present. One retry on a 40001-style failure.
- [ ] 3.3 `ref` and `unref` through Link Blob and Unlink Blob. `ref` refuses a hash with no row or no file.
- [ ] 3.4 `stat` and `exists`. `exists` is true only for row plus file.
- [ ] 3.5 Unity tests, with the database mocked. Cover: crash between file and row (row absent, file present), row present with file missing (status flips to missing on read), double link, relink after unlink, concurrent put of the same bytes.
- [ ] 3.6 `mkq`, `mkp`.

### Done means

A Unity test exercises put, ref, unref, and stat against the mocked database and passes.

### Exit gate

`mku` on the blob tests, then `mkq` and `mkp`.

### Status

Not started.

## Phase 4 — REST endpoints

### Goal

A client can upload, download (with ranges), inspect, link, and unlink over HTTP with a JWT.

### Work items

- [ ] 4.1 Swagger headers under `src/api/blob/` and handlers: `put`, `get`, `info`, `link`, `unlink`, `status`. Route in `api_service.c`.
- [ ] 4.2 Streaming raw and multipart upload with progressive size limit and temp cleanup on abort.
- [ ] 4.3 Download with `Range`, `If-None-Match`, `HEAD`, `206`, `416`, and the header set above.
- [ ] 4.4 JWT and role checks per store, 403 for a database mismatch.
- [ ] 4.5 `test_74_blob.sh`: upload, re-upload (created false), download, HEAD, range, 304, 413, 415, 401, 403, wrong hash, large file. Configs under `tests/configs/`. New `docs/H/tests/test_74_blob.md`. Follow Test 24's layout and Test 73's `HYDROGEN_ENGINES` filter.
- [ ] 4.6 Swagger regenerated and Test 22 passes. `docs/H/api/blob/` pages. Link check `mkl`.
- [ ] 4.7 `mkt`, `mkp`, `mks`.

### Done means

Test 74 passes on at least SQLite and PostgreSQL and Test 22 stays green.

### Exit gate

`tests/test_74_blob.sh`, Test 22, `mkt`, `mkp`, `mks`, `mkl`.

### Status

Not started.

## Phase 5 — Lua API

### Goal

A script that opts in can put, get, stat, ref, and unref blobs without file access.

### Work items

- [ ] 5.1 `scripting_api_blob.c`, header declarations, install call, placeholder entry, and the `blob.stores` script option.
- [ ] 5.2 Unity tests in the style of the existing scripting API tests. Cover: no opt-in gives an empty `H.blob`, wrong store, oversize `data`, bad hash, slice reads.
- [ ] 5.3 Lua blackbox cases added to Test 43 (scripting) or a new section in Test 74. A script uploads, links, reads back, and fails cleanly on a missing hash.
- [ ] 5.4 `docs/H/LUA_GUIDE.md` section for `H.blob`.
- [ ] 5.5 `mka` then Test 98. `mkq`, `mkp`.

### Done means

A blackbox script round-trips a blob through `H.blob` with `AllowIo` false.

### Exit gate

Test 43 or Test 74, Test 98, `mkq`, `mkp`.

### Status

Not started.

## Phase 6 — Verify, orphans, GC, status

### Goal

Integrity is checked on a schedule and the result is visible.

### Work items

- [ ] 6.1 `blob_verify` in C: batch from List Blobs To Verify, existence, size, optional rehash, status update, quarantine on mismatch.
- [ ] 6.2 Orphan scan (files without rows, rows without files). Report only.
- [ ] 6.3 Admin GC for a never-linked orphan older than `OrphanGraceHours`, refused for any link row, `retain_until`, `legal_hold`, protected store, or `AllowDelete` false.
- [ ] 6.4 `/api/blob/verify` and `/api/blob/status`. `H.blob.verify(store, opts)` for admin scripts.
- [ ] 6.5 `blob_maintenance.lua` for the Orchestrator: weekly rolling subset, monthly full. Ships in the payload.
- [ ] 6.6 Decide the audit-event option (Q6). If yes, add `blob_events` as its own migration and the `EventScript` hook.
- [ ] 6.7 Tests: a deliberately corrupted file is quarantined and shows in status. Missing file turns status red. GC refuses every protected case.

### Done means

A corrupted and a deleted test blob both show up in `/api/blob/status`, and GC refuses a linked blob.

### Exit gate

Test 74 cases, Unity tests, `mkt`, `mkp`.

### Status

Not started.

## Phase 7 — Argent example, operations hand-off, docs, close

### Goal

Argent stores one real attachment through the blob layer, the share is backed up and restorable, and the docs are filed.

### Work items

- [ ] 7.1 One worked example, nothing more (below). Argent's own migrations (`blob_id` or hash on `attachments`, `attachment_links`, the `AddAttachment` tool changes) are a separate Argent amendment, not this plan.
- [ ] 7.2 **Garnet (operations):** create the Argent blob root on the share with the service owner and group 8122, setgid directories, mode 0750, through `fvl-admin` inside VKE, not over sshfs. Mount it into the Argent pod. Set `BLOB_ARGENT_ROOT`.
- [ ] 7.3 **Garnet:** confirm the Casually VKE include list covers `/fvl/tnt/t-500foods/argent-data`. Run the two-file `link()` test from 0.3 on the real share if not already done. Schedule the quarterly restore test.
- [ ] 7.4 **Garnet:** add the blob status to the CCC report and the morning check (faults only).
- [ ] 7.5 Docs: `docs/H/api/blob/`, `docs/H/core/configuration.md` Blobs section, `docs/He` mention of the base tables, an entry in [plans/README.md](/docs/H/plans/README.md) and `docs/H/TODO.md`. Not done by the author of this plan.
- [ ] 7.6 When all phases are complete, move this file to `complete/BLOB_PLAN_COMPLETE.md`, fix links, drop it from `TODO.md`, run `mkl`.

### Done means

One file uploaded over REST and linked from Lua is readable after a Hydrogen restart and after the folder is restored from the Casually copy.

### Exit gate

Andrew's report and Garnet's restore test result.

### Status

Not started.

### Worked example (Argent)

The client uploads once, and Argent's tool links the hash. Lua never sees the bytes.

```text
1. POST /api/blob/put?store=argent        body: the PDF bytes, Content-Type: application/pdf
   -> { "hash": "ab12...", "size": 48213, "created": true }

2. Argent.AddAttachment { organization_id, hash: "ab12...", file_name: "2026-11-hydro.pdf", ... }
```

```lua
-- Inside the Argent.AddAttachment tool (opted in with {"blob": {"stores": ["argent"]}})
local present = H.blob.exists("argent", params.hash)
if not present then
    return nil, "file not uploaded"
end
local link_id, err = H.blob.ref("argent", params.hash, {
    owner_type   = "argent.attachments",
    owner_id     = attachment_id,
    role         = "primary",
    name         = params.file_name,
    retain_until = retain_until,   -- tax year end plus six years, set by the tool
    legal_hold   = 0,
})
if not link_id then
    return nil, err
end
-- then write Argent's own attachments row and its audit_log row with link_id and hash
```

## Tests

| Test | Role |
| --- | --- |
| Unity, `tests/unity/src/blob/` and `tests/unity/src/api/blob/` | One file per function, mirrors `src/`. Database and filesystem faults are injected |
| New `test_74_blob.sh` | Blackbox REST and Lua round trips. Fresh number after Test 73 |
| Test 22 | Swagger covers the new service |
| Test 12 | Environment-variable handling for `BLOB_ARGENT_ROOT` |
| Test 17 | Startup and shutdown with `Blobs` disabled and enabled |
| Test 24 | Reference for the upload harness only. Its limits are not changed |
| Test 31 and Test 98 | Migration expansion and luacheck. Run by the agent, no apply |
| Tests 32–39, Test 71 | Eight-engine apply and reverse, and the diagrams. Andrew runs after he applies |
| Test 90 to 93, 96 to 98 | Lint (markdown, cppcheck, shellcheck, JSON, HTML if touched, XML if touched, luacheck) |
| Test 89 | Combined coverage gate |
| `mkb` | Full suite, only when Andrew asks |

## Open questions for Andrew

1. **Q1 Subsystem or config only.** This plan adds a `Blobs` config section and no subsystem letter, launch slot, or landing step, since there are no threads. Is that right, or do you want a letter and status metrics like MCP?
2. **Q2 Extra stores.** One store (Argent) or several from day one (for example Stalwart-adjacent uses)? The design allows an array either way.
3. **Q3 Authorization.** Are store roles enough for the first release, with the hash treated as a capability for any authenticated store user, or must REST enforce the Argent organization rule (a Lua `LinkCheckScript`) before Argent holds real data? Does the planned Argent permissions layer replace the role strings?
4. **Q4 Owner key.** `owner_id` is an integer. Do any Acuranzo-based projects key rows by text or UUID? If yes, add `owner_key` text now so the unique key does not change later.
5. **Q5 Malware.** The Festival mail stack scans with ClamAV on the Outpost host. This plan has no scan on upload. Is a type allowlist plus no execution enough, or should uploads call a scanner?
6. **Q6 Audit table.** Hydrogen log plus caller audit (recommended) or a generic append-only `blob_events` table as well?
7. **Q7 Size.** `MaxBytes` default 100 MiB per file in the example. Real invoices and bank statements are small. Is 25 MiB the better ceiling, matching the 25 MiB file cap on two Stalwart tenants?
8. **Q8 Verify cadence.** Weekly rolling subset and monthly full, with a quarterly restore test. Right, or should the first months run a full pass weekly while the volume is small?
9. **Q9 Existing `documents`.** Leave `documents.file_data` alone, or plan a later move to blob hashes? Not in this plan either way.
10. **Q10 Hash for new data.** SHA-256 is fixed here because Hydrogen already links OpenSSL and V2 specifies it. Stalwart uses its own hash for its blobs; there is no need to match it.

## Risks

1. **Streaming POST is new ground.** The existing API helpers buffer the whole body. A mistake leaks temp files or memory under aborted uploads. Mitigation: abort tests with a killed client, and a startup sweep of `tmp/`.
2. **No range support exists today.** Expect a few rounds on `206` and `416` details.
3. **Backup is assumed, not verified.** Until Phase 7 confirms the Casually include list and runs one restore, the blobs are as safe as the share itself. Yugabyte is single-replica, so database restore points are the 3-hourly dumps.
4. **Cross-engine SQL.** Insert-if-absent and `NULLS FIRST` ordering are the likely trouble on DB2, MSSQL, and Firebird. Phase 1 runs on all eight before anything else depends on it.
5. **Hard links on the share.** If `link(2)` is not supported, `renameat2(RENAME_NOREPLACE)` needs the same check. Phase 0.3 settles it before code is written.
6. **128 MiB Argent pod.** Chunk size stays at 64 KiB and no path reads a whole file into memory, except a Lua `get` capped at `LuaMaxBytes`.
7. **Restore pairing.** A database restored to an older dump with a newer blob folder is safe. A newer database with an older blob folder is not. The pairing rule is written down in Phase 7.

## Working log

### 2026-12-08 — Plan written

Andrew asked for a standalone blob plan after the Argent design review showed that Lua cannot write files and that Stalwart's blobs are written by Stalwart, not Yugabyte. Garnet wrote this plan from the Hydrogen, Helium, and Argent sources on angrin. Facts read for it: `docs/H/plans/` is the plans folder; `Scripting.Sandbox.AllowIo` defaults false; `H_lua_install_api` populates `H.*` from `lua_context.c`; `api_service.c` routes `service/endpoint` pairs; `API_MAX_POST_SIZE` is 10 MiB and the API helpers buffer the whole body; `web_server_upload.c` streams multipart to a file; the static file path uses `MHD_create_response_from_fd` with no `Range`; `utils_crypto.c` already uses OpenSSL `SHA256`; `execute_auth_query` is the C path to a QueryRef; the last Acuranzo file is `acuranzo_1526.lua` and the last caller-facing QueryRef is 180; `${VARCHAR_64}` exists in all engine files; Test 73 is the highest numbered blackbox script. Nothing was built, applied, or committed. The two existing docs it follows are [NOTIFICATIONS_PLAN.md](/docs/H/plans/NOTIFICATIONS_PLAN.md) and [ARGENT_PLAN.md](/docs/H/plans/ARGENT_PLAN.md).
