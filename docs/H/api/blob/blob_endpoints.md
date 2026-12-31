# Blob endpoints

JWT routes on the WebServer API port. The prefix below is `/api`. A server
with another API prefix uses that prefix instead. Store setup is
[blob_operator.md](/docs/H/api/blob/blob_operator.md). Lua is
[`H.blob`](/docs/H/core/subsystems/scripting/lua_api.md). The blackbox is
[test_74_blob.md](/docs/H/tests/test_74_blob.md).

| Method | Path | Role |
| --- | --- | --- |
| `POST` | `/api/blob/{store}/probe` | Any JWT. `WriteRoles` decides whether a hit inserts a row |
| `PUT` | `/api/blob/{store}/{64 hex}` | `WriteRoles` |
| `GET` | `/api/blob/{store}/{64 hex}` | Any JWT |
| `GET` | `/api/blob/{store}/{64 hex}/info` | Any JWT |
| `GET` | `/api/blob/{store}/usage` | Any JWT |
| `POST` | `/api/blob/{store}/reconcile` | `AdminRoles` |

A missing or invalid JWT is **401** `{"error":"unauthorized"}`. An unknown
store is **404** `{"error":"not found"}`. The wrong method is **405**
`{"error":"method"}`. A down store is **503** `{"error":"unavailable"}`.
`MaxConcurrent` reached is **503** `{"error":"busy"}`.

The database is the JWT `database` claim. A row in another database does not
make this caller a hit.

`BlobCell` is a database connection key. When it is omitted, these routes
ignore `session`. Objects stay under `<root>/sha256/`. An upload token signs
the store, the id, the length, and the expiry.

When `BlobCell` is set, the route reads that key from the JWT `session`
object. The value must be a positive integer. A missing session, a missing
key, zero, a negative value, or a non-integer is **403**
`{"error":"Authenticated parameter mismatch","code":"auth_param_mismatch"}`.
A positive cell stores and reads objects under `<root>/<cell>/`. A blob that
belongs to another cell is **404** `{"error":"not found"}`, the same body as
a missing blob. Responses for a positive cell send
`Cache-Control: private, no-store`. A positive cell also signs the database
and the cell into `Blob-Token`. A raw `pat_` secret is not a JWT, so these
routes stay JWT-only.

A new upload that would pass the cell's plaintext quota is **507**
`{"error":"quota exceeded","code":"blob_cell_quota_exceeded"}`. A healthy
duplicate of bytes already stored does not consult the quota. Free space
under `MinFreeBytes` stays **507** `{"error":"insufficient storage"}`. A cell
lease that is still busy after `Blobs.CellLockWaitMs` milliseconds (default 2000) is **503** `{"error":"busy"}`.

The id in JSON is `sha256:` plus 64 lowercase hex digits. The path uses those
64 hex digits alone.

## `POST /api/blob/{store}/probe`

```bash
curl -sS -X POST "http://127.0.0.1:5000/api/blob/mail/probe" \
  -H "Authorization: Bearer ${TOKEN}" \
  -H "Content-Type: application/json" \
  -d '{"hash":"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","byte_len":186126}'
```

A hit is **200**:

```json
{"id":"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","byte_len":186126,"content_type":"image/png","created":false}
```

`created` is true when this call inserted the row. A caller whose roles do
not match `WriteRoles` still gets **200** on a good file, with `created`
false, and the call does not insert.

A missing file is **404**. The body is not the error object. It names the id
and the length. At or above `ProbeMinBytes` it also carries a put token:

```json
{"id":"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","byte_len":186126,"token":"1700000000.abcd","expires_at":1700000900}
```

The token is the decimal Unix expiry, a dot, and the base64url HMAC-SHA256.
The signed text is the store name, the `sha256:` id, the decimal length, and
the decimal expiry, one field per line, keyed with `API.JWTSecret`. The
lifetime is 900 seconds. Below `ProbeMinBytes` the **404** body has no `token`.

A regular file whose size is not `byte_len` plus 36 is **409**
`{"error":"conflict"}`. The file stays. A file that is not regular, or whose
tag does not verify, is moved to `quarantine/` and this call answers **404**.
A length above `MaxBytes` is **413** `{"error":"too large"}`. A body that is
not `hash` plus `byte_len` is **400** `{"error":"bad request"}`.

## `PUT /api/blob/{store}/{64 hex}`

The body is the raw plaintext. `Content-Type` on the request is not stored.
The server hashes the bytes. A hash that does not match the path is **500**
`{"error":"error"}`.

```bash
curl -sS -X PUT "http://127.0.0.1:5000/api/blob/mail/0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" \
  -H "Authorization: Bearer ${TOKEN}" \
  -H "Blob-Token: ${BLOB_TOKEN}" \
  --data-binary @sample.png
```

`Blob-Token` is required when the body length is at least `ProbeMinBytes`.
A shorter body omits it. The token must match this store, this id, this
length, and it must be unexpired.

