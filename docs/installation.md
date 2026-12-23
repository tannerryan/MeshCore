# Install, update and recover

Build the [target for your board and role](#choose-a-target) locally. Open
[MeshCore Flasher](https://flasher.meshcore.io/) in Chrome or Edge. Use
**Custom Firmware** to install and **Console** for USB setup. Attach the LoRa
antenna before power.

**Back up your identity before erasing or resetting your device.** An erase
removes saved data. Check the **Erase device** choice after selecting a file.
The public key identifies the device but cannot restore its private identity.
The firmware has no USB command to export or restore that identity.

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
| Blank device | Use the matching application ZIP. Leave erasure off. | Use the matching `-merged.bin` with **Erase device** on. |
| Compatible update | Use the application ZIP. Leave erasure off. | Use the application `.bin` with **Erase device** off after checking [compatibility](#m7-application-update). |
| Prior firmware or unknown data | Use the application ZIP with erasure off. If startup reports a storage error, see [recovery](#m1-storage-recovery). | Use the merged image with **Erase device** on after backing up. This wipes saved data. |
| Intentional wipe | See [M1 storage recovery](#m1-storage-recovery). | Use the merged image with erasure. See [what a reset removes](radio_presets.md#what-a-reset-removes). |
| Recovery after failure | See [M1 recovery](#m1-recovery). | See [M7 recovery](#m7-recovery). |

For a first setup, follow the [M1 Bluetooth companion](atlavox_m1.md),
[M7 repeater](thinknode_m7.md) or [M7 observer](mqtt_observer.md) guide. Builds
are in `out/<target>/`.

## Connect after flashing

Close other serial programs and open **Console** in MeshCore Flasher. Select the
application port. A text terminal can use 115200 baud with carriage return.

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

## Advanced: updates and recovery

Use this section when preserving an existing installation, checking a failed
update or recovering a device. First
[verify the replacement files](../RELEASE.md#check-the-files). Keep power stable
during an update.

### M1 update

Check `RAK4631/INFO_UF2.TXT` on the bootloader drive for RAK4631 and S140
6.1.1. ThinkNode M1 and RAK3401 need different firmware. Double-press the
WisBlock reset control to open the drive. Choose the matching application ZIP
in **Custom Firmware**, leave erasure off and wait for restart. A matching
application `.uf2` can also be copied to the drive.

After restart, check the public key, saved data and TX permission. If the drive
is missing or reports a different board or S140 version, stop and use
[M1 recovery](#m1-recovery).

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
If you intend to discard all application data, enter the following in the USB
Serial Console. This works even when ordinary storage cannot open.

```text
erase m1 storage confirm
```

Wait for the checked erase and restart. Keep the radio isolated until TX
permission is checked. If recovery stops or reports a layout mismatch, do not
repeat it with a different image.

### M7 application update

The M7 does not roll back a failed application update. Use the same role's
application `.bin` only when the installed and new partition layouts match.
If you cannot confirm that match, preserve the existing device and use the
advanced check below before flashing.

In a separate Python environment, substitute your port and matching new
merged image. The command checks the installed partition data against the new
image without erasing anything.

```sh
python -m pip install esptool==5.7.0
python -m esptool --chip esp32s3 --port PORT read-flash 0x8000 0x1000 installed.bin
python - <<'PY'
from pathlib import Path
installed = Path("installed.bin").read_bytes()[:0xc00]
expected = Path("IMAGE-merged.bin").read_bytes()[0x8000:0x8c00]
if len(installed) != 0xc00 or installed != expected:
    raise SystemExit("Stop. Partition tables differ.")
print("Partition tables match.")
PY
```

Proceed only after `Partition tables match.` Choose the application `.bin`
without `-merged` in **Custom Firmware**. Clear **Erase device** after file
selection, flash and check the key and settings after restart.

### M7 recovery

For USB trouble, check the front **USB-5V (Console)** port and close other
serial programs. Reconnect and press **Reload** to reset. If programming still
fails, hold **BOOT** during reset and release it after the device connects.
Retry the matching application only if the existing layout is intact.

To discard saved data at a firmware recovery prompt, use the local USB command
below and wait for restart. If it is interrupted, keep the device isolated and
retry recovery.

```text
erase m7 storage confirm
```

**A full chip erase removes firmware, identity, settings and credentials.** For
manual full recovery, substitute your port and verified merged image. Stop on
any error. This command block is only for an intentional wipe.

```sh
python -m pip install esptool==5.7.0
python -m esptool --chip esp32s3 --port PORT flash-id
python -m esptool --chip esp32s3 --port PORT erase-flash
python -m esptool --chip esp32s3 --port PORT write-flash 0x0 IMAGE-merged.bin
```
