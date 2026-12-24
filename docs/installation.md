# Install, update and recover

Open [MeshCore Flasher](https://flasher.meshcore.io/) in Chrome or Edge. Use
**Custom Firmware** to install and **Console** for USB setup. Build the
[target for your board and role](#choose-a-target) locally.
Attach the LoRa antenna before power.

Fresh radio roles use the USA/Canada Recommended MeshCore profile: 910.525 MHz,
62.5 kHz, SF7 and CR5. Before authorizing transmission, check the settings,
antenna, requested power and duty cycle for your location and device. KISS
radio settings remain host controlled. Compatible updates retain saved values.

An erase removes saved identity and settings. A compatible update can preserve
them. The public key cannot restore the private identity. These builds offer
no supported identity backup and restore command, so do not erase a device
whose identity you need to keep. Check the erase choice after selecting a file.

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
| Intentional wipe | See [M1 storage recovery](#m1-storage-recovery). | Use the merged image with erasure. See [what a reset removes](radio_presets.md#what-a-reset-removes). |
| Recovery after failure | See [M1 recovery](#m1-recovery). | See [M7 recovery](#m7-recovery). |

For first setup, follow the [M1 Bluetooth companion](atlavox_m1.md) or
[M7 repeater](thinknode_m7.md) guide. The [MQTT reference](mqtt_observer.md)
covers the observer and reporting. Builds are in `out/<target>/`.

## Connect after flashing

Close other serial programs and open **Console** in MeshCore Flasher.
Select the application port.

- Repeaters, rooms, sensors and the observer accept USB text commands. Check
  `get role`, `get public.key`, `get radio` and `get lora.tx` before enabling
  transmission. The observer always stays receive-only.
- Bluetooth, Ethernet and Wi-Fi companions use a MeshCore client for normal
  setup and a separate USB text console for local TX control. USB companions
  and [KISS modems](kiss_modem_protocol.md) use binary commands.
- [M1 terminal chat](terminal_chat_cli.md) uses USB text commands.

A compatible update should keep the public key and saved settings. Check them
and the [radio profile](radio_presets.md) after restart. A stored TX grant can
resume immediately, even without a network connection. If startup reports a
storage or identity error, stop before erasing.

M7 firmware uses LittleFS in the existing 896 KiB data partition. An
application update preserves stored data only when the installed and
replacement firmware use compatible partition layouts and LittleFS, NVS and
role data formats. A clean installation uses the merged image with chip erase,
which leaves the firmware to format blank storage.

The M7 repeater, room server and observer use this partition for identity,
radio settings, access lists and regions. Repeater and room packet logs
also share that space. MQTT configuration uses a separate NVS partition.
KISS stores its identity and authorized radio profile in LittleFS.
[Companion storage](companion_cli.md#storage) also holds contacts, channels
and cached adverts. Free space is shared within each role's filesystem.

## Advanced: updates and recovery

Use this section when preserving an existing installation, checking a failed
update or recovering a device. First
[verify the replacement files](../RELEASE.md#check-the-files). Keep power stable
during an update.

### M1 update

Double-press the WisBlock reset control, then open `RAK4631/INFO_UF2.TXT` on
the bootloader drive. Stop before flashing if the drive is missing or the
file does not report RAK4631 and S140 6.1.1. ThinkNode M1 and RAK3401 need
different firmware. Choose the matching application ZIP in **Custom
Firmware**. Skip **Erase Flash** and wait for restart.

Do not downgrade to firmware that uses an older M1 storage layout while
keeping current application data. Older firmware may misread or overwrite it.

After restart, check the public key, saved data and TX permission. For a
missing or mismatched bootloader drive, see [M1 recovery](#m1-recovery).

### M1 recovery

For a missing drive, try a USB data cable, stable power and another double
press of the baseboard reset control. This also works when the application
advertises only Bluetooth updates.

**Changing the bootloader can remove user data.** If the bootloader or S140
version differs, follow the
[RAK4631 bootloader guide](https://docs.rakwireless.com/product-categories/wisblock/rak4631/bootloader-update/).
On a verified matching RAK4631,
[OTAFix](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX)
is optional. Skip it if the board or installed bootloader is uncertain.

### M1 storage recovery

On a first installation over other firmware, a storage fault can stop startup.
If you intend to discard all application data, enter the following in the
flasher's **Console**. This works even when ordinary storage cannot open. The
flasher's nRF52 **Erase Flash** action is a separate full erase and also
removes the identity.

```text
erase m1 storage confirm
```

Wait for the checked erase and restart. Keep the radio isolated until TX
permission is checked. If recovery stops or reports a layout mismatch, do not
repeat it with a different image.

### M7 application update

The M7 does not roll back a failed application update. Use the intended
role's application `.bin` only when the installed firmware and replacement
are known to use compatible partition layouts and LittleFS, NVS and role
storage formats. Matching partition layouts alone do not establish data
compatibility. If compatibility is unknown and the identity matters, stop
before flashing. Check the source and build history of both images.

After [checking the files](../RELEASE.md#check-the-files), select the
application `.bin` without `-merged` in **Custom Firmware**. Clear
**Erase device** after file selection. Flash, then check the public key,
settings and TX permission after restart. For an intentional clean install,
use the matching merged image with **Erase device** on.

### M7 recovery

For USB trouble, check the front **USB-5V (Console)** port and close other
serial programs. Reconnect and press **Reload** to reset. If programming still
fails, hold **BOOT** during reset and release it after the device connects.
Retry the matching application only if stored-data compatibility is known.

To discard saved data at a firmware recovery prompt, use the local USB command
below and wait for restart. If it is interrupted, keep the device isolated and
retry recovery.

```text
erase m7 storage confirm
```

**A full chip erase removes firmware, identity, settings and credentials.**
For intentional full recovery, check the matching merged image and its
[checksums](../RELEASE.md#check-the-files). In the flasher, choose **Custom
Firmware**, select that image and enable **Erase device**. Recheck the target
and erase choice before flashing.
