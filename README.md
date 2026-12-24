# MeshCore

An independent fork of [MeshCore](https://github.com/meshcore-dev/MeshCore) for
the Atlavox M1 (RAK4631, SX1262) and Elecrow ThinkNode M7 (ESP32-S3, LR1110),
focused on reliability, efficiency and long-term unattended operation.

## What this fork adds

- **Control over transmission.** Fresh devices receive until transmission is
  authorized locally. Turning TX off clears queued sends, and companions do not
  advertise automatically. The dedicated M7 observer remains receive-only.
- **Reception recovery and visibility.** Both radios retry failed receive
  starts and preserve completed packets during retuning and gain recovery.
  Radio health reports show reception and recovery activity.
- **More efficient contact storage.** Companions journal contact changes
  instead of rewriting the full list for each save. Checked snapshots help
  recover settings, identity and contacts after interrupted writes.
- **M7 MQTT reporting.** Repeaters, room servers and the receive-only observer
  can report to up to six configured brokers through separate bounded queues.
  MQTT starts off; Ethernet is preferred, with configured Wi-Fi as fallback.
- **Compatible routing.** New floods use two-byte paths by default while
  relayed packets retain their one-, two- or three-byte path format.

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
