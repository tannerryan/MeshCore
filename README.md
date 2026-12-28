# MeshCore

[tannerryan/MeshCore](https://github.com/tannerryan/MeshCore) is an independent
fork of [MeshCore](https://github.com/meshcore-dev/MeshCore) for the Atlavox M1
(RAK4631, SX1262) and Elecrow ThinkNode M7 (ESP32-S3, LR1110).

## What this fork adds

- **Reliability.** If the radio or Ethernet fails to start, the device
  tries again. The M1 stops waiting when a sensor fails to respond.
  Companions retry failed contact saves.

- **Storage durability.** Verified saves help protect your identity,
  settings and contacts during power cuts. Companions reduce flash writes
  by saving individual changes. Use `get storage` to check for unsaved edits.

- **Security and privacy.** LoRa transmission, companion TCP access and
  the M1 Ethernet console require USB approval. Changing the radio profile
  or power revokes permission to transmit. Turning transmission off clears
  queued sends. Bluetooth sessions stay separate.

- **Efficiency.** Both boards reuse airtime estimates. M1 companions can
  sleep before saving contacts and use less memory without a screen.
  Periodic M1 GPS searches time out by default.

- **Messaging.** Companions sync contact edits made in the same second
  and keep messages queued while the app is busy. Rooms resume syncing
  after reconnects and acknowledge only complete posts.

- **Radio operation.** On non-KISS builds, the M7 boosts receive gain and
  the M1 periodically recalibrates its receiver by default. Use
  `get radio.health` to check reception and recovery.

- **MQTT.** M7 repeaters, room servers and receive-only observers offer
  [optional reporting](docs/mqtt_observer.md) with Ethernet priority,
  Wi-Fi fallback, 45 presets and TLS certificate checks. Each of the six
  broker slots has its own queue.

- **Configuration.** On new installs, repeaters announce locally every
  four hours. Room servers and sensors skip scheduled announcements.
  All three omit location and disable password logins by default.
  Setup omits obsolete controls and rejects unsupported power levels.

- **Documentation.** Board guides cover installation and recovery. Command
  references list defaults and supported values by role.

- **Interoperability.** The fork uses stock MeshCore protocols. New floods
  default to [two bytes per hop](docs/radio_presets.md#path-width) to help
  distinguish repeaters. MQTT topics and reports follow
  [Adam Gessaman's observer firmware][observer].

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
