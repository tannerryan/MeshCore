# Set up a ThinkNode M7 repeater

Use `ThinkNode_M7_repeater`. Only local builds are available. [Build and verify this target](../CONTRIBUTING.md#prepare-the-build-tools). For a clean install choose `out/ThinkNode_M7_repeater/ThinkNode_M7_repeater-<tag>-<sha8>-merged.bin`. A [compatible update](installation.md#m7-application-update) uses the application `.bin` without `-merged`.

## Flash the repeater

1. Open [MeshCore Flasher](https://flasher.meshcore.io/) in desktop Chrome or Edge. Use **Custom Firmware**, then **Console** for USB setup.
2. **A clean install deletes firmware, identity, settings and credentials.** Back up the identity separately from settings. [Check the installation path](installation.md). Isolate a used radio until you check saved permission.
3. Attach the band antenna to **LoRa** and the wireless antenna to **WLAN/BT** before power. Use a data cable on the front **USB-5V (Console)** port. Close other serial apps.
4. For a clean install select the merged file. Keep the lowercase suffix. Recheck **Erase device** is checked after file selection. It writes at `0x0`. Click **Flash!**, select the M7 and wait for **Flashing complete!**. Click **Close**.

## Configure over USB

Open **Console** on the flasher home screen. Select the application port. Enter each command separately. Stop if a save fails. [An old grant can return after reboot](radio_presets.md#stop-transmitting) when storage cannot save the off record.

```text
get role
get public.key
get lora.tx
get path.hash.mode
```

Check for `repeater`, record the key and verify TX is off. On a used unit disable TX first. Mode 1 means two bytes. Keep a saved mode of 0 or 2 if preferred. The commands below preserve it.

## Austin Mesh example

Use a suitable 915 MHz antenna on **LoRa**. [Austin Mesh](https://www.austinmesh.org/join/meshcore-setup/) uses **USA/Canada Recommended**, also listed as **USA**. This example assumes 20 dBm is appropriate. Elsewhere substitute your mesh profile, permitted power and local timing guidance. See [defaults and limits](radio_presets.md).

Replace the name, public contact and `<admin>` before entering commands. Use a unique admin password of up to 15 bytes and store it privately. The default name is `ThinkNode M7 Repeater`. Owner information and passwords start empty. Clearing the guest password disables shared guest login. Existing authorized keys retain access.

```text
set name AustinHill
set owner.info Radio operator radio@example.org
password <admin>
set guest.password
set advert.loc none
set radio 910.525,62.5,7,5
set tx 20
reboot
```

Coordinates start at zero. To publish a precise fixed location, use `set lat <degrees>`, `set lon <degrees>` and `set advert.loc prefs` before reboot. Otherwise leave location omitted.

Reconnect to the USB Serial Console. Check the name, owner, guest status `disabled`, unchanged path mode and clock. Expect 910.525 MHz (possibly 910.5250244), 62.5 kHz, SF7, CR5 and 20 dBm.

```text
get name
get owner.info
get guest.password
get advert.loc
get radio
get tx
get path.hash.mode
clock
neighbors
```

### Choose delays by neighbor count

Listen at the intended site. Each `neighbors` line gives a key prefix, seconds since heard and SNR in quarter dB. Count distinct recent direct neighbors. The newest entries appear first and the text reply is short. Use several readings or the companion's full neighbor list for busy sites. `-none-` means no entries yet. Revisit after traffic builds up and after moving the repeater.

| Neighbors | `txdelay` | `direct.txdelay` | `agc.reset.interval` (seconds) | `rxdelay` | `multi.acks` |
| --- | --- | --- | --- | --- | --- |
| 0 to 1 | 0.3 | 0.1 | 4 | 3 | 1 |
| 2 to 4 | 0.5 | 0.3 | 4 | 3 | 1 |
| 5 to 9 | 1 | 0.5 | 4 | 3 | 1 |
| 10 to 14 | 1.5 | 1 | 4 | 3 | 1 |
| 15 or more | 2 | 2 | 4 | 3 | 1 |

For example, six neighbors put this site in the 5 to 9 row. Change the first two values for other rows.

```text
set txdelay 1
set direct.txdelay 0.5
set agc.reset.interval 4
set rxdelay 3
set multi.acks 1
reboot
```

## Enable LoRa and check forwarding

Reconnect over USB. Use `time <epoch-seconds>` with current Unix seconds to advance a slow mesh clock. For example, get the number with `date +%s` on macOS or Linux. [Correct a clock that runs ahead](cli_commands.md#diagnostics-and-recovery) before proceeding.

```text
clock
get role
get repeat
get dutycycle
get radio
get tx
get path.hash.mode
get txdelay
get direct.txdelay
get agc.reset.interval
get rxdelay
get multi.acks
get advert.interval
get flood.advert.interval
get lora.tx
```

Verify the profile and chosen row. Fresh defaults are repeat on, duty cycle 50%, both advert intervals zero and TX off. Check [local limits](radio_presets.md). With the repeater still off air, place two working companions on the same unscoped channel where each can reach the M7 but direct delivery fails.

```text
lora tx confirm
get lora.tx
```

Wait for `OK - LoRa TX on` and `> on`. Forwarding can start immediately. Deliberately announce the repeater once and record the counters.

```text
advert
stats-packets
```

Find the repeater on a companion. Log in with the admin password and choose **Settings → Sync Clock**. Verify UTC with `clock` after power changes. Send a new channel message and reply between companions. Verify delivery in both directions and rising `flood_rx` and `flood_tx` with `stats-packets`.

### Optional Repeater Setup

[Repeater Setup](https://config.meshcore.io/) can send `62.5.0` for 62.5 kHz. This firmware accepts it. Use the USB radio command above for an unambiguous value. Remove `guest.password` from imported JSON. The importer can save the words `set` or `disabled` as passwords. Clear or set it explicitly over USB. Presets can change path width. Recheck `get path.hash.mode` and restore the chosen [mode](cli_commands.md#radio-and-routing) after saving.

## Optional MQTT on the same firmware

All six slots start off. To report from this repeater, keep its firmware and radio settings. Follow the [MeshTexas repeater example](mqtt_observer.md#working-repeater) or the [general broker instructions](mqtt_observer.md#connect-a-broker). Check what reports disclose first.
