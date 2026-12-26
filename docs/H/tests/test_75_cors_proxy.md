# CORS Proxy Blackbox Test

Test: [`test_75_cors_proxy.sh`](/elements/001-hydrogen/hydrogen/tests/test_75_cors_proxy.sh)

Exercises `GET /api/cors/fetch` with a mailadmin JWT. The script header sets `TEST_NAME` to CORS Proxy, `TEST_ABBR` to CRP, and `TEST_VERSION` to 1.0.0.

## What It Does

1. Copies [`hydrodemo.sqlite`](/elements/001-hydrogen/hydrogen/tests/artifacts/database/sqlite/hydrodemo.sqlite) to a private file.
2. Launches Hydrogen with a runtime copy of [`hydrogen_test_75_sqlite.json`](/elements/001-hydrogen/hydrogen/tests/configs/hydrogen_test_75_sqlite.json). `WebServer.Port` is 15760. `AutoMigration` is false.
3. Logs in as mailadmin.
4. Fetches two Font Awesome URLs over HTTPS. The favicon is an allowed image. The SVG is refused.

Group 7 runs in parallel. Test 73 holds WebServer 15730–15738 and MCP 15740–15748. Test 74 holds 15750.

## Cases

| Case | Request | Result |
| --- | --- | --- |
| Missing JWT | `GET /api/cors/fetch` with no `Authorization` header | 401 |
| POST | `POST /api/cors/fetch` with a JWT | 405 |
| Plain HTTP | `url=http://1.1.1.1/` | 400 |
| Loopback | `url=https://127.0.0.1/` | 403 |
| Metadata | `url=https://169.254.169.254/` | 403 |
| Font Awesome SVG | `https://ka-f.fontawesome.com/releases/v6.7.2/svgs/solid/house.svg` | 415 |
| Font Awesome favicon | `https://fontawesome.com/favicon.ico` | 200, `image/vnd.microsoft.icon`, ICO magic, nosniff, and the sandbox CSP |
| Log | Server log after those fetches | The path `favicon.ico` and `house.svg` are absent |

## Prerequisites

- A built Hydrogen binary (`hydrogen`, `hydrogen_debug`, `hydrogen_release`, or `hydrogen_coverage`) under the project root.
- Outbound HTTPS to `fontawesome.com` and `ka-f.fontawesome.com`.
- `PAYLOAD_KEY`, `HYDROGEN_DEMO_JWT_KEY`, `HYDROGEN_DEMO_API_KEY`, `HYDROGEN_MAILADMIN_NAME`, and `HYDROGEN_MAILADMIN_PASS`.
- `jq` and `curl`.

## Running

```bash
# From the project root (HYDROGEN_ROOT defined)
bash tests/test_75_cors_proxy.sh
```

## Related

- Endpoint: [`cors_proxy.md`](/docs/H/api/cors/cors_proxy.md)
- Suite index: [`TESTING.md`](/docs/H/tests/TESTING.md)
