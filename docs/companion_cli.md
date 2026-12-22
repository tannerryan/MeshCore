# Companion controls

Use a MeshCore client for settings and chat. Fresh companions have 350 contact slots and 40 channel slots. Slot 0 starts as **Public**. The default name is the first four public key bytes in hex. Forwarding, location sharing, GPS and telemetry access start off. The default scope is unset.

**Back up contacts before updates.** Contact edits take effect in memory immediately. The first change schedules a save five seconds later. A failed save retries after five minutes. Run `get storage` before restarting. See [M1 recovery space](installation.md#m1-update).

## Auto Add Contacts

**Auto Add All** is the default after installation or factory reset. In **Contact Settings**, choose **Auto Add Selected** and check chat users, repeaters, room servers or sensors. Leave all types unchecked for Off. Save with the checkmark. The hop limit starts unlimited and overwriting the oldest non-favorite starts off.

Existing contacts still update. To add a node manually, open **Discover Contacts**, select it and tap **Add Contact**. See [protocol values](companion_protocol.md#common-commands).

## Choose the interface

- On a Bluetooth, Ethernet or Wi-Fi companion, the [flasher](https://flasher.meshcore.io/) **Console** accepts `get storage`, `get radio`, `get radio.health`, `get tx`, `get lora.tx`, `set radio <MHz>,<kHz>,<SF>,<CR>`, `set tx <dBm>`, `lora tx confirm`, `lora tx off` and `reboot` over USB. The Wi-Fi-only M7 also accepts Wi-Fi commands.
- On USB companion firmware, send [binary CLI frames](companion_protocol.md#console-commands). Follow the [LoRa confirmation and disable steps](radio_presets.md). Only local USB can change TX permission.
- For other commands below, use a client with companion CLI support. TCP starts off. On the M1 Ethernet and M7 Wi-Fi, Ethernet and Bluetooth builds, use local USB text commands `get tcp`, `set tcp on` and `set tcp off`. The setting survives restart. Disabling closes network sessions. **Anyone with network access can control an enabled companion.** Port 5000 has no login or encryption. Use only on a trusted isolated network. On the M7 with multiple transports, the first active client owns the session until it disconnects.

## Client commands

Display settings require a build with display support. The M1 BLE build detects the screen. M7 builds using a null display have no visible UI. M1 USB and Ethernet and M7 USB omit these controls.

| Command | Result |
| --- | --- |
| `board`, `ver` | Board and firmware version |
| `get storage` | Check contacts (pending, saved or failed), preferences (clean or failed), radio (pending, applied or unapplied) and advert cache failures since boot. |
| `get name`, `set name <name>` | Advertised node name, up to 31 bytes. |
| `get ble.name`, `set ble.name <name>` | Bluetooth name, up to 31 bytes. Omit the value to restore `MeshCore-` plus the node name. Reboot after changes. |
| `set pin <pin>` | Save a PIN from 100000 to 999999. Zero restores the default. Reboot and pair again. |
| `get tz.offset`, `set tz.offset <hours>` | UTC offset from -12 to +14 hours, initially zero. |
| `get ui.show_clock`, `set ui.show_clock <0-or-1>` | Display clock, hidden by default (`0`). |
| `get ui.auto_off_delay`, `set ui.auto_off_delay <seconds>` | Display timeout, initially 15 seconds. Zero keeps it on. |
| `get ui.nd_name`, `set ui.nd_name <0-or-1>` | Show discovered nodes by key prefix or by name (default `1`). |
| `get ui.gps_action`, `set ui.gps_action <toggle-or-once>` | GPS button with a display and GPS. Defaults to `toggle`. |
| `reboot`, `poweroff`, `shutdown` | Restart or request shutdown |

The headless BLE PIN defaults to `123456`. With a detected M1 display and no saved PIN, use the random PIN shown at startup. See the [M1 pairing steps](atlavox_m1.md#pair-and-set-the-radio).

**M7 BLE companion only.** If your phone was paired with Bluedroid, forget the M7 in the phone’s Bluetooth settings once. Reconnect in the MeshCore app and enter the M7’s PIN. Leave the M7’s flash intact.

The offline queue holds 256 messages on M7 and M1 BLE or 16 on M1 USB and Ethernet.

Fresh companions use two-byte flood paths (mode 1), RX delay 0, flood factor 0.5, direct factor 0.2 and multiple ACKs off. See [radio defaults](radio_presets.md#more-defaults). The [radio controls](cli_commands.md#radio-and-routing) for frequency readback, power, profile, duty cycle, delays, CAD, RX gain, interference threshold, AGC, path hash size and multiple ACKs also work through the client.

## Provision M7 companion Wi-Fi

Wi-Fi starts disabled with no saved credentials. For `ThinkNode_M7_companion_radio_wifi`, open the USB Serial Console. For `ThinkNode_M7_companion_radio_ble`, use the connected Bluetooth or Ethernet client.

1. When changing networks, use `set wifi.clear` first. Changing the SSID alone retains the old password. Use up to 32 bytes for the SSID and 8 to 63 for the password. Leave the password unset for an open network.

```text
set wifi.ssid <ssid>
set wifi.pwd <passphrase>
set wifi.enabled 1
reboot
```

2. Check `get wifi.status` and `get wifi.ip`. After USB opt-in, connect the client to that address on port 5000.
3. Use `get wifi.ssid` and `get wifi.enabled` to inspect settings. To stop Wi-Fi, use `set wifi.enabled 0`. To remove saved credentials, use `set wifi.clear`. Reboot after changes.

For repeater Wi-Fi, use [MQTT fallback](mqtt_observer.md#wi-fi-fallback).
