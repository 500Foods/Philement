# CORS Proxy

`GET /api/cors/fetch` fetches one HTTPS URL for a caller that already holds a Hydrogen JWT. It is not an open proxy. The route lives on the WebServer API port. There is no config section and no launch subsystem.

The caller passes the target in the `url` query parameter and a Bearer token that includes a database claim. The outbound request does not receive that Authorization header.

```bash
curl -sS "http://127.0.0.1:5000/api/cors/fetch?url=https%3A%2F%2Fcdn.example%2Fa.png" \
  -H "Authorization: Bearer ${TOKEN}" \
  -o a.png
```

## Limits

- The scheme is `https`. Userinfo, a bare hostname with no dot, and addresses curl would treat as octal, hex, or a decimal integer are rejected.
- Loopback, private, link-local, CGNAT, documentation, and metadata ranges are rejected. That includes `127.0.0.0/8`, `10.0.0.0/8`, and `169.254.169.254`. A hostname is resolved first. If any answer is not public, the host is rejected. The connection is pinned to one public address.
- Redirects are not followed.
- The body stops at 25 MiB (26214400 bytes).
- The response type must be `image/*` or `application/pdf`. `image/svg` and `image/svg+xml` are refused, because the bytes are served from the Hydrogen origin.
- A successful response sets `X-Content-Type-Options: nosniff` and `Content-Security-Policy: default-src 'none'; sandbox`.

The log line names the host only. The path and query are not logged.

## Blackbox

[Test 75](/docs/H/tests/test_75_cors_proxy.md) logs in and fetches `https://fontawesome.com/favicon.ico`. That file is `image/vnd.microsoft.icon`. The same run fetches `https://ka-f.fontawesome.com/releases/v6.7.2/svgs/solid/house.svg` and expects 415, because `image/svg+xml` is refused.

## Status

| Status | When |
| --- | --- |
| 200 | Image or PDF body |
| 400 | Missing URL, or a URL that is not HTTPS |
| 401 | Missing or invalid JWT |
| 403 | Private, loopback, or metadata target |
| 405 | Any method other than GET |
| 413 | Body larger than 25 MiB |
| 415 | Type is missing, or not an allowed image or PDF |
| 500 | The proxy could not start the transfer |
| 502 | The target failed, redirected, or did not resolve |
| 504 | The target timed out |

Errors are JSON `{"success":false,"error":"...","message":"..."}`. The message does not include the caller URL.

See [API overview](/docs/H/core/API_OVERVIEW.md).
