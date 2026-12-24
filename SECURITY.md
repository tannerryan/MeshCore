# Radio security

## Protect access

- Protect physical access to the device. This build does not provision flash
  encryption. Physical access can expose the stored identity, settings and M7
  broker credentials.
- Change the default Bluetooth PIN. Existing bonds remain valid after a PIN
  change. Do not rely on a PIN change to revoke a paired client. Set
  separate passwords for each
  [server access level](docs/cli_commands.md#identity-and-access).
- Changing an administrator password does not revoke saved administrator ACL
  grants. Inspect `get acl` over local USB. Remove each unwanted grant with
  `setperm <public-key> 0`, check that the save succeeds, then inspect the ACL
  again. Rotate any exposed passwords separately.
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

Use **Report a vulnerability** in the repository's **Security** tab when it is
available. If it is unavailable, ask a maintainer for a private reporting
channel without posting the vulnerability details publicly. Do not use a
public issue or discussion for an undisclosed vulnerability.

Include the board, role, firmware version and what happened. For a dependency
issue, identify the component and version. Remove private keys, passwords,
tokens, channel secrets, personal information, MQTT topics and network
identifiers from logs before sharing them.
