# MeshCore

An independent fork of [MeshCore](https://github.com/meshcore-dev/MeshCore) for
the Atlavox M1 (RAK4631, SX1262) and Elecrow ThinkNode M7 (ESP32-S3, LR1110),
focused on reliability, efficiency and long-term unattended operation.

## What this fork adds

- **Resilient reception.** Both radios recover from receive-start failures and
  selected reception faults. Radio health reports help distinguish a quiet
  channel from receiver faults.
- **Deliberate transmission.** Fresh devices listen until locally authorized.
  Disabling transmission stops queued sends. A confirmed saved Off remains
  effective across role changes. Companion advertisements start off. Repeaters
  schedule advertisements only after local TX authorization.
- **Flash endurance and recovery.** M1 contact storage reduced simulated page
  erases by 8–64% in five matched workloads. Interrupted saves can recover
  valid settings, contacts and identity data.
- **Isolated MQTT reporting.** M7 repeaters and rooms can report to multiple
  brokers without sharing packet queues. A dedicated observer receives without
  LoRa transmission.
- **Reliable contact sync.** Edits made during the last reported second are
  included in incremental sync, so clients can reconnect without missing them.
- **Interoperable routing.** New floods use two-byte path hashes by default.
  Forwarders preserve received path widths, and saved direct routes retain
  their encoding.
- **Less work on busy channels.** Packet handling and airtime accounting avoid
  repeated calculations during heavy traffic.
- **Network recovery and diagnostics.** M7 Ethernet retries failed starts and
  can fall back to configured Wi-Fi. Local radio, storage and broker status
  help locate faults. Companion TCP and Ethernet administration start off.

## Getting started

The 21 firmware targets include companions, repeaters, room servers and KISS
modems. The M1 also supports sensor, terminal chat and accessory configurations.

Attach antennas before powering either device. Back up your identity before
erasing or resetting your device.

[Build the firmware locally](CONTRIBUTING.md#prepare-the-build-tools), then
install it with [MeshCore Flasher](https://flasher.meshcore.io/) using **Custom
Firmware** and the USB Serial Console.

- [M1 Bluetooth companion](docs/atlavox_m1.md).
- [M7 repeater with optional MQTT](docs/thinknode_m7.md).
- [M7 receive-only MQTT observer](docs/mqtt_observer.md).

See [all targets, updates and recovery](docs/installation.md),
[reference guides](docs/index.md) and [security guidance](SECURITY.md).

## License

Contributions use [BSD-2-Clause](LICENSE). Inherited MeshCore code retains the
[MIT license](licenses/meshcore-LICENSE).
See the [license files](RELEASE.md#licenses).

## Release Notes

- TBD
