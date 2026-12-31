# Blob stores

How to configure a Hydrogen blob store. Request and response detail is
[blob_endpoints.md](/docs/H/api/blob/blob_endpoints.md). The blackbox is
[test_74_blob.md](/docs/H/tests/test_74_blob.md). History is
[BLOB_PLAN_COMPLETE.md](/docs/H/plans/complete/BLOB_PLAN_COMPLETE.md).

`Blobs` is a top-level JSON section. It is not a launch subsystem and it is
not a Conduit endpoint. The config dump uses letter **X**. The log label is
`SR_BLOB`. Letter **W** stays reserved for Subscribers.

Bytes live on a shared filesystem, encrypted with AES-256-GCM. The id is
`sha256:` plus the SHA-256 of the plaintext. Two uploads of the same bytes
share one ciphertext file. Each database that uses the file keeps its own
registry row. Filenames stay on the caller's table.

## Create the root

Create the directory before Hydrogen starts. The server does not create it,
and it does not change the owner.

```bash
sudo mkdir -m 2775 /var/lib/hydrogen/blobs
sudo chgrp hydrogen /var/lib/hydrogen/blobs
```

Mode `2775` is setgid. New directories inherit the group, so every account
that mounts the root can read the files the others publish. Files are created
at mode `0440`. Hydrogen does not chown.

Two stores may use the same root and the same key. Startup does not warn.

On a successful open the server creates `sha256/`, `tmp/`, and `quarantine/`
inside the root. `sha256/ab/cd/` plus the remaining 60 hex digits is one
object. `tmp/` holds abandoned publish files. `quarantine/` receives a file
that probe cannot decrypt. Reconcile does not move files into it.

## Key

Each store key is exactly 32 bytes, standard base64, usually from the
environment:

```json
"Key": "${env.BLOB_KEY}"
```

Every process that mounts that root uses the same 32 bytes. A missing key is
a successful load and a down store. Calls then return HTTP 503. The config
dump does not print the key.

## Unlock file

The first successful open writes `.blob-unlock` in the store root. The
plaintext is the exact bytes `hydrogen-blob-unlock-v1`, encrypted with the
store key. Later starts decrypt it and leave it in place.

A failed decrypt leaves the file untouched and the store down. Do not replace
that file with one written by a different key. Existing objects would stay
unreadable.

## Backup

Back up the directory and the key as two things. The directory without the
key is ciphertext, including `.blob-unlock`. Restoring the directory onto a
host that does not have the same 32 bytes does not make the objects readable.
The key is not in the directory.

## Section

`Enabled` defaults to false. At most eight stores. A name is 1 to 32
characters from `a-z`, `0-9`, `_`, and `-`. `Root` is an absolute path.
`DirMode` and `FileMode` are octal strings.

```json
{
  "Blobs": {
    "Enabled": true,
    "CellLockLeaseSeconds": 30,
    "CellLockWaitMs": 2000,
    "Stores": [
      {
        "Name": "mail",
        "Root": "/var/lib/hydrogen/blobs",
        "Key": "${env.BLOB_KEY}",
        "MaxBytes": 26214400,
        "ProbeMinBytes": 1048576,
        "MinFreeBytes": 1073741824,
        "MaxConcurrent": 4,
        "TempMaxAgeHours": 24,
        "DirMode": "2775",
        "FileMode": "0440",
        "WriteRoles": "1",
        "AdminRoles": "1"
      }
    ]
  }
}
```

| Field | Default | Limit |
| --- | --- | --- |
| `Enabled` | false | Section off means no store opens |
| `CellLockLeaseSeconds` | 30 | Section-level. 5 through 3600. Same value on every replica. Restart after a change |
| `CellLockWaitMs` | 2000 | Section-level. 0 through 60000. 0 tries once. A waiter may wait longer than the lease. Restart after a change |
| `Name` | required | `[a-z0-9_-]{1,32}` |
| `Root` | required | Absolute path. Must already be a directory |
| `Key` | unset | Standard base64 of 32 bytes. Unset leaves the store down |
| `MaxBytes` | 26214400 | 1 through 104857600 (100 MiB) |
| `ProbeMinBytes` | 1048576 | 0 through `MaxBytes`. Probe-token threshold, not a minimum size |
| `MinFreeBytes` | 1073741824 | 0 or more. Free space required before a publish |
| `MaxConcurrent` | 4 | 1 through 64 |
| `TempMaxAgeHours` | 24 | 1 through 168 |
| `DirMode` | `2775` | Octal string |
| `FileMode` | `0440` | Octal string |
| `WriteRoles` | unset | JWT `roles` tokens that may PUT. Unset denies PUT |
| `AdminRoles` | unset | JWT `roles` tokens that may reconcile. Unset denies reconcile |

Role lists are comma-separated or space-separated whole tokens. A token longer
than 63 characters does not match. An empty string is the same as unset.

