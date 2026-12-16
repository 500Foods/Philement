<!-- markdownlint-disable MD007 MD024 MD025 MD032 -->
# Blob Plan

## Purpose

Store file bytes on a shared filesystem, content-addressed by the SHA-256 of the plaintext, and keep one registry row per database that uses the file. Mail attachments, Argent documents, and anything else that would otherwise land in a `BLOB` column all use the same archive. Two uploads of the same bytes share one ciphertext file. The callers keep their own filenames.

This is a config section and an API service. It is not a launch subsystem, and it is not a Conduit endpoint. The engines' own large-object types stay unused: Yugabyte has no large objects, DB2's portable big column in this repo is `CLOB(100K)`, and a stolen copy of the blob directory must not be readable.

The design was settled in conversation on 2026-12-11. This file is the contract. Phase 0 was approved that day. Phase 1 landed the config loader. Phase 2 landed path, encryption, and unlock.

## How to use this document

Follow [`/docs/PLANNING.md`](/docs/PLANNING.md).

- One phase per conversation, in order.
- Do not start a phase until the previous phase Status is complete and its Exit gate is green.
- Each phase has one **Done means** line.
- Mark a work item `[x]` only after that item's verification passed. Defer with `[~]`, one line, and the phase it moves to.
- Close the phase with Status, Accomplished, Lessons learned, and Handoff, append the Working Log, then stop.
- The agent prepares a Helium packet and does not run SchemaTool or SchemaHelper apply.
- After a migration edit, regenerate the payload (`payloads/payload-generate.sh` or `zsh -ic 'mka'`) before a test that boots Hydrogen. `mkt` does not refresh the archive.
- Aliases: `zsh -ic 'mkq'`, `mkt` (clean, or after a `src/` or `tests/unity/src/` file is added or removed), `mku <base>`, `mkp`, `mks`, `mkl`.

## Resume

