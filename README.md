# MeshCore

[tannerryan/MeshCore](https://github.com/tannerryan/MeshCore) is an independent
fork of [MeshCore](https://github.com/meshcore-dev/MeshCore) for the Atlavox M1
(RAK4631, SX1262) and Elecrow ThinkNode M7 (ESP32-S3, LR1110).

## What this fork adds

- **Automatic recovery.** Both radios retry failed attempts to start up
  or resume listening. On all builds except KISS, `get radio.health`
  shows the time since the last good packet and counts recoveries.

- **Protected storage.** The radio checks new copies of your identity,
  settings and contacts before replacing saved data. This helps it recover
  if power fails during a save.

- **Fewer flash writes.** Companions can save individual contact changes
  without rewriting the whole list. They retry failed contact saves.

- **More reliable messaging.** Companions sync contact edits made in the
  same second and keep messages queued while the app is busy. Room servers
  reject posts that would be cut short.

- **Controlled transmission.** Fresh installs require USB approval to
  transmit over LoRa. Changing the radio profile or power revokes approval.
  Turning transmission off cancels queued sends.

- **Privacy and access control.** Repeaters, room servers and sensors start
  with password logins off and omit location from announcements. Enabling
  companion TCP access or the M1 Ethernet console requires USB.

- **Efficient operation.** The firmware reuses airtime calculations.
  Repeaters skip routine sensor readings when nobody subscribes. M1
  companions can sleep while waiting to save contacts. Periodic M1 GPS
  searches pause after five minutes without a first fix by default.

- **Configuration checks.** Setup rejects incomplete radio profiles,
  unsupported bandwidths and power levels outside the board's range.

- **Radio defaults.** On non-KISS builds, the M7 keeps boosted receive gain
  enabled and the M1 recalibrates its idle receiver every four seconds.
  New floods default to [two bytes per hop](docs/radio_presets.md#path-width)
  to help distinguish repeaters with similar IDs.

- **Integrated MQTT reporting.** M7 repeaters, room servers and observers
  offer 45 presets and six configurable broker slots with separate queues.
  [Reporting](docs/mqtt_observer.md) starts disabled and prefers Ethernet
  with optional Wi-Fi fallback. Presets and report formats follow
  [Gessaman's observer firmware][observer].

- **Receive-only observation.** The dedicated M7 observer can report mesh
  traffic over MQTT without transmitting over LoRa.

[observer]: https://github.com/agessaman/MeshCore/tree/observer-firmware

## Getting started

Both boards support companions, repeaters, room servers and KISS modems.
The M1 also supports sensors, terminal chat and accessory builds.

Attach antennas before power. Check the [radio settings](docs/radio_presets.md)
before approving transmission over USB. A saved approval can take effect at
startup. Erasing a device removes its identity. Check
[updates and recovery](docs/installation.md) before flashing a used device.

[Build the firmware locally](CONTRIBUTING.md#prepare-the-build-tools) and
install it with **Custom Firmware** in
[MeshCore Flasher](https://flasher.meshcore.io/).

- [Set up an M1 Bluetooth companion](docs/atlavox_m1.md).
- [Set up an M7 repeater with optional MQTT](docs/thinknode_m7.md).

See [all 21 targets](docs/installation.md#choose-a-target),
[reference guides](docs/index.md) and [security guidance](SECURITY.md).

## License

Fork contributions use [BSD-2-Clause](LICENSE). Inherited MeshCore code
retains the [MIT license](licenses/meshcore-LICENSE).
See [third-party licenses](RELEASE.md#licenses).