The registry row is written to the database named by the JWT `database`
claim. The store config has no database field. The row is `id`, `byte_len`,
`content_type`, and `created_at`. It does not store the filename, the store
name, or the uploader. Register, get, and list for the legacy layout are
QueryRefs 181, 182, and 183. A positive cell uses 185, 186, and 187. Writer
calls on a positive cell take a lease through QueryRefs 188, 189, 190, and
191. The initial lease lasts `Blobs.CellLockLeaseSeconds` seconds (default 30).
`blob_cell_lock_confirm()` checks ownership and does not renew the lease. A writer
waits up to `Blobs.CellLockWaitMs` milliseconds (default 2000) for a busy lease.
Use the same values on every replica and restart after changing them. Cell 0 does
not take the lease. The unlock file stays at `<root>/.blob-unlock`.

`BlobCell` and `BlobCellQuotaQueryRef` are database connection keys. They
are documented in [configuration.md](/docs/H/core/configuration.md). Omit
`BlobCell` and objects stay in `sha256/`, `tmp/`, and `quarantine/` directly
under `Root`. Set `BlobCell` to one session key, such as `tree_id`, and a
positive cell uses `<Root>/<cell>/sha256`, `<Root>/<cell>/tmp`, and
`<Root>/<cell>/quarantine`. The value is a plain identifier.
`session.tree_id` is rejected at startup. A path that is not a regular file
is not served. The HTTP shapes are in
[blob_endpoints.md](/docs/H/api/blob/blob_endpoints.md).

Open runs after the launch plan is approved. A ready store logs
`Blobs store "mail" is open`.

## Signed uploads

`SignedUploads` is optional. Omitted, the store keeps the defaults below and `PUT /api/blob/upload/{token}` stays **404**.

| Field | Default | Limit |
| --- | --- | --- |
| `Enabled` | false | Off leaves mint and the PUT route closed |
| `SigningKey` | unset | Standard base64 of 32 bytes, same parser as `Key`. Unset derives `HMAC-SHA256(Key, "hydrogen-signed-upload-v1")` |
| `DefaultTTLSeconds` | 300 | 30 through `MaxTTLSeconds` |
| `MaxTTLSeconds` | 900 | 30 through 3600 |
| `MaxBytes` | 0 | 0 inherits `MaxBytes`. A positive value cannot exceed the store or 100 MiB |
| `SingleUse` | true | One successful claim per `jti` |
| `AllowedContentTypes` | empty | Empty allows any type. Otherwise exact lowercase types, at most 16 |
| `ReplayStore` | `memory` | `memory` or `database` |
| `ReplayQueryRefClaim` | 0 | Required and positive when `ReplayStore` is `database` |
| `RateLimitPerMinute` | 60 | 0 skips the check |

The database replay row is not a Hydrogen name. Acuranzo stores it in `blob_upload_claims` (`acuranzo_1565.lua`) and claims it with QueryRef #209 (`acuranzo_1566.lua`). Those files are written and not applied. The claim binds `JTI`, `STORE`, and `EXPIRES_UNIX`. `EXPIRES_UNIX` is the token's absolute expiry. A positive affected count is a new claim. Zero, or a unique violation, is already claimed. A duplicate does not move `expires_unix`. The HTTP shapes are in [blob_endpoints.md](/docs/H/api/blob/blob_endpoints.md).

## URL import

`UrlImport` is optional. Omitted, the store keeps the defaults below. There is no new HTTP route. `H.blob.fetch` is the only caller. It stays closed until `Enabled` is true.

| Field | Default | Limit |
| --- | --- | --- |
| `Enabled` | false | Off returns `url_import_disabled` before the URL is read |
| `MaxBytes` | 0 | 0 inherits `MaxBytes`. A positive value cannot exceed the store or 100 MiB |
| `TimeoutSeconds` | 30 | 1 through 300 |
| `ConnectTimeoutSeconds` | 10 | 1 through `TimeoutSeconds` |
| `MaxRedirects` | 5 | 0 through 20. Each hop is classified again |
| `AllowedSchemes` | `["https"]` | Absent keeps https. An empty list stays empty. At most `http` and `https`. `file`, `gopher`, `ftp`, `dict`, and `data` fail the load |
| `HostAllowlist` | empty | Empty skips the allow check. Otherwise exact or `*.suffix`, at most 32 |
| `HostDenylist` | empty | Exact or `*.suffix`, checked before DNS, at most 32 |
| `AllowedContentTypes` | empty | Empty records the sniff and does not reject. Otherwise exact lowercase types, at most 16 |
| `UserAgent` | `Hydrogen-BlobImport/1.0` | 1 through 128 characters, no line break |

The private-address list is not a config key. Local, link-local, documentation, multicast, and IPv4-mapped copies of those ranges are refused. A success `id` is `sha256:` plus 64 lowercase hex, the same text `H.blob.info` uses. The log line is the host and the error code. It does not include the URL.
