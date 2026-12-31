# Install, update and recover

For the M1 Bluetooth companion or a clean M7 repeater install, download
the prebuilt image from the
[latest release](https://github.com/tannerryan/MeshCore/releases/latest).
For other [targets](#choose-a-target) or M7 application updates,
[build locally](../CONTRIBUTING.md#prepare-the-build-tools).
[Verify the files](../RELEASE.md#check-the-files) before flashing.

Open [MeshCore Flasher](https://flasher.meshcore.io/) in Chrome or Edge. Use
**Custom Firmware** to install and **Console** for text commands.
Attach the LoRa antenna before power.

Check [radio settings and local limits](radio_presets.md) before authorizing
transmission. A saved grant can resume at startup, even offline. Keep a used
radio isolated until you have checked its settings. On a reused M7, disconnect
Ethernet and keep saved Wi-Fi networks out of reach until you have checked
[saved MQTT slots](mqtt_observer.md#connect-a-broker) over USB.

Erasing a device removes its identity and settings.
[Back up the identity](#identity-backup) before erasing a companion or
repeater. If the installed firmware lacks
these commands and the identity matters, use only a verified compatible
update. Check the erase choice after selecting a file.

## Choose a target

| Atlavox M1 target | Use |
| --- | --- |
| `RAK_4631_companion_radio_ble` | Bluetooth companion with optional display |
| `RAK_4631_companion_radio_usb` | USB companion |
| `RAK_4631_companion_radio_ethernet` | TCP companion with RAK13800 |
| `RAK_4631_repeater` | Repeater |
| `RAK_4631_repeater_gps_power` | Repeater with switched power for serial GPS |
| `RAK_4631_repeater_ethernet` | Repeater with RAK13800 console |
| `RAK_4631_repeater_bridge_rs232_serial1` | RS-232 bridge on Serial1 |
| `RAK_4631_repeater_bridge_rs232_serial2` | RS-232 bridge on Serial2 |
| `RAK_4631_room_server` | Room server |
| `RAK_4631_room_server_ethernet` | Room server with RAK13800 console |
| `RAK_4631_sensor` | Sensor with WisBlock accessories |
| `RAK_4631_terminal_chat` | USB terminal chat |
| `RAK_4631_kiss_modem` | USB KISS modem |

Use the regular repeater when an accessory needs continuous power. Match the
Ethernet or RS-232 build to the attached module.

| ThinkNode M7 target | Use |
| --- | --- |
| `ThinkNode_M7_repeater` | Repeater with optional MQTT |
| `ThinkNode_M7_room_server` | Room server with optional MQTT |
| `ThinkNode_M7_observer` | Receive-only MQTT observer |
| `ThinkNode_M7_companion_radio_ble` | Bluetooth, Ethernet and optional Wi-Fi companion |
| `ThinkNode_M7_companion_radio_usb` | USB companion |
| `ThinkNode_M7_companion_radio_wifi` | Wi-Fi companion with USB provisioning |
| `ThinkNode_M7_companion_radio_ethernet` | Ethernet companion |
| `ThinkNode_M7_kiss_modem` | USB KISS modem |

## Pick the installation path

| Situation | Atlavox M1 | ThinkNode M7 |
| --- | --- | --- |
| Blank device | Use the matching application DFU ZIP. Leave erasure off. | Use the matching `-merged.bin` with **Erase device** on. |
| Compatible update | Use the application ZIP. Leave erasure off. | Use the application `.bin` with **Erase device** off after checking [compatibility](#m7-application-update). |
| Unrelated firmware or unknown data | Use the application ZIP without erasure. If startup reports a storage error, see [recovery](#m1-storage-recovery). | Stop if the identity must be kept. For an intentional clean install, use the merged image with **Erase device** on. |
| Different role | Use the new role's application ZIP without erasure. Check saved settings before TX. | Use the new role's application `.bin` with **Erase device** off only after confirming partition and stored-data compatibility. Otherwise stop if the identity must be kept. Check saved settings before TX. |
| Intentional wipe | Check [what a reset removes](radio_presets.md#what-a-reset-removes). Use [M1 storage recovery](#m1-storage-recovery) only at the fault prompt. | Use the merged image with erasure. See [what a reset removes](radio_presets.md#what-a-reset-removes). |
| Recovery after failure | See [M1 recovery](#m1-recovery). | See [M7 recovery](#m7-recovery). |

For first setup, follow the [M1 Bluetooth companion](atlavox_m1.md) or
[M7 repeater](thinknode_m7.md) guide. See [MQTT reporting](mqtt_observer.md)
for the dedicated observer.

## Connect after flashing

Close other serial programs. For text commands, open **Console** in
MeshCore Flasher and select the application port.

- [Repeaters, room servers and sensors](cli_commands.md) and the observer
  accept USB text commands. Check
  `get role`, `get public.key`, `get radio` and `get lora.tx` before enabling
  transmission. The observer always stays receive-only.
- Use a MeshCore client for [companion settings](companion_cli.md). Bluetooth,
  Ethernet and Wi-Fi builds have a separate USB text console for TX control.
  [USB companions](companion_protocol.md#console-commands) and
  [KISS modems](kiss_modem_protocol.md) use binary commands.
- [M1 terminal chat](terminal_chat_cli.md) uses USB text commands.

After an update, check the public key, saved settings and TX permission.
If startup reports a storage or identity error, stop before erasing.

## Identity backup

All M1 and M7 companions and repeaters support these commands over local
USB only. Use a trusted terminal with logging and history off. USB companion
firmware uses [CLI frames](companion_protocol.md#console-commands).
Other builds use USB text at 115200 baud.

1. Record `get public.key`. On a newly provisioned companion or repeater,
   run `password <new>` once. Change it with `password <new> <current>`.
   Check for `OK`. Use 1–15 bytes without spaces or control characters.
   The device rejects `password` and `123456`. A new password set on a
   companion works only over USB. A new password set on a repeater also
   enables mesh admin login. Repeating the same password preserves that choice.
2. Run `identity export <current>`. Store the **136 hex digits** securely
   offline. They contain the unencrypted 64-byte private key followed by the
   first four bytes of its SHA-256 digest. Anyone with the backup can
   impersonate the node.
3. On a freshly erased device, enroll first. Run
   `identity import <current> <136-hex-digits>` on one line. A replacement
   restarts the node. It restores only the identity.
4. Compare `get public.key` with the original and verify `get lora.tx` is off.
   Review the [radio settings](radio_presets.md#enable-transmission) before
   running `lora tx confirm`. Importing the active identity changes nothing.

Companions and repeaters share one administrator password across role changes
and settings recovery. Room and sensor logins cannot authorize identity
commands.

- If power fails during first setup, restart in the same role. The radio
  reuses any verified key and keeps TX off. Finish enrollment over USB.
- An existing identity without an enrollment record stays usable but cannot
  enroll. This includes identities created in a role without enrollment.
  Erasing storage destroys the identity.

If an import is interrupted or the reply is missing, the new key may already
be saved. Restart and check the public key and TX state before retrying.
Do the same after a save error.

## M7 storage

All M7 roles share one 896 KiB LittleFS partition. A clean install formats
blank storage. The identity and radio profiles share space with access lists,
regions, packet logs and [companion data](companion_cli.md#storage).
MQTT settings use a separate NVS partition.

## Updates and recovery

[Verify the files](../RELEASE.md#check-the-files) and keep power stable during
an update.

### M1 update

Follow steps 1 to 3 in [Flash the companion](atlavox_m1.md#flash-the-companion)
with your target's application ZIP. Leave **Erase Flash** off. Then
[connect to your role](#connect-after-flashing). ThinkNode M1 and RAK3401
devices need different firmware.

Do not downgrade to firmware that uses an older M1 storage layout while
keeping current application data. Older firmware may misread or overwrite it.

### M1 recovery

For a missing drive, try a USB data cable, stable power and another double
press of the baseboard reset control. This also works when the application
advertises only Bluetooth updates.

**Changing the bootloader can remove user data.** Skip OTAFix if the board
or installed bootloader is uncertain.

| RAK4631 check | Action |
| --- | --- |
| Bootloader or S140 version differs | Follow the [RAK4631 bootloader guide](https://docs.rakwireless.com/product-categories/wisblock/rak4631/bootloader-update/). |
| Board and bootloader match | [OTAFix](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX) is optional. |

### M1 storage recovery

The M1 accepts this command only at the USB fault prompt
`Storage recovery failed. TX off. Back up flash before erasing.`
A `get storage` warning alone does not open recovery. Back up flash first.
If you intend to discard all application data, including the identity, enter
the following at that prompt in the flasher's **Console**.

```text
erase m1 storage confirm
```

Wait for the checked erase and restart. Keep the radio isolated until TX
permission is checked. If recovery stops or reports a layout mismatch, do not
repeat it with a different image. The flasher's nRF52 **Erase Flash** action
is a separate full erase and also removes the identity.

### M7 application update

The M7 does not roll back a failed update. Check the source and build history
of both images for compatible partition layouts, LittleFS, NVS and role data
formats. Matching partitions alone do not guarantee compatibility.

For a compatible update, [build the firmware locally][build]
and select the application `.bin` without `-merged` in
**Custom Firmware**. Clear **Erase device** after file selection. Flash and
[check the device](#connect-after-flashing).

[build]: ../CONTRIBUTING.md#prepare-the-build-tools

### M7 recovery

For USB trouble, check the front **USB-5V (Console)** port and close other
serial programs. Reconnect and press **Reload** to reset. If programming still
fails, hold **BOOT** during reset and release it after the device connects.
Retry the matching application only if stored-data compatibility is known.

At a firmware recovery prompt, the following local USB command erases
LittleFS and NVS, including the identity, contacts and MQTT credentials.
Back up flash first. Wait for restart. If interrupted, keep the device
isolated and retry recovery.

```text
erase m7 storage confirm
```

**A full chip erase removes firmware, identity, settings and credentials.**
For intentional full recovery, check the matching merged image and its
[checksums](../RELEASE.md#check-the-files). In the flasher, choose **Custom
Firmware**, select that image and enable **Erase device**. Recheck the target
and erase choice before flashing.
