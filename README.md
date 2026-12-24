# MeshCore

An independent fork of [MeshCore](https://github.com/meshcore-dev/MeshCore)
for the Atlavox M1 (RAK4631, SX1262) and Elecrow ThinkNode M7
(ESP32-S3, LR1110), focused on reliability, efficiency and unattended
operation.

## What this fork adds

- **Controlled transmission.** Fresh installations require local authorization
  before transmitting over LoRa. Turning TX off clears queued sends.
  Companions do not send automatic LoRa adverts.
- **Radio recovery and diagnostics.** Both radios retry failed receive starts
  and check for completed packets during retuning and gain recovery.
  Radio health reports show reception and recovery activity.
- **Efficient contact storage.** Companions save contact changes incrementally
  to reduce flash writes. Verified snapshots help recover settings, identity
  and contacts after interrupted writes.
- **Integrated MQTT reporting.** M7 repeaters, room servers and observers
  support six configurable broker slots with independent queues. MQTT is
  off by default. Ethernet takes priority over configured Wi-Fi.
- **Receive-only observation.** The dedicated M7 observer reports mesh
  traffic over MQTT without transmitting over LoRa.
- **Two-byte routing.** New floods default to two bytes per hop. Repeaters
  preserve the incoming width of one, two or three bytes per hop.

## Getting started

Both boards support companions, repeaters, room servers and KISS modems.
The M1 also supports sensor, terminal chat and accessory builds.

Attach antennas before powering either device. Erasing the device removes
its identity. These builds have no identity backup command. For an existing
device, check [updates and recovery](docs/installation.md) before flashing.
Saved TX permission can resume at startup.

[Build the firmware locally](CONTRIBUTING.md#prepare-the-build-tools), then
open [MeshCore Flasher](https://flasher.meshcore.io/) and select
**Custom Firmware**. Follow the guide for your device and role.

- [M1 Bluetooth companion](docs/atlavox_m1.md).
- [M7 repeater with optional MQTT](docs/thinknode_m7.md).

See [all 21 targets](docs/installation.md#choose-a-target),
[reference guides](docs/index.md) and [security guidance](SECURITY.md).

## License

Fork contributions use [BSD-2-Clause](LICENSE). Inherited MeshCore code
retains the [MIT license](licenses/meshcore-LICENSE).
See [third-party licenses](RELEASE.md#licenses).
