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

**Pause point (2026-12-14):** Phases 0–6 are complete. The owner applied `acuranzo_1528.lua` through `acuranzo_1531.lua`. Next is Phase 7 (Lua `H.blob`).

### Resume here next session

1. Start Phase 7. Do not apply a migration. The owner already applied 1528–1531. `acuranzo_1532.lua` is Mcp.Server. The next free Acuranzo file is 1533. The next caller-facing QueryRef is 184.
2. `load_blobs_config` stays free of `stat` and `mkdir`. Do not baseline the blob names in `build/deadcode/dead_functions.txt`. The dead-code list is 354.
3. Test 74 is [`tests/test_74_blob.sh`](/elements/001-hydrogen/hydrogen/tests/test_74_blob.sh) on WebServer port 15750. `find_hydrogen_binary` prefers `hydrogen_coverage`. After a C edit, rebuild that binary (`cmake --build build --target coverage` from `HYDROGEN_ROOT`) before re-running Test 74.
4. `WriteRoles` matches whole tokens in the JWT `roles` claim. Do not call QueryRef 127.
5. Read the Phase 6 Handoff before editing. `scripts.options` does not parse `blob` yet, and `H_lua_install_api` must not gain a `blob` placeholder. Confirm which database name Lua passes into `blob_put` before writing that call. [`lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) waits for Phase 9.

## Priority

| | |
| --- | --- |
| **Band** | P2. Auth Finale stays first. |
| **Effort** | L. Config, crypto, one Helium packet, REST, Lua, one blackbox. |
| **Done** | Phases 0–6 of 0–9. The owner applied 1528–1531. Next is Phase 7. |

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
| 7 | Lua `H.blob` | Not started | `mku`, `mkp` |
| 8 | Reconcile report | Not started | `mku`, Test 74 extended |
| 9 | Docs and indexes | Not started | `mkl` |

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
- [`H_lua_job_context`](/elements/001-hydrogen/hydrogen/src/scripting/lua_context.h) has no database field. Script rows load through [`orchestrator_resolve_database`](/elements/001-hydrogen/hydrogen/src/scripting/orchestrator.c): `Scripting.DefaultDatabase`, or the only configured connection. A Conduit invoke also stores the JWT `database` claim on `params._hydrogen.database` in [`conduit_script_claims_to_hydrogen`](/elements/001-hydrogen/hydrogen/src/api/conduit/script/script.c). Confirm which of those names `blob_put` receives before editing. An empty database is `BLOB_STATUS_ERROR`.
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

- [ ] 7.1 Register `H.blob.probe`, `H.blob.put`, `H.blob.get`, and `H.blob.info` when `scripts.options` lists the store. Leave the table unset otherwise.
- [ ] 7.2 Put hashes, stats, and publishes through the Phase 4 core. No HTTP token. A string over `MaxBytes` returns an error. The database is the script's current database.
- [ ] 7.3 Unity: allowed store, denied store, duplicate put, get of the plaintext. `mkp`. Coverage fence for the new scripting file.

### Done means

An opted-in script stores a buffer and reads it back, and a second call does not create a second file.

### Exit gate

Named `mku` binary green and `zsh -ic 'mkp'`.

### Status

Not started.

### Lessons learned

(filled when the phase is worked)

## Phase 8 — Reconcile report

### Goal

An admin call lists registry rows whose files are missing, the wrong length, or failing the tag. It changes nothing on disk.

### Entry gate

Phase 7 Status is complete.

### Work items

- [ ] 8.1 Repository call for QueryRef 183. Compare each row to the file. Verify the tag when the length matches.
- [ ] 8.2 `POST /api/blob/{store}/reconcile` requires `AdminRoles`. Empty `AdminRoles` is 403. The body of the response is the failing rows only. No delete, no directory walk.
- [ ] 8.3 Unity: missing file, wrong length, bad tag, healthy row omitted.
- [ ] 8.4 Extend Test 74 with one reconcile subtest: delete a ciphertext after put, reconcile reports that id, the other id is absent from the report.
- [ ] 8.5 `mks` if the script changed, `mkp` if C changed. Re-run Test 74.

### Done means

Reconcile reports the broken row and leaves every file where it was.

### Exit gate

Named `mku` green, Test 74 green, `zsh -ic 'mkp'`.

### Status

Not started.

### Lessons learned

(filled when the phase is worked)

## Phase 9 — Docs and indexes

### Goal

An operator can configure a store from the docs, and the indexes link to the new pages.

### Entry gate

Phase 8 Status is complete and Test 74 is green.

### Work items

- [ ] 9.1 Operator page for the section, the shared group on the root, the key, the unlock file, and the backup split (directory without the key). Create the page in this phase and link it from the Hydrogen docs index.
- [ ] 9.2 API page for probe, put, get, info, and reconcile. Absolute links only.
- [ ] 9.3 Point [`/docs/H/core/subsystems/scripting/lua_api.md`](/docs/H/core/subsystems/scripting/lua_api.md) at `H.blob`. Add the dump label **X** to the config list in [`/docs/H/INSTRUCTIONS.md`](/docs/H/INSTRUCTIONS.md) without adding a launch row.
- [ ] 9.4 Update [`/docs/H/SITEMAP.md`](/docs/H/SITEMAP.md), [`/docs/H/STRUCTURE.md`](/docs/H/STRUCTURE.md), and [`/docs/H/plans/README.md`](/docs/H/plans/README.md) if a path was added.
- [ ] 9.5 `zsh -ic 'mkl'`.

### Done means

The new pages resolve, and the link check reports no missing links.

### Exit gate

`zsh -ic 'mkl'` green.

### Status

Not started.

### Lessons learned

(filled when the phase is worked)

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
- The Phase 6 Handoff now records the Phase 7 reading: `scripts.options` ignores a `blob` key, `H_lua_install_api` has no `blob` placeholder, and the database name for `blob_put` is still a choice between `orchestrator_resolve_database` and `params._hydrogen.database`.
