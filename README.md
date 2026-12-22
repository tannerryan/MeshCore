# tannerryan/MeshCore

An independent fork of [MeshCore](https://github.com/meshcore-dev/MeshCore) for
the Atlavox M1 (RAK4631, SX1262) and Elecrow ThinkNode M7 (ESP32-S3, LR1110),
focused on reliability, efficiency and long-term unattended operation.

## What this fork adds

- **MQTT observation.** Run the M7 as a repeater or room server while reporting
  to multiple MQTT brokers, or as a dedicated receive-only LoRa observer.
  Ethernet is preferred, with optional Wi-Fi fallback and independent broker
  queues.

- **Reduced flash wear.** Companions batch contact changes and save them
  incrementally. Five simulated M1 companion workloads showed 8–64% fewer
  modeled flash page erases than stock firmware.

- **Recoverable storage.** Interrupted saves can recover from valid records. A
  missing identity on a used device is not silently replaced.

- **Radio reliability.** Failed radio starts and receive attempts are retried.
  Selected reception errors rearm the receiver, and uptime reporting remains
  accurate through timer rollover. Local diagnostics show reception age and
  recovery outcomes.

- **Reliable synchronization.** Contact sync includes edits made in the last
  reported second. Room servers retain new posts for reconnecting clients after
  a clock rollback.

- **Flexible routing.** Locally originated floods default to two-byte path
  hashes. One-, two- and three-byte paths are supported. Relays preserve the
  incoming path width.

- **Controlled transmission.** Fresh installations of transmit-capable builds
  require local confirmation before transmitting over LoRa. Automatic
  advertisements are disabled by default. A saved grant can resume after restart
  for the same identity, role and profile.

- **Local network access.** Companion TCP and M1 Ethernet administration
  consoles are disabled by default.

## Getting started

The 21 firmware targets include companions, repeaters, room servers and KISS
modems. The M1 also supports sensor, terminal chat and accessory configurations.

Attach antennas before powering either device. Back up your identity before
updating or erasing an existing installation.

Build your firmware locally and install it using [MeshCore
Flasher](https://flasher.meshcore.io/) with **Custom Firmware** and the USB
Serial Console.

- [M1 Bluetooth companion](docs/atlavox_m1.md).
- [M7 repeater with optional MQTT](docs/thinknode_m7.md).
- [M7 receive-only MQTT observer](docs/mqtt_observer.md).

See [all targets, updates and recovery](docs/installation.md), [reference
guides](docs/index.md), [security guidance](SECURITY.md) and [hardware
checks](test/HARDWARE.md).

## License

Contributions use [BSD-2-Clause](LICENSE). Inherited MeshCore code retains the
[MIT license](licenses/meshcore-LICENSE). [Third-party
terms](RELEASE.md#distribution-notices) also apply.

## Release Notes

- TBD
