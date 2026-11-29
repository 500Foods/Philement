# Security Best Practices

Practical rules that follow from how Hydrogen actually loads
configuration and exposes HTTP. This is a checklist, not a
separate JSON schema. Details and keys are in
[security_configuration.md](/docs/H/core/reference/security_configuration.md).

## Secrets

- Reference secrets as `${env.NAME}` only. Never commit `Pass`,
  `API.JWTSecret`, `Server.PayloadKey`, SMTP passwords, or
  `Terminal.Key` as literals.
- `API.JWTSecret` defaults to `${env.JWT_SECRET}`.
  `HYDROGEN_DEMO_JWT_KEY` is a different name; setting it does
  nothing unless the JSON points at it.
- Rely on config dumps to mask `PROCESS_SENSITIVE` fields
  (`****`). MSSQL also masks `PWD=` in the ODBC connect log. Do
  not add log lines that print a populated URI or DSN.
- Rotate database users independently per engine. MySQL and
  MariaDB credentials are not interchangeable just because the
  protocols look similar.

## HTTP surface

- Change `API.CORSOrigin`, `WebServer.CORSOrigin`, and
  `Terminal.CORSOrigin` away from `*` in production.
- Disable `Terminal.Enabled` if you do not need a browser shell
  (it defaults to *true* and runs `/bin/zsh`).
- Disable Swagger if you do not need the explorer (it defaults
  to enabled).
- Treat `/api/system/health` as unauthenticated liveness, not an
  authorized status page. Use `/api/system/readiness` for
  readiness probes.
- `/api/system/prometheus` is Prometheus text. Do not put it on
  an unauthenticated public address unless you intend to publish
  those metrics.

## Databases

- Prefer `Engine` with an explicit registry name. Do not set
  `Engine` to `yugabytedb`; see
  [yugabytedb.md](/docs/H/database/yugabytedb.md).
- Use least-privilege `User` accounts; `SYSDBA` / SA-style users
  in test configs are for labs, not production.
- Keep SQLite files and Firebird `.fdb` paths off shared world-readable
  directories.
- Do not enable `AutoMigration` against production data unless
  you intend Helium LOAD/APPLY to run at process start.

## Mail and Notify

- Enabling `Notify` does not send mail. Harden *Mail Relay*
  (`MailRelay.Enabled`, inbound port 25, Test launch-send flags)
  if you actually send or receive mail. Leave Test flags false.

## OIDC

- Know whether you wanted `OIDC` (provider) or `OIDC_RP`
  (relying party).
- Keep `OIDC.VerifySSL` and provider `VerifySsl` true outside a
  controlled lab.
- Protect `OIDC.Keys.StoragePath` with filesystem permissions.

## Related documentation

- [Security configuration](/docs/H/core/reference/security_configuration.md)
- [API configuration](/docs/H/core/reference/api_configuration.md)
- [Terminal configuration](/docs/H/core/reference/terminal_configuration.md)
- [OIDC configuration](/docs/H/core/reference/oidc_configuration.md)
- [SECRETS.md](/docs/H/SECRETS.md)
- [FAQ](/docs/H/core/reference/faq.md)
