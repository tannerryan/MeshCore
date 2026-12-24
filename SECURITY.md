# Radio security

## Protect access

- Protect physical access to the device. This build does not provision flash
  encryption. Physical access can expose the stored identity, settings and M7
  broker credentials.
- Change the default Bluetooth PIN. Existing bonds remain valid after a PIN
  change. Do not rely on a PIN change to revoke a paired client. Set
  separate passwords for each
  [server access level](docs/cli_commands.md#identity-and-access).
- Keep [companion TCP](docs/companion_cli.md) and the
  [M1 Ethernet console](docs/cli_commands.md#atlavox-m1-ethernet-console) off
  outside a trusted network. Both send plaintext. Companion TCP requires
  local USB opt-in, then allows network peers to control it without login.
  The M1 Ethernet console requires its separate configured password.
- Server roles can share saved passwords, access lists and MQTT settings. Review
  them before switching roles.
- [Verify firmware files](RELEASE.md#check-the-files) before installing them.

## MQTT security

Use [MQTT over TLS](docs/mqtt_observer.md) to protect broker credentials and
traffic. Reports can reveal the device identity, received packet bytes, node
names and scope names. Review the broker's privacy policy before enabling a
slot.

## Report a problem privately

1. In the repository's **Security** tab, select **Report a vulnerability** if
   available.
2. Include the board, role, firmware version and what happened. For a dependency
   issue, identify the component and version.
3. Remove private keys, passwords, tokens, channel secrets and personal
   information, MQTT topics and network identifiers from logs before sharing
   them.
