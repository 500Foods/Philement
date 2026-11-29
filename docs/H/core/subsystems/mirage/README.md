# Mirage Subsystem

## Current status

Mirage is **not implemented** as a Hydrogen subsystem. `src/mirage/` exists as an empty reserved directory (no C sources). Do not delete that directory; it is a placeholder for a future tree.

Earlier text on this page described a shipping distributed proxy for remote access to Hydrogen instances. That product is not in the tree today. The design notes that do exist are [MIRAGE_PLAN.md](/docs/H/plans/MIRAGE_PLAN.md) and the short [mirage.md](/docs/H/core/subsystems/mirage/mirage.md) page. Treat those as plans, not as documentation of running code.

If you need remote access now, use the HTTP, WebSocket, and authentication features that actually ship (web server, API, OIDC RP, and your own TLS proxy). See [DEPLOYMENT.md](/docs/H/DEPLOYMENT.md) and [Security configuration](/docs/H/core/reference/security_configuration.md).

## Related documentation

- [MIRAGE_PLAN.md](/docs/H/plans/MIRAGE_PLAN.md)
- [mirage.md](/docs/H/core/subsystems/mirage/mirage.md)
- [Subsystem index](/docs/H/core/subsystems/README.md)
