# Notifications and Mail

Two different subsystems are easy to confuse:

- **Notify** (`Notify` in JSON) is a config and launch *scaffold*.
  It does not send mail. The launch path documents this as
  intentional. Mail is Mail Relay.
- **Mail Relay** (`MailRelay` in JSON) is the subsystem that
  sends and receives mail.

`Logging.Notify` is a *log destination*, also not a mailer.

## Notify (scaffold)

Defaults from `initialize_config_defaults_notify()`; keys from
`config_notify.c`.

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `Notify.Enabled` | boolean | `false` | Enables the scaffold only. |
| `Notify.Notifier` | string | `SMTP` | Named notifier type. |
| `Notify.SMTP.Host` | string | `localhost` | |
| `Notify.SMTP.Port` | integer | `587` | |
| `Notify.SMTP.Username` | string (sensitive) | none | |
| `Notify.SMTP.Password` | string (sensitive) | none | |
| `Notify.SMTP.UseTLS` | boolean | `true` | |
| `Notify.SMTP.Timeout` | integer | `30` | |
| `Notify.SMTP.MaxRetries` | integer | `3` | |
| `Notify.SMTP.FromAddress` | string | `hydrogen@localhost` | |

### Worked example (scaffold — will not send mail by itself)

```json
{
  "Notify": {
    "Enabled": false,
    "Notifier": "SMTP",
    "SMTP": {
      "Host": "localhost",
      "Port": 587,
      "Username": "${env.NOTIFY_SMTP_USER}",
      "Password": "${env.NOTIFY_SMTP_PASS}",
      "UseTLS": true,
      "Timeout": 30,
      "MaxRetries": 3,
      "FromAddress": "hydrogen@localhost"
    }
  }
}
```

`NOTIFY_SMTP_USER` / `NOTIFY_SMTP_PASS` are illustrative names.

## Mail Relay (actual mail)

Disabled by default. Keys from `config_mail_relay.c`; defaults
from `initialize_config_defaults_mail_relay()`. `MailRelay.Workers`
*does* exist here (unlike the removed database `Workers` key).

| Key | Type | Default | Notes |
| --- | --- | --- | --- |
| `MailRelay.Enabled` | boolean | `false` | Master switch. |
| `MailRelay.OutboundEnabled` | boolean | `false` | |
| `MailRelay.InboundEnabled` | boolean | `false` | |
| `MailRelay.InboundRequireAuth` | boolean | `false` | |
| `MailRelay.Database` | string | none | Connection *name* for mail storage. |
| `MailRelay.DefaultFrom` | string | none | |
| `MailRelay.DefaultReplyTo` | string | none | |
| `MailRelay.ListenPort` | integer | `25` | Inbound SMTP listen port. |
| `MailRelay.Workers` | integer | `2` | |
| `MailRelay.Queue.MaxInMemory` | integer | `1000` | |
| `MailRelay.Queue.MaxQueueSize` | integer | `1000` | |
| `MailRelay.Queue.Persist` | boolean | `false` | |
| `MailRelay.Queue.RetryAttempts` | integer | `3` | |
| `MailRelay.Queue.RetryDelaySeconds` | integer | `300` | |
| `MailRelay.Queue.InitialDelaySeconds` | integer | `10` | |
| `MailRelay.Queue.MaxDelaySeconds` | integer | `3600` | |
| `MailRelay.Queue.DebounceSeconds` | integer | `5` | |
| `MailRelay.Queue.StaleTimeoutSeconds` | integer | `300` | |
| `MailRelay.Templates.ReloadIntervalSeconds` | integer | `60` | |
| `MailRelay.Otp.Digits` | integer | `6` | |
| `MailRelay.Otp.ExpirySeconds` | integer | `300` | |
| `MailRelay.Otp.MaxAttempts` | integer | `5` | |

Additional objects exist for Security (sender policy / allow and
block lists), RateLimit (disabled by default; 60 requests per 60
seconds, global scope), Events, Test (launch smoke tests, all
false by default), and outbound `Servers` (Host, Port, and TLS
settings). See `config_mail_relay.c` and
`initialize_config_defaults_mail_relay()` for the full set.
Test flags such as `SendRawOnLaunch` must stay false in
production.

### Worked example (outbound sketch)

```json
{
  "MailRelay": {
    "Enabled": true,
    "OutboundEnabled": true,
    "InboundEnabled": false,
    "Database": "Acuranzo",
    "DefaultFrom": "noreply@example.com",
    "Workers": 2,
    "Queue": {
      "RetryAttempts": 3,
      "RetryDelaySeconds": 300
    }
  }
}
```

Add outbound `Servers` entries as required by your deployment;
do not put SMTP passwords in the file as literals.

## Interactions

- **Databases.** `MailRelay.Database` is a connection name.
- **Logging.Notify.** Unrelated log destination.
- **Tests.** Several Mail Relay tests honor `HYDROGEN_ENGINES`
  when they touch a database.

## Pitfalls

- Enabling Notify and expecting mail to leave the host.
- Binding `ListenPort` 25 without permission or a forwarder.
- Leaving Test launch-send flags true.

## Related documentation

- [Database configuration](/docs/H/core/reference/database_configuration.md)
- [Logging configuration](/docs/H/core/reference/logging_configuration.md)
- [Security configuration](/docs/H/core/reference/security_configuration.md)
- [FAQ](/docs/H/core/reference/faq.md)