**Pause point (2026-12-15):** Phases 0–9 are complete. This file is the archive at [`/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md). The owner applied `acuranzo_1528.lua` through `acuranzo_1531.lua`. QueryRef 183 is called. There is no next phase.

### Resume here next session

1. Do not reopen this plan. Operator page: [`blob_operator.md`](/docs/H/api/blob/blob_operator.md). API page: [`blob_endpoints.md`](/docs/H/api/blob/blob_endpoints.md). `H.blob` is in [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md).
2. Do not apply a migration. `acuranzo_1532.lua` is Mcp.Server. The next free Acuranzo file is 1533. The next caller-facing QueryRef is 184.
3. `load_blobs_config` stays free of `stat` and `mkdir`. Do not baseline blob names. The dead-code list is 353.
4. Test 74 stays version 1.0.2 on WebServer port 15750. Dump label **X** is config-only. There is no launch row.

## Priority

| | |
| --- | --- |
| **Band** | P2. Auth Finale stays first. |
| **Effort** | L. Config, crypto, one Helium packet, REST, Lua, one blackbox. |
| **Done** | Phases 0–9 of 0–9. Closed 2026-12-15. The owner applied 1528–1531. QueryRef 183 is called. |

## Phase index

| Phase | Focus | Status | Gate |
| --- | --- | --- | --- |
| 0 | Lock this contract | Complete | Owner approval |
| 1 | `Blobs` config | Complete | `mkt`, `mku`, `mkp` |
| 2 | Path, encryption, unlock | Complete | `mku`, `mkt`, `mkp` |
| 3 | Helium registry packet | Complete | Packet handed over; Test 98 |
| 4 | Store core | Complete | `mku`, `mkp` |
| 5 | REST | Complete | `mku`, `mkp` |
| 6 | Blackbox Test 74 | Complete | Test 74, `mks` |
| 7 | Lua `H.blob` | Complete | `mku`, `mkp` |
| 8 | Reconcile report | Complete | `mku`, Test 74, `mkp` |
| 9 | Docs and indexes | Complete | `mkl` |

## Locks

These are the contract. A phase that needs a stored string, a column, or a number re-reads the lock and re-checks disk. It does not invent a neighbor.

### Shape

- Top-level JSON section `Blobs`. Not nested under `WebServer`.
- No launch registration, no landing registration, no readiness slot.
- Letter **W** stays reserved for Notifications. The config dump header uses **X** because `format_section_header` takes a letter and A–V are taken. **X** is a dump label, not a subsystem index. Phase 0 may amend the label. It may not take W or add a launch row.
- Log label `SR_BLOB`. That is a log name, not a subsystem.
- REST under the API prefix. Conduit is not on this path. The print uploader in `src/webserver/web_server_upload.c` is the chunk-to-temp pattern to copy. Its gcode parser and `WebServer.UploadDir` stay where they are.
- Bytes live on disk. The database holds a registry row. The caller's own table holds the filename and the owner (Fred's `accounts1.xls`, Lucy's `accounts2.xls`, the same `id`).

### Stores and the archive

- A store has a name and a root. Two stores may use the same root string. Startup does not warn, and it does not record that they share.
- Dedup is the path. The same plaintext is the same file. SHA-256 collisions are ignored.
- Several Hydrogen processes, each under its own account, may mount one root. They share one encryption key.
- The registry row is written to the caller's database. REST takes that name from the JWT `database` claim, the same claim Conduit already uses. Mail and Lua pass the database they already have. The store config has no `Database` field.
- A row does not name the store, the uploader, or the filename.

### Identity and path

- The id is `sha256:` plus 64 lowercase hex characters. That is the plaintext hash. The algorithm is not configurable.
- Path: `<Root>/sha256/ab/cd/<remaining 60 hex characters>`. The first four hex characters are only the two directories. The filename does not repeat them. Joining the three components is the hash.
- Temp files: `<Root>/tmp/<uuid>.part`.
- Unlock file: `<Root>/.blob-unlock`.
- Quarantine: `<Root>/quarantine/<uuid>`.
- A zero-length body is refused by the handler. There is no `MinBytes` setting.

### Encryption

- AES-256-GCM via OpenSSL. The key is 32 bytes, supplied by environment substitution on the store's `Key` (for example `"${env.BLOB_KEY}"`). A missing or wrong-length key marks the store down.
- The same key is required on every server and every store that uses that directory. The server does not compare keys across stores.
- On-disk layout, in order: 4-byte magic `HBL1`, 4-byte key id (the first four bytes of SHA-256 of the key), 12-byte random nonce, ciphertext of length `byte_len`, 16-byte tag. Overhead is 36 bytes. The probe expects the file length to be `byte_len + 36`.
- The plaintext hash remains the id. The probe does not decrypt just to learn the hash.
- A hit verifies the tag before the client is told to skip the upload. A bad tag quarantines that file and the real plaintext is published. Group write on the directory is what makes the quarantine possible across accounts.
- Startup decrypts `.blob-unlock` once. Missing: create it (temp file, then link) and decrypt the winner. Present and valid: the store is open. Present and invalid: the store stays down, requests return 503, and the file is not rewritten.
- The unlock plaintext is the exact bytes `hydrogen-blob-unlock-v1`.
- Later puts and gets do not read the unlock file.
- The key is never logged. A backup of the blob directory without the key cannot be read. The path still confirms a known plaintext, because the path is the plaintext hash.

### Permissions

- No UID and no GID in config. The server does not call `chown`.
- Default `DirMode` is `2775`. Default `FileMode` is `0440`. `fchmod` runs after create so the umask cannot clear the group bits.
- The admin creates the root once, group-owned by the shared Hydrogen group, mode `2775` (setgid). Every server account is a member of that group. New directories inherit the group.
- Do not use `1777`. A local user could plant a file on the hash path, and the sticky bit would stop the server from removing it.

### Limits

One `MaxBytes` covers HTTP, Mail, and Lua. There is no `LuaMaxBytes`.

| Field | Default | Meaning |
| --- | --- | --- |
| `Name` | | `[a-z0-9_-]{1,32}`, unique among stores |
| `Root` | | Absolute directory. May match another store. Not created by Hydrogen. |
| `Key` | | 32-byte key via `${env....}` |
| `MaxBytes` | 26214400 | Refuse a larger body while streaming. Ceiling 100 MiB. |
| `ProbeMinBytes` | 1048576 | At or above this, an HTTP upload probes first and carries a token. Below this, one `PUT`. |
| `MinFreeBytes` | 1073741824 | Below this free space, put returns 507. |
| `MaxConcurrent` | 4 | Extra uploads on that store get 503. |
| `TempMaxAgeHours` | 24 | Startup deletes abandoned `tmp/*.part` older than this. |
| `DirMode` | `2775` | Fan-out directories |
| `FileMode` | `0440` | Published files |
| `WriteRoles` | empty | Empty means REST cannot write. |
| `AdminRoles` | empty | Empty means REST cannot run reconcile. |

`Enabled` defaults to false. A store whose root is missing, whose key is bad, or whose unlock fails is down. Its requests return 503. The rest of the server still starts.

### HTTP

| Call | Behavior |
| --- | --- |
| `POST /api/blob/{store}/probe` | JSON `{ "hash": "sha256:…", "byte_len": N }`. |
| `PUT /api/blob/{store}/{64 hex}` | Raw body. Hash while writing. Digest and length must match the URL and `byte_len` when a token is used. |
| `GET /api/blob/{store}/{64 hex}` | Decrypt and return the whole plaintext. No byte range. |
| `GET /api/blob/{store}/{64 hex}/info` | One JSON object. No filename list. |

The JSON id is `sha256:` plus the hex. The path segment is the hex only, so the URL has no colon.

Probe results:

- File present, length matches, tag verifies: `200` with `created: false`. If the caller may write, the same call inserts the registry row in the caller's database.
- File absent and `byte_len` is at or above `ProbeMinBytes`: `404` plus a token.
- File absent and smaller: `404` without a token. The client may `PUT` directly.
- Length matches the overhead formula but the tag fails: quarantine, then treat as absent.
- `byte_len` over `MaxBytes`: `413`.
- Path exists and the length is not `byte_len + 36`: `409`. Do not overwrite a file that has a different size.

The token is a stateless HMAC. The signed text is four fields joined by newlines and no trailing newline: the store name, the `sha256:` id, the decimal `byte_len`, and the decimal expiry. The signature is HMAC-SHA256 over that text with `API.JWTSecret`. The `token` value is the decimal expiry, a dot, and the base64url form of the 32-byte HMAC, with no padding. A probe miss at or above `ProbeMinBytes` adds `token` and `expires_at` to the 404 JSON. `expires_at` is that same expiry as a number. The client sends the `token` string back on the raw `PUT` in one `Blob-Token` header. The check reads the expiry from that string, rebuilds the four lines, and compares the HMAC in constant time. It runs at the start of the put. A mismatch, a bad encoding, or a clock at or past the expiry is 403. Lifetime is 15 minutes (`BLOB_TOKEN_TTL_SEC`, 900 seconds). The token is not single-use and it does not lock the hash. A large `PUT` without a matching token is 403. A small `PUT` needs no token. Two racing uploads: one `link` wins, the other deletes its temp and returns `created: false`.

`WriteRoles` is a comma-separated list of tokens. A grant is one whole token in that list that also appears as a whole token in the JWT `roles` claim. The split matches the one Mail Relay uses after it has resolved a role name. This phase does not call QueryRef 127, so the config lists the claim's own tokens. An empty list refuses `PUT` with 403 and passes writer false into probe, so a hit is 200 with `created: false` and no insert. `GET` and info do not consult `WriteRoles`.

Info returns `id`, `byte_len`, `content_type`, and `created_at` from the QueryRef 182 row. `created_at` is that column's text. There is no new QueryRef and no filename.

A successful put or a probe-hit that inserts returns:

```json
{
  "id": "sha256:ab…",
  "byte_len": 184232,
  "content_type": "application/pdf",
  "created": true
}
```

`content_type` is sniffed from the plaintext. The client does not supply a filename.

Order inside the call: link the ciphertext into place, then insert-if-absent the row. The response is success only after the insert commits. A crash between the two leaves an orphan file. The client retries. The retry finds the file and inserts the row.

Every REST call requires a valid JWT. Read is allowed for any such JWT, and the file is streamed only when the caller's database has the row. Write requires a role in `WriteRoles`. Reconcile requires a role in `AdminRoles`. Mail and other in-process C callers do not pass through those role lists. They call the C core.

### Registry

Table `blobs`, one row per plaintext hash, in each database that registers it:

| Column | Holds |
| --- | --- |
| `id` | `sha256:` plus 64 hex. Primary key. 71 characters. Not `VARCHAR_64`. |
| `byte_len` | Plaintext size |
| `content_type` | Sniffed type |
| `created_at` | When this database first registered it |

No store name, no filename, no status, no reference count.

Three caller-facing QueryRefs, fixed in a C header the way Mail Relay fixes its numbers. Not in JSON config. Snapshot on 2026-12-11, re-check before the packet:

| Query | Ref | Job |
| --- | --- | --- |
| Register | 181 | Insert-if-absent of `id`, `byte_len`, `content_type`. A duplicate key is success with `created: false`. |
| Get | 182 | One row by `id`. |
| List | 183 | `id` and `byte_len` for the reconcile report. |

Next free Acuranzo file on that date is **1528**. `acuranzo_1527.lua` is the query-timeout rewrite and has no QueryRef. QueryRef **180** is the last one, in `acuranzo_1526.lua`. No new lookup family.

### Reconcile

One direction, one database: for each registry row, the file is present, the length is `byte_len + 36`, and the tag verifies. The report lists rows that fail. It does not walk the directory, it does not delete, and it does not understand another database's filenames. A directory walk is a manual check for someone who knows which databases share the folder.

### Lua

`H.blob` is filled in only when `scripts.options` contains `{ "blob": { "stores": ["mail"] } }` for that script. The functions take a store name and call the C core. They stat before writing, at any size. They do not use the HTTP token. A string larger than the store's `MaxBytes` fails that call.

The database name is the JWT `database` claim, the same string REST copies into `blob_put`, `blob_probe`, and `blob_get` after the token check. A script does not pass a database argument. Conduit injects that claim as `params._hydrogen.database` before the chunk runs, and MCP copies the parent `_hydrogen` object into the child. `H.blob` reads that host-injected value. A script assignment to the live `params` table does not retarget the registry. `Scripting.DefaultDatabase` is the database that holds the script row. A missing claim fails the call.

### Out of scope

- Mail MIME parsing, and Argent leaving `attachments.file_data`. Those callers come later. They use this store.
- Virus scanning.
- Key rotation. One key. A bad unlock file is not replaced.
- Chunks, byte ranges, and a name list on the blob.
- A caller-supplied QueryRef on the upload. The caller's business insert is their own Conduit call, binding the returned `id`.
- Deleting published files from the REST API.

## Coverage

New files under `src/blob/`, `src/api/blob/`, and `src/config/config_blobs.c` follow [`/docs/H/CURIOSITIES.md`](/docs/H/CURIOSITIES.md): under 100 instrumented lines needs more than 50 percent combined, 100 or more needs more than 75 percent. No new `static` function in `src/`. No new file over 1000 lines. A C phase is not complete while a new file it added is under its fence. `extras/add_coverage.sh` is the check.

## Phase 0 — Design lock

### Goal

Approve this contract, or amend it in this file. No source edits.

### Entry gate

This document has been read. The pause point says Phase 0 is proposed.

### Work items

- [x] 0.1 Confirm the locks section matches what should be built.
- [x] 0.2 Confirm dump label **X** and that W and the launch list stay untouched.
- [x] 0.3 Confirm QueryRefs 181–183 and file 1528 are still free on disk. If they are not, amend the snapshot in this file before Phase 3.
- [x] 0.4 Confirm Test 74 and WebServer port **15750**. Test 73 already uses 15730–15748, and group 7 runs in parallel.

### Done means

The owner has approved Phase 0, and any amendment is written into the locks.

### Exit gate

Explicit approval. No C compiled for this feature.

### Status

**Complete** (2026-12-11). The owner approved the locks, including dump label **X**. No amendment.

### Accomplished

- Approval on 2026-12-11, with Phase 1 started in that same sitting.
- Disk check the same day: `acuranzo_1528.lua` is absent. `acuranzo_1526.lua` holds QueryRef 180. `acuranzo_1527.lua` is the timeout rewrite and has no `cfg.QUERY_REF`. QueryRefs 181–183 stay free.
- No `tests/test_74_*`. Port 15750 is unused. Test 73 holds WebServer 15730–15738 and MCP 15740–15748.

### Lessons learned

- The dump letter is a header constraint. W and the launch list stayed as they were.
- The migration snapshot was still true at close. Check it again before the Phase 3 packet.

### Handoff

- Phase 1 is also complete. The next sitting starts at Phase 2.
- Prepare the Helium packet in Phase 3 and leave SchemaTool apply to the owner.

## Phase 1 — Config

### Goal

Load, dump, and free a `Blobs` section. Defaults match the locks. Invalid stores are rejected or marked down at load. Nothing touches the filesystem except reading the mode strings.

### Entry gate

Phase 0 Status is complete. The owner said go.

### Work items

- [x] 1.1 Add `config_blobs.h` and `config_blobs.c`. `AppConfig` gains the section. Wire load, dump, and cleanup beside the other sections. Dump label **X**. Dump redacts `Key`.
- [x] 1.2 Defaults: `Enabled` false, and the limit table in the locks for a store that is present. Empty `WriteRoles` and `AdminRoles`.
- [x] 1.3 Reject a bad name, a relative root, a `MaxBytes` outside 1…100 MiB, a `ProbeMinBytes` above `MaxBytes`, a bad mode, or a key that is set and is not 32 bytes after decoding. Two stores with the same root are valid and produce no log line that names both.
- [x] 1.4 Unity tests for defaults, a full store, a shared root, a bad key, and redacted dump. File names start with `config_blobs_test_`.
- [x] 1.5 `zsh -ic 'mkt'` because the files are new, then `zsh -ic 'mkp'`.

### Done means

A JSON `Blobs` section round-trips, secrets stay out of the dump, and the named Unity test passes.

### Exit gate

`zsh -ic 'mkt'`, `zsh -ic 'mku config_blobs_test_load_blobs_config'`, `zsh -ic 'mkp'`.

### Status

**Complete** (2026-12-11). `zsh -ic 'mkt'` passed on the new files. After the cppcheck scope edit, `zsh -ic 'mkq'` passed. `zsh -ic 'mku config_blobs_test_load_blobs_config'` passed with 24 tests and 0 failures. `zsh -ic 'mkp'` reported no issues in 2,288 files. Unity gcov on `config_blobs.c` is 98.42% of 253 lines, above the 75% fence. `extras/add_coverage.sh` still needs the blackbox `.gcov`, which appears only after a server run.

Load also rejects the bounds agreed while drafting and left off the 1.3 sentence: `ProbeMinBytes` below 0, `MinFreeBytes` below 0, `MaxConcurrent` outside 1..64, `TempMaxAgeHours` outside 1..168, more than 8 stores, a duplicate name, a non-string mode or key, and a `Key` field that is present but does not decode to 32 bytes, including a failed `${env...}`. A missing `Key` is valid (`KeySet` false). `ProbeMinBytes` equal to `MaxBytes` is valid. `Enabled` false still validates every store. The loader does not `stat` or create the root.

### Accomplished

- [`/elements/001-hydrogen/hydrogen/src/config/config_blobs.h`](/elements/001-hydrogen/hydrogen/src/config/config_blobs.h) and [`/elements/001-hydrogen/hydrogen/src/config/config_blobs.c`](/elements/001-hydrogen/hydrogen/src/config/config_blobs.c). Wired through `config.h`, `config_forward.h`, `hydrogen.h` (`AppConfig.blobs`), `config.c` (load, dump, cleanup), `config_defaults.c`, and `globals.h` (`SR_BLOB` after `SR_CHAT`, outside the primary 24).
- Dump label **X**. A set key dumps as `*****`. An unset key dumps as `(not set)`. Modes print with `%o`.
- Defaults: `Enabled` false, MaxBytes 26214400, ProbeMinBytes 1048576, MinFreeBytes 1073741824, MaxConcurrent 4, TempMaxAgeHours 24, DirMode `02775`, FileMode `0440`. Empty role strings are stored as NULL.
- Unity file [`/elements/001-hydrogen/hydrogen/tests/unity/src/config/config_blobs_test_load_blobs_config.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/config/config_blobs_test_load_blobs_config.c).
- Dead-code gate after `mkq`: 350 functions, none with a blob name.

### Lessons learned

- cppcheck `variableScope` fires when a loop index is declared above the block that uses it. Write `for (size_t i = 0; ...)`.
- `PROCESS_SENSITIVE` logs the first five characters of a key plus `...`. A four-character value such as `QQ==` appears in the load log. The error line is `Key must decode to 32 bytes` and carries no key bytes. The dump uses `*****`.
- A failed `${env.NAME}` leaves the string NULL. A present `Key` is detected from the JSON field.
- A rebuild that leaves a stale `.gcda` makes libgcov refuse the new run (`overwriting an existing profile data with a different checksum`). Delete that `.gcda` before reading a percentage.
- `initialize_config_defaults` still skips the Chat initializer. The blobs initializer is called.

### Handoff

- Phase 2 owns path, encryption, and unlock. Keep `stat` and `mkdir` out of `load_blobs_config`. A missing key is a successful load here. Phase 2 marks that store down.
- `BlobStoreConfig` stores 32 raw key bytes plus `KeySet`.
- The store cap is `BLOBS_MAX_STORES` (8). Two stores may use the same root. The log must not say that they share.
- Before Phase 3, re-check file 1528 and QueryRefs 181–183. They were free at this close.
- Test 74 and port 15750 are still free.
- `/docs/H/INSTRUCTIONS.md` waits for Phase 9.
- Unity coverage of `config_blobs.c` is already over the fence. `add_coverage.sh` waits on `build/coverage/src/config/config_blobs.c.gcov`.

## Phase 2 — Path, encryption, unlock

### Goal

Given a root, a key, and a plaintext hash, build the path, encrypt, decrypt, publish by `link`, and open or create the unlock file. No HTTP and no database.

### Entry gate

Phase 1 Status is complete and its Exit gate is green.

### Work items

- [x] 2.1 Path helpers. `sha256:abcd…` (64 hex) becomes `<Root>/sha256/ab/cd/<60 hex>`. Refuse a bad id. Temp and quarantine paths as locked.
- [x] 2.2 Encrypt and decrypt one buffer. Wrong key or a flipped ciphertext byte fails the tag. Overhead is 36 bytes. Magic `HBL1`.
- [x] 2.3 Publish: write `<Root>/tmp/<uuid>.part`, `fsync`, `link` into the final path, `fchmod` to the store's file mode. Existing path with the same length and a valid tag: delete the temp and report already present. Existing path with a different length: leave it, return conflict. Bad tag: move the file to quarantine and publish.
- [x] 2.4 Unlock: decrypt `<Root>/.blob-unlock` once. Create it when missing. Do not replace it when decryption fails. `mkdir` of `sha256/`, `tmp/`, and `quarantine/` uses `DirMode` and inherits the directory group.
- [x] 2.5 Startup sweep deletes `tmp/*.part` older than `TempMaxAgeHours`.
- [x] 2.6 Unity tests on a temporary directory, including two publishes of the same plaintext (one file), a bad tag, and a failed unlock. No `static` functions in `src/`.
- [x] 2.7 `mkt` if a `src/` file was added, then `mkp`. Coverage fence for every new file.

### Done means

A temp directory holds one ciphertext for two publishes, a wrong key fails the unlock, and a tampered file is quarantined.

### Exit gate

Named `mku` binaries green, `zsh -ic 'mkp'`, coverage fence met.

### Status

**Complete** (2026-12-12). The first `zsh -ic 'mkt'` compiled the new `src/` files and stopped in the store Unity file (`-Wdiscarded-qualifiers`, `-Wformat-truncation`). After those test fixes, `zsh -ic 'mkq'` exited 0. `zsh -ic 'mku blob_path_test_object_path'` passed 4 tests, `blob_crypto_test_encrypt` passed 3, and `blob_store_test_publish` passed 8, all with 0 failures. `zsh -ic 'mkp'` reported no issues in 2,295 files.

Unity gcov, with no blackbox file yet: `blob_path.c` 91.03% of 78 lines, `blob_crypto.c` 94.74% of 95 lines, `blob_store.c` 79.84% of 367 lines (293 covered). The first two are under 100 instrumented lines and above 50%. The store file is above 75%. `extras/add_coverage.sh` still needs `build/coverage/src/blob/blob_path.c.gcov`, `blob_crypto.c.gcov`, and `blob_store.c.gcov`.

The unlock plaintext is the exact bytes `hydrogen-blob-unlock-v1` (`BLOB_UNLOCK_PLAINTEXT`). GCM additional data is the 8-byte magic followed by the key id.

### Accomplished

- [`/elements/001-hydrogen/hydrogen/src/blob/blob.h`](/elements/001-hydrogen/hydrogen/src/blob/blob.h), [`blob_path.c`](/elements/001-hydrogen/hydrogen/src/blob/blob_path.c), [`blob_crypto.c`](/elements/001-hydrogen/hydrogen/src/blob/blob_crypto.c), and [`blob_store.c`](/elements/001-hydrogen/hydrogen/src/blob/blob_store.c).
- `startup_hydrogen` calls `blob_stores_open` after the launch plan is approved and before `launch_registry_subsystem`. A down store does not stop startup. `Enabled` false does not touch the disk. Ready state is the file-scope array `g_blob_ready`, read by `blob_store_is_ready`. It is not a field on `BlobStoreConfig`.
- Publish opens the temp at `0660`, writes, `fsync`s, `fchmod`s to `FileMode`, then `link`s. A same-length valid tag with different plaintext is quarantined. A symlink at the hash path is renamed into quarantine and the real bytes are published. A different length on a regular file is left in place.
- Directories `sha256/`, `tmp/`, `quarantine/`, and the fanout pair are `fchmod`'d to `DirMode` only when this call created them. The root is not created and not `chmod`'d.
- Unity files [`blob_path_test_object_path.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/blob/blob_path_test_object_path.c), [`blob_crypto_test_encrypt.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/blob/blob_crypto_test_encrypt.c), and [`blob_store_test_publish.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/blob/blob_store_test_publish.c).
- Dead-code gate after `mkq`: 361 functions. Eleven blob names are new and are not in the baseline: `blob_classify_existing`, `blob_commit`, `blob_fsync_parent`, `blob_id_ok`, `blob_mkdir_fanout`, `blob_object_path`, `blob_plaintext_id`, `blob_publish`, `blob_quarantine_move`, `blob_quarantine_path`, `blob_store_is_ready`.

### Lessons learned

- `snprintf` of a `PATH_MAX` buffer plus a suffix trips `-Wformat-truncation`. `blob_join` already returns false when the result does not fit.
- `BlobStoreConfig.Name` and `Root` are `char *`. A string literal assignment fails `-Wdiscarded-qualifiers`. The test keeps a mutable array.
- `blob_store.c` was 73.02% (268 of 367) after the first store test. Guard calls, a symlink at the hash path, a same-length foreign ciphertext, a missing `tmp/`, and `mkdir` of a missing parent brought it to 79.84%.
- A rebuilt Unity binary with a stale `.gcda` makes libgcov refuse that file (`overwriting an existing profile data with a different checksum`). Delete that `.gcda`. The store object was not rebuilt, so its profile still merged.
- `blob_create_unlock` saves `link`'s errno before `unlink`. A later `unlink` would replace `EEXIST`, and the store would stay down even though the winner file exists.

### Handoff

- Phase 3 re-checks file 1528 and QueryRefs 181–183 on disk before writing the packet. Do not apply the migration. A missing key is a successful config load and a down store.
- The unlock plaintext is `hydrogen-blob-unlock-v1`. Later puts and gets do not read the unlock file. Phase 2 opens it only from `blob_stores_open`.
- `blob_publish` and the helpers only it reaches are dead in the server binary until Phase 4. `blob_store_is_ready` is dead until a caller in the server reads it. Do not add those names to `tests/.deadcode-baseline.txt` and do not add a keep-alive pointer.
- `load_blobs_config` still does not `stat` or `mkdir`. The root is created by the admin.
- `/docs/H/INSTRUCTIONS.md` waits for Phase 9. Test 74 and port 15750 were free at the Phase 1 close. Re-check them before Phase 6.

## Phase 3 — Helium registry packet

### Goal

Ship the `blobs` table and QueryRefs 181–183 as an Acuranzo migration. Hand the packet to the owner. Do not apply it.

### Entry gate

Phase 2 Status is complete. Re-check the next free file and QueryRef on disk. If 1528 or 181–183 are taken, stop and amend the locks before writing the file.

### Work items

- [x] 3.1 Add the next free `acuranzo_NNNN.lua` (snapshot: `acuranzo_1528.lua`). Columns as in the registry lock. Cross-engine macros. Register is insert-if-absent and safe when two callers race. A duplicate primary key is not an error for the caller.
- [x] 3.2 QueryRefs 181, 182, and 183, or the next three free numbers if the snapshot moved. `internal_sql`. No lookup family.
- [x] 3.3 Lua header CHANGELOG. `zsh -ic` Test 98 (luacheck) on the new file.
- [x] 3.4 Regenerate the payload so a later boot can see the migration.
- [x] 3.5 Hand the packet to the owner. Do not run SchemaTool or SchemaHelper apply.

### Done means

The owner has the packet and has accepted it. Test 98 is green for the new file.

### Exit gate

Test 98 green. Owner's written acceptance of the packet. Apply to a live product database is the owner's act, not this phase's command. Phase 4 waits on that acceptance.

### Status

**Complete** (2026-12-12). The owner accepted the packet in writing and said to start Phase 4. Test 98 was already green (744 files). Nothing was applied. Apply order remains 1528, 1529, 1530, 1531.

### Accomplished

- Disk re-check before the files: `acuranzo_1528.lua` was absent, and the only `cfg.QUERY_REF` in the 180s was `"180"` in `acuranzo_1526.lua`. QueryRefs 181–183 were free. The locks were not amended.
- Four files, because the guide allows one caller-facing QueryRef per file. [`acuranzo_1528.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1528.lua) creates `blobs`. [`acuranzo_1529.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1529.lua) is QueryRef 181. [`acuranzo_1530.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1530.lua) is 182. [`acuranzo_1531.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1531.lua) is 183. No lookup family.
- `zsh -ic './tests/test_98_luacheck.sh'` passed: 2 tests, 0 failures, 744 files. `payloads/payload-generate.sh` 4.6.0 finished and packed 456 Acuranzo files.
- Generated SQL for postgresql, sqlite, mysql, db2, mariadb, firebird, and mssql has no unsubstituted `${...}`. sqruff passed on postgresql, sqlite, mysql, and db2 for all four files. The full Test 31 harness still exits before linting because `database_yugabytedb.lua` is absent. That file was already absent. MariaDB has no `.sqruff_mariadb`. Firebird and MSSQL are skipped by Test 31 after generation.

### Lessons learned

- The phase names one snapshot file and three QueryRefs. One QueryRef per file means four migrations: 1528 is the table and has no `cfg.QUERY_REF`.
- `id` is `${VARCHAR_100}`. There is no VARCHAR_71 macro. `content_type` is `${VARCHAR_500}`. There is no VARCHAR_250 macro, and `${TEXT}` is 250 or 255 characters on several engines. `created_at` is the audit column inside `${COMMON_CREATE}`. That block also adds valid_after, valid_until, created_id, updated_id, and updated_at.
- Insert-if-absent is not one statement. PostgreSQL, YugabyteDB (the postgresql dialect), and SQLite use `ON CONFLICT (id) DO NOTHING`. MySQL and MariaDB use `INSERT IGNORE`. MSSQL uses `MERGE` with `HOLDLOCK`. DB2 and Firebird use `MERGE` and can both miss under a race. The primary key then raises. Phase 4 treats that unique violation as created false.
- Affected rows are the created flag. A new row is a positive count. A duplicate is zero. The SQL does not return a created column and does not update the existing row.
- Test 31 cannot start while `ENGINES` includes `yugabytedb` and `helium/database_yugabytedb.lua` does not exist. The per-engine generate and sqruff checks above are the validation this packet received.

### Handoff

- The owner accepted the packet on 2026-12-12. Apply is still the owner's act. SchemaTool and SchemaHelper were not run.
- Apply order is 1528, 1529, 1530, 1531. Reverse order is 1531, 1530, 1529, then 1528. Reverse of a QueryRef deletes only that `TYPE_INTERNAL_SQL` row. Reverse of 1528 drops `blobs` and does not delete those query rows.
- Phase 4 reads affected_rows. Positive means created true. Zero means created false and the old content_type stays. A unique-violation from the DB2 or Firebird MERGE is created false. Do not expect a RETURNING created flag.
- Parameters, each used once: Register binds `ID`, `BYTE_LEN`, and `CONTENT_TYPE`. Get binds `ID`. List has no parameters. `content_type` is NOT NULL, so bind a string.
- Next free Acuranzo file is 1532. Next caller-facing QueryRef is 184.
- `load_blobs_config` still does not `stat` or `mkdir`. Do not baseline the dead publish helpers. Phase 4 is the caller that was waiting on this acceptance.

## Phase 4 — Store core

### Goal

One C operation publishes the ciphertext and then inserts the registry row, and the inverse reads the row and then decrypts. HTTP is not in this phase. The database is behind a seam so Unity does not need a live engine.

### Entry gate

Phase 3 Status is complete (packet accepted).

### Work items

- [x] 4.1 Repository functions for QueryRefs 181 and 182, constants in a header. The seam records call order.
- [x] 4.2 Put: hash while streaming to the temp file, publish, then register. Success only after the insert. Insert failure leaves the file in place. A retry registers and returns `created: false`.
- [x] 4.3 Probe: stat, verify the tag on a hit, insert when the caller is a writer and the file is valid, return the token fields when the file is absent and `byte_len >= ProbeMinBytes`.
- [x] 4.4 Get: row missing means not found, even if the file is on disk. Row present and tag valid returns the plaintext and the sniffed type.
- [x] 4.5 Refuse a body over `MaxBytes` while streaming, and refuse when free space is under `MinFreeBytes`. Honor `MaxConcurrent` with a counter the tests can saturate.
- [x] 4.6 Unity: new file, duplicate, insert-fails-then-retry, poisoned file, missing row, oversize. `mkt` if a file was added, then `mkp`. Coverage fence.

### Done means

The seam shows publish before insert, a second put does not write a second file, and a get without a row returns not found.

### Exit gate

Named `mku` binaries green and `zsh -ic 'mkp'`.

### Status

**Complete** (2026-12-12). The owner accepted the Phase 3 packet and said to start Phase 4. Apply of 1528–1531 remains the owner's act.

### Accomplished

- [`blob_repo.h`](/elements/001-hydrogen/hydrogen/src/blob/blob_repo.h) holds `BLOB_QREF_REGISTER` (181) and `BLOB_QREF_GET` (182). QueryRef 183 is not called. The executor seam records the call, and the default executor submits that QueryRef on the caller's database. A unique-violation string is `BLOB_REPO_DUPLICATE` (created false). Other insert errors are not success.
- [`blob_core.c`](/elements/001-hydrogen/hydrogen/src/blob/blob_core.c) puts, probes, and gets. Put hashes into a heap buffer capped at `MaxBytes`, then `blob_publish` encrypts and links, then register runs. The seam sees the file already present. A second put leaves one file and returns created false. An insert error leaves the file. The retry registers and returns created false. Get with an empty row returns not found and does not open the file. A valid row returns the plaintext and the stored content type.
- Probe of a valid file registers only when the caller is a writer. A miss at or above `ProbeMinBytes` returns the token fields (store, id, byte length, expiry now plus 900 seconds) and does not HMAC them. A bad tag is quarantined and then treated as absent. A size mismatch is left in place.
- Oversize stops while reading and does not publish. Free space under `MinFreeBytes` is `BLOB_STATUS_LOW_SPACE`. `MaxConcurrent` is a counter put and probe acquire. Get does not take a slot.
- The 41 tests are split so each file stays under the 1,000-line cap. [`blob_core_test_repo.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/blob/blob_core_test_repo.c) is 13 tests (helpers and the repository seam). [`blob_core_test_put.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/blob/blob_core_test_put.c) is 28 tests (put, get, and probe). The shared fixture is [`blob_core_test_support.h`](/elements/001-hydrogen/hydrogen/tests/unity/src/blob/blob_core_test_support.h). 0 failures. `blob_path_test_object_path` (4), `blob_crypto_test_encrypt` (3), and `blob_store_test_publish` (8) also passed. `mkp` is clean on 2,301 files.
- Unity gcov: `blob_core.c` 94.94% of 435, `blob_repo.c` 91.27% of 252, `blob_path.c` 90.80% of 87. `blob_store.c` stayed 79.84% of 367. `blob_crypto.c` stayed 94.74% of 95. No blackbox `.gcov` for these files yet.

### Lessons learned

- "Hash while streaming to the temp file" is not a plaintext spool. The bytes stay in a heap buffer capped at `MaxBytes`. `blob_publish` encrypts that buffer, writes ciphertext to `tmp/*.part`, and links it. A crash must not leave plaintext on disk. Incremental AES-GCM is not required: `blob_encrypt` is whole-buffer and `MaxBytes` is at most 100 MiB.
- Affected rows are the created flag. Positive is created true. Zero, or `BLOB_REPO_DUPLICATE`, is created false and the put still succeeds. Any other insert error leaves the file and the put is not success.
- `generate_query_id` is declared in [`query.h`](/elements/001-hydrogen/hydrogen/src/api/conduit/query/query.h). The Unity build of the conduit object returns the mock, which is NULL until a test sets it, so a NULL query-id hook is `SUBMIT_FAILED` without a live queue.
- gcc `-Werror=array-parameter` treats `char *` and `char id[N]` as different. The definition uses the header's array type.
- String literals cannot be assigned to `char *` fields under `-Wdiscarded-qualifiers`. The Unity fixtures use mutable buffers.
- The dead-code list grew from 361 to 398. The new names are the store core and the repository seam. They stay off `tests/.deadcode-baseline.txt`. The server still does not call them. Phase 5 is that caller.

### Handoff

- Phase 5 is REST. It maps the core statuses: oversize 413, low disk 507, busy 503, down store 503, size conflict 409. HMAC of the probe token (JWT secret, 15 minutes, not single-use) is Phase 5. The core already returns store, id, byte length, and `expires_at`.
- Empty `WriteRoles` is enforced at HTTP, not inside the core. The core takes a writer bool.
- QueryRefs 181 and 182 are compiled in. 183 stays unused until reconcile. Apply of 1528, 1529, 1530, 1531 is still the owner's act.
- `load_blobs_config` still does not `stat` or `mkdir`. Do not baseline the dead blob names.

## Phase 5 — REST

### Goal

Expose probe, put, get, and info on the API. One call does the file and the row. Roles match the locks.

### Entry gate

Phase 4 Status is complete and its Exit gate is green.

### Work items

- [x] 5.1 Route `/api/blob/` from the API dispatcher to `src/api/blob/`. JWT required. Database name comes from the token's `database` claim. A missing claim is 401.
- [x] 5.2 Probe and put call the Phase 4 core. The HTTP token is verified here: HMAC, store, hash, length, expiry at the start of the put. A large put without it is 403. A small put needs no token.
- [x] 5.3 Empty `WriteRoles` refuses `PUT` with 403 and passes writer false into probe, so a hit is 200 with `created: false` and no insert. A listed role allows the insert and the put. Get and info require only a valid JWT plus a registry row. Info returns `id`, `byte_len`, `content_type`, `created_at`. No names.
- [x] 5.4 A down store returns 503. Oversize returns 413. Size conflict returns 409. Low disk returns 507.
- [x] 5.5 Unity for token accept/reject, role refusal, and the JSON shape. Do not require a live socket. `mkp` after `mkt` if a file was added. Coverage fence.

### Done means

The handler tests show a large put rejected without a token, a small put accepted, and info carrying a single object.

### Exit gate

Named `mku` binaries green and `zsh -ic 'mkp'`.

### Status

**Complete** (2026-12-14). The HTTP lock in this file is what the handler implements. Apply of 1528–1531 remains the owner's act.

### Accomplished

- [`blob_token.c`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_token.c) signs and checks the probe token. The signed text is the store, the `sha256:` id, the decimal byte length, and the decimal expiry, joined by newlines with no trailing newline. The `token` value is the decimal expiry, a dot, and the unpadded base64url HMAC-SHA256, keyed with `API.JWTSecret`. Lifetime is 900 seconds. A large put without a matching token is 403. A small put needs no token.
- [`blob_http.c`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_http.c) serves probe, put, get, and info. [`api_service.c`](/elements/001-hydrogen/hydrogen/src/api/api_service.c) sends every `blob/` path to `handle_blob_request` and requires a Bearer header. Probe POST is the only blob path the JSON buffer accepts. A raw PUT stays on `BlobUpload`. [`web_server_request.c`](/elements/001-hydrogen/hydrogen/src/webserver/web_server_request.c) calls `blob_upload_release` before the unknown-magic free.
- Empty `WriteRoles` makes PUT 403. A probe hit with writer false is 200, `created: false`, and does not insert. Get and info ignore `WriteRoles`. Info is one object: `id`, `byte_len`, `content_type`, `created_at`. [`blob_copy_created_at`](/elements/001-hydrogen/hydrogen/src/blob/blob_core.c) copies that column off the QueryRef 182 row before the row is released. No new QueryRef.
- Status map: missing or bad JWT 401, no role or bad token 403, unknown store and a get miss 404, empty body and bad probe JSON 400, wrong method 405, size conflict 409, oversize 413, low disk 507, busy 503 `"busy"`, down store 503 `"unavailable"`.
- Unity: `blob_token_test_accept` 6 tests, `blob_http_test_serve` 34 tests, both 0 failures. `blob_core_test_put` 28 and `blob_core_test_repo` 13 still pass after the `created_at` copy. `mkq` exited 0. The dead-code list fell from 398 to 354. Those names stay off `tests/.deadcode-baseline.txt`. `mkp` is clean on 2,306 files.
- Unity gcov, no blackbox `.gcov` for these files yet: `blob_http.c` 78.86% of 440, `blob_token.c` 92.38% of 223, `blob_core.c` 95.14% of 453.

### Lessons learned

- The HTTP lock wins where work item 5.3 used to say an empty role list returns 403 for a probe hit. The hit is 200 with `created: false`. PUT is the call that returns 403.
- The API JSON buffer stops at 10 MiB. Blob `MaxBytes` can be 100 MiB, so only probe POST uses that buffer. The PUT body is `BlobUpload`, and `request_completed` has to release that magic or the nested buffer leaks.
- `blob_api_serve` checks the method before the database claim. GET on a probe path is 405.
- The MHD queue and the handler need a connection object. The Unity link already provides weak MHD stand-ins, so a dummy connection covers the queue, the 401 paths, and a small put. The JWT-success half of `blob_api_put_first` and `blob_api_handle_immediate` still needs a signed token. The file stays above the 75 percent fence without a socket.
- `created_at` is already on QueryRef 182. Copy it into `BlobResult` before `json_decref`. A missing column leaves the field empty and does not fail get.
- The dead-code list shrank because REST calls the store core. That drop is the point of this phase. Do not add the names to the baseline.

### Handoff

- Phase 6 is Test 74, one Hydrogen process and one fresh SQLite database. Re-check that port 15750 is free. Test 73 holds WebServer 15730–15738 and MCP 15740–15748. Group 7 runs in parallel.
- `WriteRoles` in that config is a token the test JWT carries, often `"1"`. Do not call QueryRef 127 to turn a name into an id.
- Apply of 1528, 1529, 1530, and 1531 is still the owner's act. Test 74 is the first blackbox that hits a live engine. `acuranzo_1532.lua` is already Mcp.Server. The next free Acuranzo file is 1533. The next caller-facing QueryRef is 184. Phase 6 adds no migration.
- `load_blobs_config` still does not `stat` or `mkdir`. Do not baseline the dead blob names. The list is 354.

## Phase 6 — Blackbox Test 74

### Goal

One Hydrogen process, one fresh SQLite database, proves the HTTP path against a real archive directory.

### Entry gate

Phase 5 Status is complete. Re-check that port 15750 is free inside test group 7. Test 73 holds 15730–15748.

### Work items

- [x] 6.1 `tests/test_74_blob.sh` and `tests/configs/hydrogen_test_74_sqlite.json`. `WebServer.Port` 15750. `Blobs.Enabled` true. One store, a temporary root, `WriteRoles` set to the role the test user has. Key from the test environment.
- [x] 6.2 Subtests: small put, second put of the same bytes returns `created: false` and the directory still has one file, get returns the plaintext, info returns one object, missing JWT is rejected, empty `WriteRoles` on a second config refuses put, probe plus token plus a body at `ProbeMinBytes` succeeds, a tampered ciphertext is not returned as plaintext.
- [x] 6.3 Two store names, one root: the second store's put of the same bytes does not add a file.
- [x] 6.4 Update the test inventory in [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md) and [`/docs/H/tests/TESTING.md`](/docs/H/tests/TESTING.md) in this same change. Add `docs/H/tests/test_74_blob.md` in that same change, then link it from those inventories.
- [x] 6.5 `zsh -ic 'mks'`. Run Test 74. `TEST_COUNTER` stays library-owned. One `print_result` per `print_subtest`.

### Done means

Test 74 passes, including the single-file check after two puts.

### Exit gate

`zsh -ic 'mks'` and `tests/test_74_blob.sh` green. Record the pass count and the elapsed time in Status.

### Status

**Complete** (2026-12-14). Test 74 version 1.0.1: 21 tests, 21 pass, 0 fail, 3.174s. `zsh -ic 'mks'` (Test 92): 223 scripts, 3 pass, 0 fail, 28.934s. No new file number, QueryRef, or lookup id.

Variances: work item 6.1 says one store, and 6.3 requires two. The agreed shape is two stores, `mail` and `share`, on one root. `MinFreeBytes` is 0. `ProbeMinBytes` stays 1048576. The small body is [`sample.png`](/elements/001-hydrogen/hydrogen/tests/artifacts/images/sample.png) (186126 bytes, `image/png`). The probe body is [`3DBenchy.3mf`](/elements/001-hydrogen/hydrogen/tests/artifacts/uploads/3DBenchy.3mf) (3084864 bytes, sniffed `application/zip`). The config omits `LOGINID`. The live database is a private copy of `hydrodemo.sqlite` with `AutoMigration` true. The owner applied 1528–1531 before the run. The agent did not apply them.

Two product defects showed up in the blackbox and were fixed here. `is_api_request` accepts a long remainder, so `/api/blob/{store}/{64 hex}` reaches the handler. `handle_request` dispatches PUT when `get_endpoint_for_url` matches. `mkq` after each C edit exited 0. The dead-code list stayed at 354. `mkp` is clean on 2,306 files. Unity: `api_service_test_is_api_request` 13 tests, `web_server_request_test_handle_request` 5 tests, both 0 failures.

### Accomplished

- [`test_74_blob.sh`](/elements/001-hydrogen/hydrogen/tests/test_74_blob.sh) (1.0.1) and [`hydrogen_test_74_sqlite.json`](/elements/001-hydrogen/hydrogen/tests/configs/hydrogen_test_74_sqlite.json). WebServer port 15750. One process at a time. The writer uses `WriteRoles` `"1"` (mailadmin, account 5, role id 1). The second config clears `WriteRoles` and reuses the port, the SQLite copy, the root, and the key. The key is 32 random bytes, standard base64, in `${env.HYDROGEN_TEST_BLOB_KEY}`.
- Subtests: missing JWT is 401. The PNG put is 200, `created` true, one file under `sha256/`. The second put is 200, `created` false, still one file. GET matches the PNG. Info is one object: `id`, `byte_len`, `content_type`, `created_at`. The `share` put of the same PNG is 200, `created` false, still one file. Probe of the 3MF is 404 with `token`, then PUT with `Blob-Token` is 200, `created` true, `application/zip`, two files, and GET matches. A flipped ciphertext byte makes GET 500, and the body is not the plaintext. Empty `WriteRoles` makes PUT 403, and the file count stays 2.
- Inventory: [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md), [`/docs/H/tests/TESTING.md`](/docs/H/tests/TESTING.md), [`/elements/001-hydrogen/hydrogen/tests/README.md`](/elements/001-hydrogen/hydrogen/tests/README.md), and [`/docs/H/tests/test_74_blob.md`](/docs/H/tests/test_74_blob.md). SITEMAP and STRUCTURE wait for Phase 9.
- [`is_api_request`](/elements/001-hydrogen/hydrogen/src/api/api_service.c) accepts any `/prefix/service/rest` with a non-empty remainder. `is_api_endpoint` still rejects a remainder of 32 characters or more. [`handle_request`](/elements/001-hydrogen/hydrogen/src/webserver/web_server_request.c) forwards PUT to a registered endpoint. A PUT with no registered endpoint still returns 400.
- Commands that passed: `zsh -ic 'mku api_service_test_is_api_request'` (13/0), `zsh -ic 'mku web_server_request_test_handle_request'` (5/0), `zsh -ic 'mkq'` twice (2m 38s, then 2m 33s; dead-code list 354 both times), `zsh -ic 'mkp'` twice (2,306 files; 9.311s, then 6.655s), `cmake --build build --target coverage` after each C edit, `tests/test_74_blob.sh` (21/21, 3.174s), `zsh -ic 'mks'` (223 scripts, 3/3, 28.934s).

### Lessons learned

- Connection `Parameters` override the query's `LOGINID`. A value pinned to the demo user made mailadmin authenticate as account 2. Test 74 omits `LOGINID`.
- `is_api_request` used to call `is_api_endpoint`. That helper copies the remainder into a 32-byte log buffer and returns false at 32 characters. The object URL never reached the API handler, and the webserver returned HTML 404. Routing now checks the prefix and a non-empty remainder itself. The log helper keeps its cap. Unity `api_service_test_is_api_endpoint` still expects a long endpoint to be false.
- `handle_request` forwarded only GET, HEAD, and POST. PUT fell through to "Method not supported" and returned HTTP 400 HTML, with no `handle_api_request` log line. A registered endpoint now receives the PUT body.
- `jq` `//` treats JSON false as empty. `.created // empty` hid `created: false` on a 200. The script uses `.created | tostring`, and a boolean check uses `.created == false`.
- Published files are mode 0440. The tamper step runs `chmod u+w` before it flips a byte.
- `blob_stores_open` runs before `STARTUP COMPLETE`. `READY FOR REQUESTS` arrives later, when the SQLite lead queue finishes migrations. The test waits for both, and for the log lines `Blobs store "mail" is open` and `Blobs store "share" is open`.
- `find_hydrogen_binary` prefers `hydrogen_coverage` in the project root. A C edit that only rebuilds the trial binary leaves Test 74 on the stale coverage binary. Rebuild the `coverage` target before the blackbox.

### Handoff

- Phase 7 is Lua `H.blob`. Start it in a new conversation.
- The owner applied `acuranzo_1528.lua` through `acuranzo_1531.lua` during this sitting. The agent did not run SchemaTool or SchemaHelper. `acuranzo_1532.lua` is Mcp.Server. The next free Acuranzo file is 1533. The next caller-facing QueryRef is 184. Phase 7 adds no migration.
- `load_blobs_config` still does not `stat` or `mkdir`. Do not baseline the dead blob names. The list is 354.
- Test 74 is on WebServer port 15750. Group 7 runs in parallel. Test 73 holds WebServer 15730–15738 and MCP 15740–15748.
- `H.blob` has no HTTP token and does not read `WriteRoles`. Put, probe, and get go through `blob_put`, `blob_probe`, and `blob_get`. Re-read the Phase 7 work items and the notes below before opting a store in.

Phase 7 notes, checked against the tree on 2026-12-14:

- The Lua lock is the shape. `scripts.options` carries `{ "blob": { "stores": ["mail"] } }`. Each function takes a store name. A body larger than that store's `MaxBytes` fails the call. `ProbeMinBytes` stays the HTTP threshold. Lua stats before publishing at every size.
- [`H_lua_parse_script_options`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) reads `sandbox` and `limits` only. A `blob` key is ignored today, and the parse still succeeds. [`H_LuaScriptOptions`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.h) has no store list. [`H_lua_create_context_ex`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) drops that struct after the sandbox step and calls `H_lua_install_api` with no options. The worker passes `entry->options_json` in. The store list has to remain with the Lua state.
- [`H_lua_install_api`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) installs every host table on every state. Its placeholder list has no `blob` name. Adding one would create an empty `H.blob` for every script. Work item 7.1 leaves the table unset when the options list no store. A call that names a store outside that list is the denied-store case, and the table is still present when some other store is listed.
- [`blob_api_find_store`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_api.h) resolves the name. The three core calls run [`blob_require_open`](/elements/001-hydrogen/hydrogen/src/blob/blob.h). A down store returns `BLOB_STATUS_DOWN`. An opted-in probe passes `writer` true, so a hit inserts the row. The HTTP path with an empty role list is the caller that passes writer false.
- [`blob_commit`](/elements/001-hydrogen/hydrogen/src/blob/blob_store.c) already `lstat`s the object. A matching file comes back `BLOB_PUBLISH_PRESENT`, and `blob_put` still registers the row. Lua keeps that path. It does not add a second writer.
- The owner locked the database on 2026-12-14. [`blob_http.c`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_http.c) copies `jwt.claims->database` into the core after `extract_and_validate_jwt`. Lua passes that same claim. [`conduit_script_claims_to_hydrogen`](/elements/001-hydrogen/hydrogen/src/api/conduit/script/script.c) stores it on `params._hydrogen.database` before the chunk runs. MCP copies the parent `_hydrogen` object into the child. `H.blob` reads the host-injected value and takes no database argument. A later write to the live `params` table does not retarget the row. [`orchestrator_resolve_database`](/elements/001-hydrogen/hydrogen/src/scripting/orchestrator.c) still names only the database that holds the script row. A job with no claim fails the call. `blob_put` already treats an empty database as `BLOB_STATUS_ERROR`. [`H_lua_job_context`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.h) has no database field, so the claim has to be snapshotted from the injected JSON.
- The Lua result uses the REST fields: `id`, `byte_len`, `content_type`, `created`. Info adds `created_at`. Get returns the plaintext. Call `blob_result_free` after the Lua string owns its copy. The default `MaxBytes` is 25 MiB, so the Lua string and the C buffer sit in the job together. The script memory ceiling can stop the job before the store ceiling does.
- A new file under `src/scripting/` needs a header prototype and `mkt`, then `mkp`. No `static` function. The Unity file is `<source>_test_<function>.c`, with a unique basename, under the 1,000-line cap. The coverage fence is the combined gate in [`/docs/H/CURIOSITIES.md`](/docs/H/CURIOSITIES.md). A scripting test that does not match the llm or mail-notify path branches gets the default Unity mocks. Do not `#define` a macro that branch already passes. The core fixture in `blob_core_test_support.h` is the pattern for a temp root and a 32-byte key.
- The dead-code list is 354. A function that `H_lua_install_api` calls is live. Leave an uncalled name off `tests/.deadcode-baseline.txt`.
- [`/docs/H/core/subsystems/scripting/lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), SITEMAP, and STRUCTURE wait for Phase 9. Phase 7 adds no migration. QueryRef 183 stays unused. The core already calls 181 and 182.

## Phase 7 — Lua `H.blob`

### Goal

A script with the store opted in can probe, put, and get through the C core. A script without the option cannot see `H.blob`.

### Entry gate

Phase 6 Status is complete and Test 74 is green.

### Work items

- [x] 7.1 Register `H.blob.probe`, `H.blob.put`, `H.blob.get`, and `H.blob.info` when `scripts.options` lists the store. Leave the table unset otherwise.
- [x] 7.2 Put hashes, stats, and publishes through the Phase 4 core. No HTTP token. A string over `MaxBytes` returns an error. The database is the JWT `database` claim, the same string REST passes to the core. The script does not pass a database argument. A missing claim fails the call.
- [x] 7.3 Unity: allowed store, denied store, duplicate put, get of the plaintext. `mkp`. Coverage fence for the new scripting file.

### Done means

An opted-in script stores a buffer and reads it back, and a second call does not create a second file.

### Exit gate

Named `mku` binary green and `zsh -ic 'mkp'`.

### Status

**Complete** (2026-12-15). `zsh -ic 'mku scripting_api_blob_test_put'`: 20 tests, 0 failures. `zsh -ic 'mku lua_context_test_script_options'`: 9 tests, 0 failures. `zsh -ic 'mkp'` (Test 91): 2,309 files, 2 pass, 0 fail, 7.238s, started 2026-12-15 00:15:43. No new file number, QueryRef, or lookup id. QueryRef 183 stays unused.

The first `mkt` failed one Unity file on a missing prototype for `H_lua_inject_job_params`. The test includes [`scripting_api.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api.h). `mkq` then exited 0 in 2m 59s. The dead-code list fell from 354 to 353. No blob name is on that list. Unity gcov of `scripting_api_blob.c` is 95.62% of 297 lines. The blackbox `.gcov` for this file does not exist. For a file the blackbox has never hit, that Unity figure is the combined coverage, and it clears the fence in [`/docs/H/CURIOSITIES.md`](/docs/H/CURIOSITIES.md) (100 or more instrumented lines, more than 75 percent). `extras/add_coverage.sh` still exits 1 until the blackbox file exists.

### Accomplished

- [`scripting_api_blob.c`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_blob.c) and [`scripting_api_blob.h`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_blob.h). `H.blob.probe`, `put`, `get`, and `info` are installed only when `blob_count` is at least 1. The placeholder list in `H_lua_install_api` has no `blob` name. An empty list leaves `H.blob` unset.
- [`H_LuaScriptOptions`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.h) holds `blob_count` and `blob_stores`. [`H_lua_parse_script_options`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) walks `blob.stores`, skips a non-string, a name that fails `blobs_store_name_ok`, a duplicate, and a name that does not fit, and stops at 8. [`H_lua_create_context_ex`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.c) calls `H_lua_install_blob` when the count is positive. `H_lua_create_context()` still passes NULL, so mail relay and the orchestrator do not install the table.
- The database claim is snapshotted in [`H_lua_inject_job_params`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_json.c) into a registry light-userdata key before `params` is published. A later write to `params._hydrogen.database` does not change the row. A missing, empty, or non-string claim returns "database claim missing". A claim of 256 characters or more returns "error" and is not truncated. There is no fallback to `Scripting.DefaultDatabase`.
- Put calls `blob_put` with `expected_id` NULL. Probe calls `blob_probe` with `writer` true. Get and info call `blob_get`. Success for put and probe is `id`, `byte_len`, `content_type`, and `created`. Info is `id`, `byte_len`, `content_type`, and `created_at`, and it does not include `created`. Get returns the plaintext bytes and then the content type. `blob_result_free` runs after the Lua string owns its copy. Errors are nil plus a string. A store outside the script's list is "store denied" before config lookup. An allowed name that is not configured is "not found". A body over `MaxBytes` is "too large". `ProbeMinBytes` is not consulted.
- MCP loads options with the source. [`H_lua_mcp_call`](/elements/001-hydrogen/hydrogen/src/scripting/scripting_api_mcp.c) creates the child with `H_lua_create_context_ex`. The async path stores the options on the scoreboard. The fetch hook still returns source only and leaves options NULL.
- Unity [`scripting_api_blob_test_put.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/scripting_api_blob_test_put.c) (20 tests): an allowed put uses the claim, a second put is `created` false and one file, get returns the plaintext, and a denied store makes no seam call. [`lua_context_test_script_options.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/scripting/lua_context_test_script_options.c) covers the parser and the unset table.
- Commands that passed: `zsh -ic 'mkq'` (2m 59s, dead-code list 353), `zsh -ic 'mku scripting_api_blob_test_put'` (20/0, run again after the missing-claim case gained a JSON `true`), `zsh -ic 'mku lua_context_test_script_options'` (9/0), `zsh -ic 'mkp'` (2,309 files, 2/2, 7.238s).

### Lessons learned

- Do not add `blob` to the `H_lua_install_api` placeholder list. That list creates an empty table on every state. Install from `H_lua_create_context_ex` only when `blob_count` is greater than 0.
- `H_lua_job_context` has no database field. The claim is copied from the injected JSON into the Lua registry inside `H_lua_inject_job_params`, which is the one function both the worker and the MCP child use. Reading the live `params` table would let the script retarget the row.
- `json_loads` is called with flags 0. Jansson then rejects a primitive root (`true`, a number, a string) as a parse error before the "root must be object or array" arm. That arm, and the snapshot call inside it, stay unexecuted. The empty and parse-fail arms already snapshot NULL. Do not pass `JSON_DECODE_ANY` to reach the arm. That would change params injection for every script.
- A store name longer than `BLOBS_NAME_MAX` cannot be on the allow-list. The call returns "store denied" before `blob_api_find_store`. An id longer than `BLOB_ID_TEXT_LEN` is "error".
- `byte_len` is checked after the allow-list, so a denied store still says "store denied", and before `blob_probe`, so a value above `INT_MAX` is not cast. Size against `MaxBytes` is left to the core.
- The Unity test does not include `blob_core_test_support.h`. Its static helpers have to be called from the file that includes them. The blob test keeps a small seam of its own. It also does not call `malloc`, `open`, `read`, `write`, or `close`. The test translation unit sees `USE_MOCK_SYSTEM` through `hydrogen.h`, and the project objects do not.
- The first `mkt` failed because the test called `H_lua_inject_job_params` without a visible prototype. The declaration is in `scripting_api.h`.
- Registry keys are `static const char` with no parameter list. The static-function gate matches `static` followed by `(`. File-scope state of that shape stays legal.
- `mkt` wipes `.gcda`. A Unity percentage read after that, for a file the new tests did not relink, is not the combined number. The options lines in `scripting_api_mcp.c` look uncovered in this sitting because the MCP tests use the fetch hook and were not re-run. The new file's 95.62% is the number that matters for this fence.
- Two stores can share one root and one 32-byte key. `blob_stores_open` on the second decrypts the unlock file the first created. The Unity fixture uses `MaxBytes` of 1 MiB and `ProbeMinBytes` of 1. The product default stays 1048576.

### Handoff

- Phase 8 is the reconcile report. Start it in a new conversation. QueryRef 183 is already List in `acuranzo_1531.lua`. The core does not call it yet. Do not add a migration. `acuranzo_1532.lua` is Mcp.Server. The next free Acuranzo file is 1533. The next caller-facing QueryRef is 184.
- Do not apply a migration. The owner applied 1528–1531. The agent does not run SchemaTool or SchemaHelper.
- `load_blobs_config` still does not `stat` or `mkdir`. Do not baseline blob names. The dead-code list is 353.
- Test 74 stays [`tests/test_74_blob.sh`](/elements/001-hydrogen/hydrogen/tests/test_74_blob.sh) version 1.0.1 on WebServer port 15750. Group 7 runs in parallel. Test 73 holds WebServer 15730–15738 and MCP 15740–15748. `find_hydrogen_binary` prefers `hydrogen_coverage`. After a C edit, rebuild `cmake --build build --target coverage` from `HYDROGEN_ROOT` before Test 74. `jq` `//` treats JSON false as empty. The script uses `.created | tostring`.
- `AdminRoles` is the reconcile gate. Empty `AdminRoles` is 403. The report lists failing rows only. No delete and no directory walk. `WriteRoles` stays on the REST write path and is not read by `H.blob`.
- [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), SITEMAP, and STRUCTURE wait for Phase 9.
- `H.blob` is present only when `scripts.options` lists at least one store, `{ "blob": { "stores": ["mail"] } }`. The database is the snapshotted JWT claim. A missing claim fails the call. Probe passes `writer` true. There is no HTTP `Blob-Token`.

Phase 8 notes, checked against the tree on 2026-12-15:

- [`blob_repo.h`](/elements/001-hydrogen/hydrogen/src/blob/blob_repo.h) defines `BLOB_QREF_REGISTER` 181 and `BLOB_QREF_GET` 182. There is no list constant. The header comment says QueryRef 183 is not called. [`acuranzo_1531.lua`](/elements/002-helium/acuranzo/migrations/acuranzo_1531.lua) is already applied. Its SQL is `SELECT id, byte_len FROM blobs ORDER BY id`, with no parameters and no store name. `query_type_a28` is `TYPE_INTERNAL_SQL`. Do not add a migration. Add the constant beside 181 and 182, and follow `blob_repo_get`.
- [`blob_api_parse`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_token.c) accepts `blob/{store}/probe`, `blob/{store}/{64 hex}`, and `blob/{store}/{64 hex}/info`. `blob/mail/reconcile` fails the parse, so the handler answers 404. The new kind sits beside `BLOB_API_PROBE`. It is POST, and [`blob_api_immediate`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_http.c) must treat it as immediate so it does not enter the PUT upload buffer. [`blob_api_method_ok`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_token.c) returns false for a kind it does not know.
- `AdminRoles` is loaded, dumped, and blanked to NULL when the string is empty. Nothing reads it. [`blob_api_role_listed`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_token.c) is the matcher `WriteRoles` already uses: a NULL or empty list is false, JWT roles are comma-separated whole tokens, and a token longer than 63 characters does not match. Reuse it. Do not call QueryRef 127. Test 74 sets `WriteRoles` to `"1"` and does not set `AdminRoles`. The mailadmin JWT carries role `"1"`.
- Do not call `blob_probe`, `blob_get`, or `blob_load_plain` for the check. `blob_probe` moves a bad tag or a non-regular file into `quarantine/` and then reports not found. `blob_load_plain` returns `BLOB_STATUS_ERROR` for a missing file, a short file, and a bad tag, and it does not say which. Reconcile `lstat`s, compares the size with `byte_len + BLOB_OVERHEAD` (36), and calls `blob_decrypt` only when the length matches. It does not rename, unlink, or write. The list is this database's rows. The file check uses the named store's root. Mail and share share one root in Test 74, so the same rows are visible from either store. The report does not walk `sha256/` and does not list a file that has no row.
- The plan does not name the JSON keys or the success status. The other blob JSON successes are HTTP 200. Confirm the body before editing. The SQL returns only `id` and `byte_len`, and the three Unity cases have to be distinguishable. A healthy row is absent. An empty list is a successful report. The owner agreed the body later the same day, before the edit. The Phase 8 close records it. This sentence stays as the pre-edit reading.
- Test 74 is version 1.0.1, 21 subtests, WebServer port 15750. The tamper subtest flips the last byte of the PNG ciphertext and needs that file on disk. Put the new subtest after that one and before `blob_stop_current "writer"`: unlink the PNG, POST reconcile, and assert that id is reported and the 3MF id is absent. Unlink does not need `chmod`. The file mode is 0440, and the tamper helper already ran `chmod u+w` because it writes the file. The empty-`WriteRoles` check compares the file count with itself, so a count of 1 is fine. Do not start a third Hydrogen process for the 403. Unity covers empty `AdminRoles`. Bump `TEST_VERSION` and the version sentence in [`/docs/H/tests/test_74_blob.md`](/docs/H/tests/test_74_blob.md). `find_hydrogen_binary` prefers `hydrogen_coverage`. Rebuild `cmake --build build --target coverage` from `HYDROGEN_ROOT` after the C edit. `jq` for the body. One `print_result` per `print_subtest`.
- A new `.c` under `src/` needs `mkt`, then `mkp`. An edit to a file CMake already knows can use `mkq`. The dead-code list is 353. Do not baseline new names. The coverage fence is in [`/docs/H/CURIOSITIES.md`](/docs/H/CURIOSITIES.md). [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md), SITEMAP, and STRUCTURE wait for Phase 9. Phase 8 does not add `H.blob.reconcile`.

## Phase 8 — Reconcile report

### Goal

An admin call lists registry rows whose files are missing, the wrong length, or failing the tag. It changes nothing on disk.

### Entry gate

Phase 7 Status is complete.

### Work items

- [x] 8.1 Repository call for QueryRef 183. Compare each row to the file. Verify the tag when the length matches.
- [x] 8.2 `POST /api/blob/{store}/reconcile` requires `AdminRoles`. Empty `AdminRoles` is 403. The body of the response is the failing rows only. No delete, no directory walk.
- [x] 8.3 Unity: missing file, wrong length, bad tag, healthy row omitted.
- [x] 8.4 Extend Test 74 with one reconcile subtest: delete a ciphertext after put, reconcile reports that id, the other id is absent from the report.
- [x] 8.5 `mks` if the script changed, `mkp` if C changed. Re-run Test 74.

### Done means

Reconcile reports the broken row and leaves every file where it was.

### Exit gate

Named `mku` green, Test 74 green, `zsh -ic 'mkp'`.

### Status

**Complete** (2026-12-15). No new file number, QueryRef, or lookup id. QueryRef 183 was already List in `acuranzo_1531.lua`. `blob_repo_list` calls it. The payload was not regenerated.

The owner agreed the body before the edit: HTTP 200, a JSON array of the failing rows, each object `id`, `byte_len`, and `problem`. `problem` is `missing`, `wrong length`, or `bad tag`. A clean store is `[]`. The plan text had left the keys unpinned. That earlier note stays in the Phase 7 Handoff.

Variances. The Test 74 subtest runs after the tamper subtest and before `blob_stop_current "writer"`. It unlinks the PNG. The 3MF id is absent. Empty `AdminRoles` is covered by Unity. Test 74 does not start a third process. The empty-`WriteRoles` server keeps `AdminRoles` `"1"`.

`zsh -ic 'mku blob_core_test_reconcile'`: 9 tests, 0 failures. `zsh -ic 'mku blob_http_test_reconcile'`: 5 tests, 0 failures. `zsh -ic 'mku blob_token_test_accept'`: 6 tests, 0 failures. `zsh -ic 'mkp'` (Test 91): 2,311 files, 2 pass, 0 fail, 10.624s, started 2026-12-15 00:53:25. `zsh -ic 'mks'` (Test 92): 223 scripts, 3 pass, 0 fail, 35.016s. Test 74 version 1.0.2: 22 tests, 22 pass, 0 fail, 3.587s, started 2026-12-15 00:54:58, on `hydrogen_coverage`.

The first `mkt` failed two warnings in `blob_http_test_reconcile.c` (`-Wdiscarded-qualifiers` on `AdminRoles = ""`, `-Wpointer-sign` on `blob_plaintext_id`). Configure had finished. `mkq` then exited 0 in 3m 4s. The dead-code list stayed 353 of 3455. No blob name is on that list.

Combined gcov after the existing blob Unity binaries were re-run and Test 74 had written its blackbox `.gcda`: `blob_core.c` 92.93% of 580, `blob_repo.c` 90.73% of 259, `blob_http.c` 83.74% of 486, `blob_token.c` 92.44% of 225. Each file is over the 75 percent fence in [`/docs/H/CURIOSITIES.md`](/docs/H/CURIOSITIES.md). This is the blob Unity set plus Test 74. It is not a full-suite number.

### Accomplished

- [`blob_repo.h`](/elements/001-hydrogen/hydrogen/src/blob/blob_repo.h) defines `BLOB_QREF_LIST` 183 beside 181 and 182. [`blob_repo_list`](/elements/001-hydrogen/hydrogen/src/blob/blob_repo.c) submits that QueryRef with an empty parameter object. NULL, an empty database, or a NULL callback returns false and does not call the executor.
- [`blob_reconcile`](/elements/001-hydrogen/hydrogen/src/blob/blob_core.c) lists this database's rows, `lstat`s each file, and calls `blob_decrypt` only when the size is `byte_len + 36`. A missing file is `missing`. A regular file of the wrong size is `wrong length` and is not read. A matching length whose tag fails is `bad tag`. A healthy row is omitted. The call does not rename, unlink, quarantine, or write. A non-regular file, an `lstat` errno other than `ENOENT`, or a read that fails after the length matched fails the whole call with `BLOB_STATUS_ERROR`. A bad id or a `byte_len` outside 1..`BLOBS_MAX_BYTES_CEILING` fails the call before any file IO.
- [`blob_api_do_reconcile`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_http.c) checks `AdminRoles` with `blob_api_role_listed` before the core. Empty or unmatched roles are 403 `"forbidden"` and make no repository call. A listed role on a down store is 503 `"unavailable"`. Success is HTTP 200 and the JSON array. [`blob_api_parse`](/elements/001-hydrogen/hydrogen/src/api/blob/blob_token.c) accepts `blob/{store}/reconcile` as POST and as an immediate request. `blob_api_is_probe_path` stays probe-only, so reconcile has no buffered body. `api_service.c` was not edited.
- Unity [`blob_core_test_reconcile.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/blob/blob_core_test_reconcile.c) (9 tests) and [`blob_http_test_reconcile.c`](/elements/001-hydrogen/hydrogen/tests/unity/src/api/blob/blob_http_test_reconcile.c) (5 tests). The four-row core test keeps report order, leaves the three ciphertext files at their original sizes, and finds `quarantine/` empty. The HTTP test covers 403, 405, 404, 503, an empty array, and one `missing` object with the healthy id absent.
- [`hydrogen_test_74_sqlite.json`](/elements/001-hydrogen/hydrogen/tests/configs/hydrogen_test_74_sqlite.json) sets `AdminRoles` to `"1"` on `mail` and `share`. [`test_74_blob.sh`](/elements/001-hydrogen/hydrogen/tests/test_74_blob.sh) is version 1.0.2. The new subtest deletes the PNG ciphertext and requires one report object for that id. [`test_74_blob.md`](/docs/H/tests/test_74_blob.md) records the same case.
- Commands that passed: `zsh -ic 'mkq'` (3m 4s, dead-code list 353), the three `mku` runs above, `zsh -ic 'mkp'` (2,311 files, 2/2, 10.624s), `cmake --build build --target coverage`, Test 74 (22/22, 3.587s), `zsh -ic 'mks'` (223 scripts, 3/3, 35.016s). After `mkt` had wiped `.gcda`, `mku blob_core_test_put` (28/0), `mku blob_core_test_repo` (13/0), and `mku blob_http_test_serve` (34/0) were re-run so the combined percentages above include the older blob tests.

### Lessons learned

- Store open creates `quarantine/` in `blob_ensure_store_dirs`. "Nothing was moved" means that directory is empty. A check for a missing directory fails on a healthy store.
- Do not call `blob_probe` or `blob_load_plain`. Probe quarantines a bad tag. `blob_load_plain` returns one error for a missing file, a short file, and a bad tag.
- A non-regular path and an unexpected `lstat` errno fail the call. They are not a fourth `problem` string, and the file is left in place. `chmod 000` on the ciphertext makes `lstat` succeed and `open` fail. That is `BLOB_STATUS_ERROR`, and the row is not reported as `bad tag`.
- The role check runs before `blob_reconcile`. A 403 does not touch QueryRef 183. A down store with a listed role is 503.
- `json_array_append_new` decrefs the value when the append fails. The HTTP builder decrefs the object on a `json_object_set_new` failure and does not decref it again when the append fails.
- The test translation unit sees `USE_MOCK_SYSTEM` through `hydrogen.h`. Do not call `malloc`, `open`, `read`, `write`, or `close` from the test `.c`. `AdminRoles` is `char *`, so a string literal needs a `static char` buffer. `blob_plaintext_id` and `blob_encrypt` take `const unsigned char *`.
- `mkt` wipes `.gcda`. A percentage read from only the new tests, after that wipe, is not the fence. The first read was 70.27%, 57.47%, and 71.19%. Re-running the existing blob Unity binaries plus Test 74 is what cleared 75 percent. The lines that stay `#####` are allocation failures: a NULL accumulator, a NULL query result, `realloc` failure, `blob_copy_text` failure, a failed object path, a failed plaintext allocation, and the JSON builder's NULL returns. Do not add malloc-fault tests for them.
- The dead-code count stayed 353 while the denominator grew from 3450 to 3455. `blob_repo_list`, `blob_reconcile`, `blob_reconcile_take_list`, `blob_reconcile_free`, and `blob_api_do_reconcile` are called from the binary. Do not baseline them.
- `BlobReconcileAccum` is a file-scope typedef. `blob_reconcile_take_list` is non-static because the repository callback cannot be `static`. The new tests do not include `blob_core_test_support.h`.

### Handoff

- Phase 9 is docs and indexes. Start it in a new conversation. Do not change C, Lua, Helium, or Test 74. Do not apply a migration. Do not add `H.blob.reconcile`.
- The owner applied 1528–1531. `acuranzo_1532.lua` is Mcp.Server. The next free Acuranzo file is 1533. The next caller-facing QueryRef is 184. QueryRef 183 is called.
- `load_blobs_config` still does not `stat` or `mkdir`. The dead-code list is 353. Do not baseline blob names.
- Test 74 is version 1.0.2, 22 pass, 0 fail, 3.587s, WebServer port 15750. Group 7 runs in parallel. Test 73 holds WebServer 15730–15738 and MCP 15740–15748.
- Reconcile request: `POST /api/blob/{store}/reconcile`, JWT, no body. `AdminRoles` matches whole tokens in the `roles` claim, the same matcher as `WriteRoles`. Empty `AdminRoles` is 403 `"forbidden"`. Success is HTTP 200 and a JSON array. Each object is `id`, `byte_len`, `problem`. `problem` is exactly `missing`, `wrong length`, or `bad tag`. A clean store is `[]`. The call does not delete and does not walk `sha256/`.
- `H.blob` is `probe`, `put`, `get`, and `info`, installed only when `scripts.options` is `{ "blob": { "stores": ["mail"] } }` and `blob_count` is at least 1. The database is the snapshotted JWT `database` claim. Probe passes `writer` true. There is no HTTP `Blob-Token` and no `WriteRoles` check on that path. Info returns `created_at` and does not include `created`.
- Operator page: the `Blobs` section, root mode 2775, file mode 0440, the 32-byte key from the environment, the unlock file `.blob-unlock` at the root, with plaintext `hydrogen-blob-unlock-v1`, and the backup split (the directory without the key). Link it from [`/docs/H/README.md`](/docs/H/README.md). The plan does not pin the filename. Neighbor pages are [`/docs/H/api/oidc/OIDC_IDP_OPERATOR.md`](/docs/H/api/oidc/OIDC_IDP_OPERATOR.md) and [`/docs/H/core/configuration.md`](/docs/H/core/configuration.md).
- API page: probe, put, get, info, and reconcile. Neighbor is [`/docs/H/api/nats/nats_endpoints.md`](/docs/H/api/nats/nats_endpoints.md). Absolute links only.
- Point [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) at `H.blob`. Add dump label **X** (`Blobs`) to the configuration list in [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md), after V and before the W reservation. Do not add a launch row. The session copy of that file is a symlink.
- Update [`/docs/H/SITEMAP.md`](/docs/H/SITEMAP.md) and [`/docs/H/STRUCTURE.md`](/docs/H/STRUCTURE.md) when a path is added. The blob paragraph in [`/docs/H/plans/README.md`](/docs/H/plans/README.md) still says the next phase is Phase 6. Correct that sentence in Phase 9. Leave the plan in this folder until Phase 9 closes.
- The exit gate is `zsh -ic 'mkl'`.

## Phase 9 — Docs and indexes

### Goal

An operator can configure a store from the docs, and the indexes link to the new pages.

### Entry gate

Phase 8 Status is complete and Test 74 is green.

### Work items

- [x] 9.1 Operator page for the section, the shared group on the root, the key, the unlock file, and the backup split (directory without the key). Create the page in this phase and link it from the Hydrogen docs index.
- [x] 9.2 API page for probe, put, get, info, and reconcile. Absolute links only.
- [x] 9.3 Point [`/docs/H/core/subsystems/scripting/lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) at `H.blob`. Add the dump label **X** to the config list in [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md) without adding a launch row.
- [x] 9.4 Update [`/docs/H/SITEMAP.md`](/docs/H/SITEMAP.md), [`/docs/H/STRUCTURE.md`](/docs/H/STRUCTURE.md), and [`/docs/H/plans/README.md`](/docs/H/plans/README.md) if a path was added.
- [x] 9.5 `zsh -ic 'mkl'`.

### Done means

The new pages resolve, and the link check reports no missing links.

### Exit gate

`zsh -ic 'mkl'` green.

### Status

**Complete** (2026-12-15). Docs only. No C, Lua, Helium, or Test 74 change. No new file number, QueryRef, or lookup id. The plan file moved to [`/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md`](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md).

`zsh -ic 'mkl'` (Test 04) after that move: 367 files, 3178 links, 3178 found, exit 0.

### Accomplished

- [`blob_operator.md`](/docs/H/api/blob/blob_operator.md): the `Blobs` section, root mode `2775`, file mode `0440`, the 32-byte key, `.blob-unlock` with plaintext `hydrogen-blob-unlock-v1`, and the backup split (the directory without the key). Linked from [`/docs/H/README.md`](/docs/H/README.md) and from [`/docs/H/core/configuration.md`](/docs/H/core/configuration.md).
- [`blob_endpoints.md`](/docs/H/api/blob/blob_endpoints.md): probe, put, get, info, and reconcile. Absolute links only. [`/docs/H/core/API_OVERVIEW.md`](/docs/H/core/API_OVERVIEW.md) lists the five routes.
- [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) documents `H.blob.probe`, `put`, `get`, and `info`. There is no `H.blob.reconcile`. [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md) lists dump label **X** (`Blobs`) after V. The launch list is unchanged. W stays reserved.
- [`/docs/H/SITEMAP.md`](/docs/H/SITEMAP.md) and [`/docs/H/STRUCTURE.md`](/docs/H/STRUCTURE.md) list the new pages and this archive. [`/docs/H/plans/README.md`](/docs/H/plans/README.md) and [`/docs/H/plans/complete/README.md`](/docs/H/plans/complete/README.md) list the plan under completed plans. [`test_74_blob.md`](/docs/H/tests/test_74_blob.md) points here.

### Lessons learned

- `MinFreeBytes` is checked on put. A probe does not return 507. A put whose plaintext hash does not match the path is 500 `{"error":"error"}`. 409 is the size conflict.
- `created_at` is the registry timestamp string. The info page names the field and does not pin a clock format.
- A new markdown file has to be linked from a page the link check already crawls. The Hydrogen docs index and SITEMAP both link the two new pages.
- Angle brackets in a markdown paragraph are HTML. The unlock file is named `.blob-unlock` in the store root.
- [`INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md) is the file the session rule symlink points at. The configuration list gained **X**. The subsystem order did not.
- The first link check, before this file moved, was 367 files and 3171/3171. The status line is the check after the move.

### Handoff

- The plan is finished. Do not reopen it. Do not apply a migration.
- The owner applied 1528–1531. `acuranzo_1532.lua` is Mcp.Server. The next free Acuranzo file is 1533. The next caller-facing QueryRef is 184. QueryRef 183 is called.
- `load_blobs_config` still does not `stat` or `mkdir`. The dead-code list is 353. Do not baseline blob names.
- Test 74 stays version 1.0.2, 22 pass, 0 fail, WebServer port 15750.
- Operator page: [`blob_operator.md`](/docs/H/api/blob/blob_operator.md). API page: [`blob_endpoints.md`](/docs/H/api/blob/blob_endpoints.md). `H.blob` is probe, put, get, and info. Reconcile stays HTTP.

## Working log

### 2026-12-11 — Design, plan rewritten

- Replaced the 2026-12-08 draft. That draft used a subsystem-less service as well, but it pinned a database on the store, kept `blob_links` and a reference count, used `0750`/`0440` for a single account, and left encryption, the probe, and filenames open.
- Settled: shared archive, plaintext SHA-256 as the id, AES-256-GCM on disk, unlock file once at startup, permissive group modes `2775`/`0440`, no UID/GID, no chunks, no name list on the blob, no `MinBytes`, no `LuaMaxBytes`, no `Database` field.
- Registry row is `id`, `byte_len`, `content_type`, `created_at`, written in the same call as the file, to the caller's database.
- QueryRef snapshot 181–183 and file 1528. Test 74. Port 15750 because Test 73 holds 15730–15748.
- Dump label **X** is the one item that came from the code rather than the conversation: A–V are taken, W is Notifications, and `format_section_header` takes a letter. Phase 0 approved **X**. W and the launch list stayed as they were.

### 2026-12-11 — Phases 0 and 1

- The owner approved Phase 0 and said to start Phase 1 in the same sitting.
- Disk still matches the snapshot: file 1528 is free, QueryRef 180 is in `acuranzo_1526.lua`, `acuranzo_1527.lua` has no QueryRef, Test 74 is absent, and port 15750 is unused. Test 73 holds WebServer 15730–15738 and MCP 15740–15748.
- Added the `Blobs` config section and `config_blobs_test_load_blobs_config` (24 tests, 0 failures).
- The first `mkp` reported six `variableScope` warnings. The declarations moved into the blocks that use them. The second `mkp` was clean (2,288 files).
- `mkt` exited 0 on the new files. `mkq` exited 0 after that edit. The dead-code list stayed at 350 names, with no blob name.
- Unity gcov: 98.42% of 253 lines in `config_blobs.c`. The blackbox `.gcov` for this file does not exist yet.

### 2026-12-12 — Phase 2

- Path, AES-256-GCM, publish-by-link, unlock, and the temp sweep landed in `src/blob/`. `startup_hydrogen` opens stores after the launch plan is approved.
- The unlock plaintext is the exact bytes `hydrogen-blob-unlock-v1`.
- The first `mkt` failed the store Unity file on a string-literal assignment and on `snprintf` into `PATH_MAX`. `mkq` then exited 0. Unity: path 4 tests, crypto 3, store 8, all with 0 failures.
- `mkp` is clean on 2,295 files. Unity gcov: path 91.03% of 78, crypto 94.74% of 95, store 79.84% of 367. No blackbox `.gcov` for these files yet.
- Dead-code list grew from 350 to 361. The eleven new names are publish helpers plus `blob_store_is_ready`. They stay off the baseline until Phase 4 has a live caller.

### 2026-12-12 — Phase 3 packet

- Disk still matched the snapshot, so the locks stayed. The table and the three QueryRefs are four files: `acuranzo_1528.lua` creates `blobs`, and 1529–1531 install QueryRefs 181, 182, and 183 as `TYPE_INTERNAL_SQL`.
- `id` is `${VARCHAR_100}` (71 characters, no VARCHAR_71 macro). `content_type` is `${VARCHAR_500}`. `byte_len` is `${INTEGER}`. `created_at` is the `${COMMON_CREATE}` audit column.
- Register is per engine. PostgreSQL, YugabyteDB, and SQLite use `ON CONFLICT (id) DO NOTHING`. MySQL and MariaDB use `INSERT IGNORE`. MSSQL uses `MERGE` with `HOLDLOCK`. DB2 and Firebird use `MERGE`, which can raise a unique violation if two callers race. Affected rows are the created flag. A duplicate does not update the row.
- Test 98 passed (744 files). `payload-generate.sh` 4.6.0 packed 456 Acuranzo files. sqruff passed for postgresql, sqlite, mysql, and db2. The packet was handed over and not applied. Phase 4 waits on written acceptance.

### 2026-12-12 — Phase 4

- The owner accepted the Phase 3 packet and said to start Phase 4. Apply of 1528–1531 remains the owner's act.
- Put publishes ciphertext, then registers QueryRef 181. The seam sees the file before the insert. A second put leaves one file. Get with no row returns not found and does not open the file.
- Plaintext is hashed in a heap buffer. It is not written to `tmp/*.part`.
- `mkt` configured the new files. `mkq` exited 0 after the lint fixes. Unity: path 4, crypto 3, store 8, put 41, all with 0 failures. `mkp` is clean on 2,299 files.
- Unity gcov: core 94.94% of 435, repo 91.27% of 252, path 90.80% of 87. Store and crypto did not move. The dead-code list grew from 361 to 398. Those names stay off the baseline.

### 2026-12-12 — Blob core tests under the line cap

- `blob_core_test_put.c` was 1,757 lines. Test 99 stops at 1,000.
- Helpers both files call live in `blob_core_test_support.h` (336 lines). Repository and helper tests are `blob_core_test_repo.c` (13 tests, 695 lines). Put, get, and probe stay in `blob_core_test_put.c` (28 tests, 785 lines).
- An invalid get passed an uninitialized capture. `blob_repo_capture` frees `data`, and the new stack layout made that a crash. The capture is zeroed first.
- `mkt` exited 0. Unity: repo 13, put 28, path 4, crypto 3, store 8, all with 0 failures. `mkp` is clean on 2,301 files. The dead-code list stayed at 398.

### 2026-12-14 — Phase 5

- The owner approved the token wire format and said to pin it, implement Phase 5, and stop. The pin was already in the HTTP lock. REST landed in `src/api/blob/`.
- A large put without `Blob-Token` is 403 and does not register. A small put is 200. An empty `WriteRoles` makes PUT 403, and a probe hit in that case is 200 with `created: false`.
- `mkt` configured the new files. `mkq` after the cppcheck scope fixes exited 0 in 2m 21s. Unity: token 6, HTTP 34, put 28, repo 13, all with 0 failures. `mkp` is clean on 2,306 files.
- Unity gcov: `blob_http.c` 78.86% of 440, `blob_token.c` 92.38% of 223, `blob_core.c` 95.14% of 453. No blackbox `.gcov` for these files yet. The dead-code list fell from 398 to 354. Those names stay off the baseline.
- Nothing was applied. 1528–1531 remain the owner's act. 1532 is Mcp.Server. Next is Phase 6.

### 2026-12-14 — Phase 6

- The owner had applied 1528–1531. AutoMigration stayed true on a private copy of `hydrodemo.sqlite`. The agent did not apply anything. `acuranzo_1532.lua` is Mcp.Server. Next free file is 1533. Next caller-facing QueryRef is 184.
- Test 74 uses `sample.png` and `3DBenchy.3mf`, stores `mail` and `share` on one root, `MinFreeBytes` 0, `ProbeMinBytes` 1048576, and `WriteRoles` `"1"`. A second process on port 15750 clears `WriteRoles`. The config omits `LOGINID`.
- Four failures, then a green run. A pinned `LOGINID` overrode the request login id. `is_api_request` rejected a 64-hex path through the 32-byte log helper. `handle_request` did not dispatch PUT. `jq //` treated `created: false` as empty.
- `mkq` after each C edit exited 0 (2m 38s, then 2m 33s). The dead-code list stayed 354. `mkp` is clean on 2,306 files (9.311s, then 6.655s). Unity: `api_service_test_is_api_request` 13/0, `web_server_request_test_handle_request` 5/0. The `coverage` target was rebuilt after each C edit.
- Test 74 version 1.0.1: 21 tests, 21 pass, 0 fail, 3.174s. `mks`: 223 scripts, 3 pass, 0 fail, 28.934s. Next is Phase 7.
- The Phase 6 Handoff now records the Phase 7 reading: `scripts.options` ignores a `blob` key, and `H_lua_install_api` has no `blob` placeholder.
- The Phase 6 Handoff records the Phase 7 reading: `scripts.options` ignores a `blob` key, and `H_lua_install_api` has no `blob` placeholder.

### 2026-12-14 — Lua database

- The owner locked the database for Phase 7. `H.blob` uses the JWT `database` claim, the same string REST copies into the core from `jwt.claims->database`. The script does not pass a database argument. Conduit injects the claim as `params._hydrogen.database`. A missing claim fails the call. `Scripting.DefaultDatabase` stays the database that holds the script row.

### 2026-12-15 — Phase 7

- `H.blob.probe`, `put`, `get`, and `info` land in `src/scripting/scripting_api_blob.c`. The table is installed only when `scripts.options` lists a store. The `H_lua_install_api` placeholder list does not gain `blob`.
- The database is the JWT `database` claim, snapshotted in `H_lua_inject_job_params` before the live `params` table is published. A missing claim fails. `Scripting.DefaultDatabase` is not a fallback. No migration. QueryRef 183 stays unused.
- The first `mkt` failed on a missing prototype. `mkq` then exited 0 in 2m 59s. The dead-code list is 353, with no blob name. Unity: `scripting_api_blob_test_put` 20/0, `lua_context_test_script_options` 9/0. `mkp` is clean on 2,309 files (7.238s). Unity gcov of the new file is 95.62% of 297 lines. No blackbox `.gcov` yet.
- A JSON primitive such as `true` is a parse error under `json_loads` flags 0, so the "root must be object or array" arm stays unexecuted. Next is Phase 8.

### 2026-12-15 — Phase 8 reading

- The Phase 7 Handoff now records the Phase 8 reading. QueryRef 183 is the applied list in `acuranzo_1531.lua` (`id`, `byte_len`, no parameters). `blob_repo.h` has no list constant. `blob/mail/reconcile` is not a parsed route. `AdminRoles` is loaded and unread.
- `blob_probe` quarantines a bad tag. `blob_load_plain` returns one error for a missing file, a short file, and a bad tag. Reconcile has to `lstat` and decrypt only on a length match, and it must not move the file.
- Test 74's tamper subtest still needs the PNG. The reconcile subtest belongs after that subtest: unlink the PNG, and the 3MF id stays out of the report. The JSON keys are not pinned. Confirm them before editing.

### 2026-12-15 — Phase 8

- The owner agreed the report before the edit: HTTP 200, a JSON array of `{id, byte_len, problem}`, with `problem` one of `missing`, `wrong length`, or `bad tag`. A clean store is `[]`. The Phase 7 reading had left the keys unpinned. That note stays as the pre-edit reading.
- `blob_repo_list` calls QueryRef 183 with an empty parameter object. `blob_reconcile` stats each listed file and decrypts only when the length is `byte_len + 36`. It does not rename, unlink, or quarantine. `POST /api/blob/{store}/reconcile` checks `AdminRoles` first. Empty `AdminRoles` is 403. No migration. No `H.blob.reconcile`.
- The first `mkt` failed on a string literal assigned to `AdminRoles` and on a pointer-sign cast in the HTTP Unity file. `mkq` then exited 0 in 3m 4s. The dead-code list stayed 353 of 3455, with no blob name. The first reconcile Unity run expected `quarantine/` to be absent. Store open creates that directory. The check is that the directory is empty. Re-run: `blob_core_test_reconcile` 9/0, `blob_http_test_reconcile` 5/0, `blob_token_test_accept` 6/0.
- `mkp` is clean on 2,311 files (10.624s, 2026-12-15 00:53:25). `mks` is 223 scripts, 3/3, 35.016s. Test 74 version 1.0.2: 22 tests, 22 pass, 0 fail, 3.587s, started 2026-12-15 00:54:58. The subtest unlinks the PNG after tamper and requires the 3MF id to be absent. One file remains.
- `mkt` had wiped `.gcda`. Combined coverage after the older blob Unity binaries and Test 74: `blob_core.c` 92.93% of 580, `blob_repo.c` 90.73% of 259, `blob_http.c` 83.74% of 486, `blob_token.c` 92.44% of 225. The remaining misses are allocation floors. Next is Phase 9.

### 2026-12-15 — Phase 9

- Operator page [`blob_operator.md`](/docs/H/api/blob/blob_operator.md) and API page [`blob_endpoints.md`](/docs/H/api/blob/blob_endpoints.md). `H.blob` is in [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md). Dump label **X** is in the configuration list. No launch row.
- SITEMAP, STRUCTURE, the Hydrogen docs index, the configuration guide, and the API overview link the new pages. This file moved to `docs/H/plans/complete/BLOB_PLAN_COMPLETE.md`. The active plans index no longer lists it.
- No C, Lua, Helium, or Test 74 change. No migration. `zsh -ic 'mkl'` after the move: 367 files, 3178/3178, exit 0. The plan is closed.
