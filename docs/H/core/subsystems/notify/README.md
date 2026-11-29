# Notify

## What actually ships

The Notify JSON section and launch/landing hooks are a **configuration scaffold**. They do **not** start an outbound SMTP client, a notify queue, or a template cache.

[`launch_notify.c`](/elements/001-hydrogen/hydrogen/src/launch/launch_notify.c) states this is intentional and permanent: outbound mail is **Mail Relay** (`H.mail`, REST, events, log fan-out). Enabling `Notify` only validates and registers stored SMTP settings (and only accepts `Notifier` value `"SMTP"`). Those settings are logged at launch; they are not used to send messages.

Lua `H.notify` is a compatibility surface. New work should use Mail Relay.

Earlier text on this page described Notify as a full notification manager that delivers alerts through configured channels. That overstated what the code does.

For configuration keys and defaults, see [Notifications](/docs/H/core/reference/notifications.md). For real email, see [MAIL_GUIDE.md](/docs/H/MAIL_GUIDE.md) and the [Mail Relay README](/docs/H/core/subsystems/mailrelay/README.md).

`Logging.Notify` is a separate log destination (disabled by default), not this scaffold. See [Logging configuration](/docs/H/core/reference/logging_configuration.md).

## Related documentation

- [Notifications](/docs/H/core/reference/notifications.md)
- [MAIL_GUIDE.md](/docs/H/MAIL_GUIDE.md)
- [Mail Relay](/docs/H/core/subsystems/mailrelay/README.md)
- [Subsystem index](/docs/H/core/subsystems/README.md)