Success is **200** with `id`, `byte_len`, `content_type`, and `created`.
A second put of the same bytes is **200** with `created` false and still one
file. Empty `WriteRoles`, a role that is not listed, or a bad token is **403**
`{"error":"forbidden"}`. An empty body is **400**. A body over `MaxBytes` is
**413**. Free space under `MinFreeBytes` is **507**
`{"error":"insufficient storage"}`.

`content_type` is sniffed from the plaintext: `application/pdf`, `image/png`,
`image/jpeg`, `image/gif`, `application/zip` for a `PK` header, `text/plain`
when the first 512 bytes are printable, otherwise `application/octet-stream`.

## `GET /api/blob/{store}/{64 hex}`

**200** is the plaintext bytes. The response `Content-Type` is the type stored
on the row. No row in this database is **404** `{"error":"not found"}`,
including when the file exists for another database. A bad tag is **500**
`{"error":"error"}`. There is no byte range and no delete.

## `GET /api/blob/{store}/{64 hex}/info`

**200** is one object. `created_at` is the registry timestamp string. The
object does not include `created`.

| Field | Meaning |
| --- | --- |
| `id` | `sha256:` plus 64 lowercase hex digits |
| `byte_len` | Plaintext length |
| `content_type` | Type stored on the row |
| `created_at` | Registry timestamp |

## `POST /api/blob/{store}/reconcile`

No body. `AdminRoles` is required. Empty or unmatched `AdminRoles` is **403**
`{"error":"forbidden"}` and does not read the registry.

**200** is a JSON array of the failing rows. A clean store is `[]`. Each
object is `id`, `byte_len`, and `problem`. `problem` is `missing`,
`wrong length`, or `bad tag`.

```json
[
  {"id":"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","byte_len":186126,"problem":"missing"}
]
```

The call lists this database's rows, stats each file, and checks the tag only
when the file length is `byte_len` plus 36. It does not delete, rename, or
walk `sha256/`. A healthy row is absent from the array. A file with no row is
absent too. A positive cell lists and stats that cell only.

## `GET /api/blob/{store}/usage`

Any JWT. **200** is one object for the caller's cell. `cell` is 0 when
`BlobCell` is omitted.

| Field | Meaning |
| --- | --- |
| `store` | Store name |
| `cell` | 0, or the positive session value |
| `files` | Regular files under that cell's `sha256/` |
| `bytes` | Plaintext bytes, file size minus 36 |
| `stored_bytes` | Encrypted file sizes |
| `quota_bytes` | Present when `BlobCellQuotaQueryRef` is set. Zero is a real limit |
| `quota` | Present only for 0 or an exact binary megabyte or gigabyte, such as `0 MB`, `10 MB`, or `1 GB` |

The quota query is the application's SQL. Hydrogen binds `INTEGER.CELL_ID`
and reads one integer column `quota_bytes`.

## `PUT /api/blob/upload/{token}`

This route does not use a session JWT. The token in the path is the credential. `Authorization` is ignored. The route is absent unless that store's `SignedUploads.Enabled` is true: a token that names a missing or disabled store is **404** `{"error":"not_found"}`. A store named `upload` is still a normal JWT route. Only a remainder that begins with `v1.` takes this path.

`OPTIONS` is **204** with the configured CORS headers. Any other method is **405** `{"error":"method_not_allowed"}`.

| Result | Body |
| --- | --- |
| **201** | New object. `ok`, `store`, `id`, `byte_len`, `content_type`, `sniffed_mime`, `created` true |
| **200** | Same bytes already stored. `created` false. `id` matches the new object |
| **401** | `invalid_token` or `token_expired` |
| **409** | `token_already_used` |
| **413** | `too_large` and `max_bytes` |
| **400** | `empty_body` |
| **422** | `sha256_mismatch`, `expected`, and `actual` |
| **415** | `unsupported_media_type` and `sniffed` |
| **429** | `rate_limited` |
| **507** | `quota_exceeded`, or `insufficient_storage` when free space is below `MinFreeBytes` |
| **503** | `unavailable` |

`id` is `sha256:` plus 64 lowercase hex digits. Every response, including **204**, sends `Cache-Control: no-store` and `X-Content-Type-Options: nosniff`. The token is not written to the log. A failed body check does not consume a single-use token. A **507** quota rejection does not either.

`H.blob.mint_upload_token` returns `token`, `jti`, `path`, `method`, `expires_at`, `max_bytes`, and `single_use`. `path` includes the API prefix. The signature and the error strings are in [lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md). Store keys are in [blob_operator.md](/docs/H/api/blob/blob_operator.md).

## `H.blob`

`H.blob` is installed only when the script options list at least one store:

```json
{ "blob": { "stores": ["mail"] } }
```

`H.blob.probe`, `H.blob.put`, `H.blob.get`, `H.blob.info`, and `H.blob.usage`
call the same core, including the cell read above. The database is the JWT
`database` claim. There is no `Blob-Token` and no `WriteRoles` check on this
path. Probe inserts on a hit. There is no `H.blob.reconcile`. The signatures
and the error strings are in
[lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md).
