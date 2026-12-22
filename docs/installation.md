# Firmware targets, updates and recovery

Open the [web flasher](https://flasher.meshcore.io/) in Chrome or Edge. Choose **Custom Firmware** to flash and **Console** for the USB Serial Console.

**Back up first. A settings export does not include the identity.** Keep a separate secure backup of identity, contacts, channels and credentials. Erasing destroys data. Recheck the erase selection after choosing the file.

| Situation | Atlavox M1 | ThinkNode M7 |
| --- | --- | --- |
| Blank first install | Confirm RAK4631 and S140 6.1.1. Use the application ZIP without erasing. | Use `-merged.bin` at `0x0` with **Erase device** checked. |
| Previously used or unknown storage | Isolate the radio. Preserve flash. If startup refuses the store, see [local storage recovery](#m1-storage-recovery). | Preserve flash. Check the layout and [storage recovery](#m7-recovery) before replacing data. |
| Compatible update | [Use the application ZIP](#m1-update). Skip erasure. | [Match the partition table](#m7-application-update). Use the application `.bin` at `0x10000` with **Erase device** cleared. |
| Intentional wipe | Review [reset scope](radio_presets.md#what-a-reset-removes). For an unusable store use local USB recovery. | After backup use the merged image with erasure for a clean install. A server filesystem reset keeps MQTT credentials. |
| Bootloader recovery | [Check USB and bootloader](#m1-recovery) separately from storage. | [Use the ESP32-S3 boot controls](#m7-recovery). Only a merged image includes the bootloader and partition table. |

Start with the [M1 Bluetooth companion](atlavox_m1.md), [M7 repeater](thinknode_m7.md) or [M7 observer](mqtt_observer.md). Only local images are available. [Build the selected target](../CONTRIBUTING.md#prepare-the-build-tools) and look in `out/<target>/`. Recheck **Erase device** after every M7 file selection. The previous selection can persist.

## Choose a target

| Atlavox M1 target | Use |
| --- | --- |
| `RAK_4631_companion_radio_ble` | Bluetooth companion with optional display |
| `RAK_4631_companion_radio_usb` | USB companion |
| `RAK_4631_companion_radio_ethernet` | TCP companion with RAK13800 |
| `RAK_4631_repeater` | Repeater |
| `RAK_4631_repeater_gps_power` | Repeater with switched power for serial GPS |
| `RAK_4631_repeater_ethernet` | Repeater with RAK13800 console |
| `RAK_4631_repeater_bridge_rs232_serial1` | RS-232 repeater bridge on Serial1 |
| `RAK_4631_repeater_bridge_rs232_serial2` | RS-232 repeater bridge on Serial2 |
| `RAK_4631_room_server` | Room server |
| `RAK_4631_room_server_ethernet` | Room server with RAK13800 console |
| `RAK_4631_sensor` | Sensor with WisBlock accessories |
| `RAK_4631_terminal_chat` | USB terminal chat |
| `RAK_4631_kiss_modem` | USB KISS modem |

The GPS power build switches the shared WisBlock slot rail. Use the regular repeater if another accessory needs continuous power. Match the Ethernet or RS-232 build to the attached module.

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

## Connect after flashing

If the radio fails to start, setup waits and retries every 30 seconds after the initial attempts. Check power and the radio connection if startup stalls.

Close other serial programs. Choose **Console** on the [web flasher](https://flasher.meshcore.io/) and select the application port, or use 115200 baud with carriage return or CRLF.

- Use USB text for repeaters and rooms. Verify role and clock. Check [Repeater Setup limitations](thinknode_m7.md#optional-repeater-setup) before importing settings.
- Use the [server commands](cli_commands.md) for sensors and the flasher console for the [observer](mqtt_observer.md). Check `board`, `get role`, `get public.key` and `ver` (compatibility level `v1.19.0`, build date and fork version).
- For [companions](companion_cli.md), use a MeshCore client. USB companions and [KISS modems](kiss_modem_protocol.md) require binary frames. [M1 terminal chat](terminal_chat_cli.md) uses text.

Check [radio settings and transmission permission](radio_presets.md) for the chosen role. A saved profile can resume transmission without a network connection.

## Updates and recovery

1. Attach antennas before power. Use RF isolation, stable power and a USB data cable.
2. Record the public key, role and settings. Back up identity, contacts, channels and credentials securely. Stop if needed data cannot be restored.
3. [Verify the replacement](../RELEASE.md#check-the-files). Match the role, bootloader and layout. Server roles can share passwords, access lists and MQTT settings. Review them before changing roles.
4. Follow the [M1 update](#m1-update) or [M7 application update](#m7-application-update) below. After restart, compare the public key, settings and saved data. Restore mesh time and check TX permission before returning to service.

If storage fails or the key changes, preserve a flash backup. Damaged records can stop startup. Check the [reset limits](radio_presets.md#what-a-reset-removes) before erasing.

### M1 update

**Back up before updating or changing roles.** Use only M1 builds that support this page layout. Incompatible firmware can erase data or restore stale settings. Keep power stable during saves.

1. Double-press WisBlock reset. Check `RAK4631/INFO_UF2.TXT` for RAK4631 and S140 6.1.1 (`0x00B6`). ThinkNode M1 and RAK3401 use different firmware.
2. Skip erasure. In the [web flasher](https://flasher.meshcore.io/), choose **Custom Firmware**, select the application ZIP, click **Flash!** and select the bootloader port. Alternatively, copy the matching application `.uf2` to the drive.
3. Wait for reboot. Bootloader staging can vary, so verify the saved data after either update. For the BLE companion, [check storage in the USB Serial Console](atlavox_m1.md#enable-lora-transmission-over-usb).

Every M1 image reserves 12 KiB from `0xB5000` for page recovery and 64 KiB from `0xB8000` for terminal contact snapshots. Companion storage uses 148 KiB from `0xC8000`. The 28 KiB primary volume starts at `0xED000`. These volume addresses are logical. Back up the whole flash to preserve the page map.

If USB reports a storage or identity error, keep the device isolated. Preserve the flash before attempting recovery. A failed flash operation can block further saves until restart. Check the public key, stored data and TX permission after restarting.

### M1 recovery

1. If the drive is missing, try another data cable, check [power](nrf52_power_management.md) and double-press the baseboard reset again. This also works when the application only advertises BLE DFU.
2. **Bootloader changes and flash erasure can destroy user data. Back up first.** If the bootloader or SoftDevice differs, follow the [RAK4631 bootloader guide](https://docs.rakwireless.com/product-categories/wisblock/rak4631/bootloader-update/). A compatible stock bootloader supports USB installation.

For a verified RAK4631 nRF52840 with matching board ID and compatible S140 only, [OTAFix](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX) is optional. A matching `_nosd.uf2` update retains the SoftDevice. Skip it if unsure.

### M1 pairing

After a PIN change, forget the old pairing on the phone. Restart the M1, reconnect and check the public key. Pairing failures alone do not call for erasure.

### M1 storage recovery

On a first install over other firmware, an M1 storage fault can prevent startup. **Back up flash first.** In the application USB Serial Console enter `erase m1 storage confirm` only if you intend to discard all application data. The recovery prompt works even if storage cannot mount. It checks the layout, erases and verifies `0xB5000` through `0xF3FFF` and restarts with TX off. Retry after interruption. Stop on a layout refusal. Never erase for a compatible update.

### M7 application update

The M7 has one 3 MiB application slot in 4 MiB flash and no automatic rollback. PSRAM adds no flash.

1. Confirm bootloader compatibility. Compare partitions in a new directory and Python environment. Substitute the USB port and matching merged image below.

```sh
python -m pip install esptool==4.5.1
python -m esptool --chip esp32s3 --port PORT read_flash 0x8000 0x1000 installed.bin
python - <<'PY'
from pathlib import Path
installed = Path("installed.bin").read_bytes()[:0xc00]
expected = Path("IMAGE-merged.bin").read_bytes()[0x8000:0x8c00]
if len(installed) != 0xc00 or installed != expected:
    raise SystemExit("Stop. Partition tables differ.")
print("Partition tables match.")
PY
```

2. Proceed only if the read succeeds and the tables match. **Erasing removes the bootloader, partition table, identity and settings. An application file alone cannot restore them.**
3. Choose **Custom Firmware** and the application `.bin` without `-merged`. **Clear Erase device** each time you select a file. The flasher can remember the previous selection.
4. Click **Flash!** and choose the M7 port. The flasher writes the application at `0x10000`.

### M7 recovery

If storage or identity verification fails, TX stays off. Back up flash and recover the original identity if possible. To discard all settings, credentials and identity at the recovery prompt, use `erase m7 storage confirm` over local USB. Wait for restart. If interrupted, keep the device isolated and retry recovery.

1. Check the [front USB console port](https://www.elecrow.com/download/product/LMM15507D/Quick_Guide_of_ThinkNode_M7_for_Meshtastic.pdf). The USB bridge can appear as `1a86:7522`. Close other serial programs, reconnect and press **Reload** to reset.
2. If automatic programming fails, hold the internal **BOOT** control during reset and release it once the device connects. Retry the matching application on an intact layout.
3. **A full erase destroys all firmware, identities, settings and credentials.** After backup, use the [clean install](thinknode_m7.md#flash-the-repeater) with the merged image for your role.

For manual recovery with esptool 4.5.1, substitute your USB port and verified merged image. Stop on any error.

```sh
python -m esptool --chip esp32s3 --port PORT flash_id
python -m esptool --chip esp32s3 --port PORT erase_flash
python -m esptool --chip esp32s3 --port PORT write_flash 0x0 IMAGE-merged.bin
```
