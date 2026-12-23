# Radio security

## Protect access

- Protect physical access to the device. This build does not provision flash
  encryption. Physical access can expose the stored identity, settings and M7
  broker credentials.
- Change the default Bluetooth PIN. Set separate passwords for each
  [server access level](docs/cli_commands.md#identity-and-access).
- Keep [companion TCP](docs/companion_cli.md) and the
  [M1 Ethernet console](docs/cli_commands.md#atlavox-m1-ethernet-console) off
  outside a trusted network. Both send plaintext. After USB opt-in, network
  peers can control a TCP companion.
- Server roles can share saved passwords, access lists and MQTT settings. Review
  them before switching roles.
- [Verify firmware files](RELEASE.md#check-the-files) before installing them.

## MQTT security

Use [MQTT over TLS](docs/mqtt_observer.md) to protect broker credentials and
traffic.

## Report a problem privately

1. In the repository's **Security** tab, select **Report a vulnerability** if
   available.
2. Include the board, role, firmware version and what happened. For a dependency
   issue, identify the component and version.
3. Remove private keys, passwords, tokens, channel secrets and personal
   information, MQTT topics and network identifiers from logs before sharing
   them.
