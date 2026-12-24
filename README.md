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
- [M7 receive-only MQTT observer](docs/mqtt_observer.md).

See [all 21 targets](docs/installation.md#choose-a-target),
[reference guides](docs/index.md) and [security guidance](SECURITY.md).

## License

Fork contributions use [BSD-2-Clause](LICENSE). Inherited MeshCore code
retains the [MIT license](licenses/meshcore-LICENSE).
See [third-party licenses](RELEASE.md#licenses).

## Quick start

These steps assume a fresh installation. Open **Console** in
[MeshCore Flasher](https://flasher.meshcore.io/) and select the application
USB port. Enter one command per line.

The USA/Canada Recommended profile uses 910.525 MHz, 62.5 kHz bandwidth,
SF7 and CR 4/5. The firmware requests 22 dBm and defaults to two bytes per
hop. Check the [radio settings](docs/radio_presets.md), antenna, power and
duty cycle for your location before enabling transmission.

### Bluetooth companion

Use `RAK_4631_companion_radio_ble` or `ThinkNode_M7_companion_radio_ble`.

1. Open the MeshCore app and connect over Bluetooth.
2. Enter the displayed PIN or `123456` on a fresh device without a display.
3. Set a unique Bluetooth PIN and public name. Select your local radio profile.
4. Sync the clock and check that **Default Path-Hash Size** is two bytes.
5. Save your settings, restart the device and reconnect.

Check the applied settings in the USB **Console**.

```text
get storage
get radio
get tx
get lora.tx
```

If the settings match your mesh, storage reports no errors and
`get lora.tx` returns `> off`, authorize transmission.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` followed by `> on`.

In the app, send a **Flood Routed Advert** to announce yourself.
**Auto Add All** and contact autosave are enabled by default.

See the [M1 companion guide](docs/atlavox_m1.md) and
[companion settings](docs/companion_cli.md).

### Repeater

Use `RAK_4631_repeater` or `ThinkNode_M7_repeater`.

Check the current configuration in the USB **Console**.

```text
get role
get radio
get tx
get lora.tx
get path.hash.mode
get advert.interval
get flood.advert.interval
clock
```

Expect `repeater`, TX off, path mode `1`, a zero-hop advert interval of
240 minutes and a flood advert interval of 23 hours.

Replace `<name>` with a short public name. For remote administration, set a
unique password of up to 15 bytes. Otherwise skip the password command.

```text
set name <name>
password <password>
```

If the clock is behind, advance it with `time <epoch-seconds>` using the
current Unix time. Once the radio settings match your mesh and TX is off,
authorize transmission.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` followed by `> on`. Forwarding and scheduled adverts
are now active. Confirmation sends no advert. Enter `advert` to announce
the repeater immediately.

See the [M7 repeater guide](docs/thinknode_m7.md) for additional settings.

### Optional MQTT reporting (M7)

An M7 repeater can report received packets while forwarding mesh traffic.
Packet reports include the full received frame. Review the
[MQTT guide](docs/mqtt_observer.md) before enabling a broker.

This example connects to
[MeshTexas](https://meshtexas.org/connect/?region=AUS#observer)
for Austin, Texas. Connect Ethernet and check the available broker slots.

```text
get public.key
get mqtt.status
```

Use slot 1 if available. If it is occupied, replace `1` in each `mqtt1`
command with an unused slot number.

```text
set mqtt1.preset meshtexas
set mqtt1.iata AUS
mqtt save
get mqtt.status
get mqtt1.diag
```

Allow time for synchronization and connection. Repeat the last two commands
and look for `time=synced` and `state=connected`.

Find your public key in
[MeshTexas Analyzer](https://analyzer.meshtexas.org/#/observers)
and check for recent packet observations.

## Release Notes

- TBD
