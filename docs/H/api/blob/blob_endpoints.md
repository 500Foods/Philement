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
| `POST` | `/api/blob/{store}/reconcile` | `AdminRoles` |

A missing or invalid JWT is **401** `{"error":"unauthorized"}`. An unknown
store is **404** `{"error":"not found"}`. The wrong method is **405**
`{"error":"method"}`. A down store is **503** `{"error":"unavailable"}`.
`MaxConcurrent` reached is **503** `{"error":"busy"}`.

The database is the JWT `database` claim. A row in another database does not
make this caller a hit. The ciphertext file is still the one object on the
shared root.

A token minted with `ClaimParams` may also carry a `session` object. These
routes do not read it. Paths, registry queries, upload tokens, and responses
stay as written on this page. Per-cell folders are described in
[Blob Auth](/docs/H/plans/BLOB_AUTH_PLAN.md) and are not enabled.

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
absent too.

## `H.blob`

`H.blob` is installed only when the script options list at least one store:

```json
{ "blob": { "stores": ["mail"] } }
```

`H.blob.probe`, `H.blob.put`, `H.blob.get`, and `H.blob.info` call the same
core. The database is the JWT `database` claim. There is no `Blob-Token` and
no `WriteRoles` check on this path. Probe inserts on a hit. There is no
`H.blob.reconcile`. The signatures and the error strings are in
[lua_api.md](/docs/H/core/subsystems/scripting/lua_api.md).
