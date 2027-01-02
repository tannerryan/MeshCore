# MeshCore

This is an independent fork of
[MeshCore](https://github.com/meshcore-dev/MeshCore) for the Atlavox M1
(RAK4631, SX1262) and Elecrow ThinkNode M7 (ESP32-S3, LR1110).

## What's different from stock MeshCore?

- **Reliability.** Remote repeaters can recover from some radio faults
  without a trip to the site.
- **Performance.** Short messages can go out sooner when airtime is limited.
- **Efficiency.** M1 companions can save power by sleeping more often
  and cutting short periodic GPS searches when there's no signal.
- **Messaging.** Companions can catch up on missed room posts after
  reconnecting. A full inbox won't make a dropped direct message look
  delivered.
- **Recovery.** Safer saves help protect contacts, channels and settings
  during power cuts. A [backup](docs/installation.md#identity-backup) lets a
  replacement companion or repeater keep the same MeshCore ID.
- **Security and privacy.** Fresh installs wait for USB approval before
  transmitting on the mesh. Repeaters, room servers and sensors leave
  location out of public announcements by default.
- **Monitoring.** An [M7 repeater or room server](docs/mqtt_observer.md)
  can report mesh activity without a second radio. A dedicated observer
  listens without adding traffic to the mesh.
- **Modern defaults.** New installs use 3-byte paths. Repeaters send local
  adverts every four hours and flood adverts every 23 hours.

## Getting started

Both boards support companions, repeaters, room servers and USB KISS modems.
The M1 also supports sensors, terminal chat, Ethernet consoles and RS-232
bridges.

Attach antennas before power. Check the [radio settings](docs/radio_presets.md)
before approving transmission over USB. A saved approval can take effect at
startup. Erasing a device removes its identity. Check
[updates and recovery](docs/installation.md) before flashing a used device.

Download the M1 Bluetooth companion ZIP or the M7 repeater merged BIN from
the [latest release](https://github.com/tannerryan/MeshCore/releases/latest).
Use the merged BIN only for clean installs. For other roles or M7 updates,
[build locally](CONTRIBUTING.md#prepare-the-build-tools).
Install the image with **Custom Firmware** in
[MeshCore Flasher](https://flasher.meshcore.io/).

- [Set up an M1 Bluetooth companion](docs/atlavox_m1.md).
- [Set up an M7 repeater with optional MQTT](docs/thinknode_m7.md).

See [all 21 targets](docs/installation.md#choose-a-target),
[reference guides](docs/index.md) and [security guidance](SECURITY.md).

For a mixed mesh, check [path width](docs/radio_presets.md#path-width) and
[room post limits](docs/cli_commands.md#identity-and-access). The MQTT guide
covers broker setup, report formats and how to stop reporting.

## License

Fork contributions use [BSD-2-Clause](LICENSE). Inherited MeshCore code
retains the [MIT license](licenses/meshcore-LICENSE).
See [third-party licenses](RELEASE.md#licenses).
