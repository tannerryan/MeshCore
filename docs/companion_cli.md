# Companion controls

Use a MeshCore client for settings and chat. Fresh companions have 350 contact
slots and 40 channel slots. Slot 0 is **Public**. The default name is the first
four public key bytes in hex. Forwarding, location sharing, GPS and telemetry
access start off. No default scope is set.

The fresh radio profile is USA/Canada Recommended. Saved settings take
precedence on a compatible update.

Contact edits take effect immediately and save about five seconds after the
first change. A failed save retries after five minutes. Check `get storage`
before restarting with unsaved edits.

## Auto Add Contacts

**Auto Add All** is the default after installation or factory reset. In
**Contact Settings**, choose **Auto Add Selected** and check chat users,
repeaters, room servers or sensors. Leave all types unchecked for Off. Save with
the checkmark. The hop limit starts unlimited and overwriting the oldest
non-favorite starts off.

Existing contacts still update. To add one manually, open **Discover
Contacts**, select the node and tap **Add Contact**. See the
[protocol values](companion_protocol.md#common-commands) for client developers.

## Choose the interface

- On a Bluetooth, Ethernet or Wi-Fi companion, the
  [flasher](https://flasher.meshcore.io/) USB **Console** accepts local storage,
  radio and TX commands. Use [LoRa transmission controls](radio_presets.md)
  there. The Wi-Fi-only M7 also accepts Wi-Fi commands.
- On USB companion firmware, send
  [binary CLI frames](companion_protocol.md#console-commands). Follow the
  [LoRa confirmation and disable steps](radio_presets.md). Only local USB can
  change TX permission.
- For other commands below, use a client with companion CLI support. Companion
  TCP starts off. On the M1 Ethernet and M7 Wi-Fi, Ethernet and Bluetooth
  builds, local USB `set tcp on` opts in. `get tcp` reads the saved choice.
  `set tcp off` closes sessions. **Port 5000 has no login or encryption.**
  Use it only on a trusted isolated network. On an M7 with several transports,
  the first connected client owns the session until it disconnects.

## Client commands

Display commands apply only to builds with a screen.

| Command | Result |
| --- | --- |
| `board`, `ver` | Board and firmware version |
| `get storage` | Check contact saves, preferences, applied radio and advert cache errors. |
| `get name`, `set name <name>` | Advertised node name, up to 31 bytes. |
| `get ble.name`, `set ble.name <name>` | Bluetooth name, up to 31 bytes. Omit the value to restore `MeshCore-` plus the node name. Reboot after changes. |
| `set pin <pin>` | Save a PIN from 100000 to 999999. Zero restores the default. Reboot to apply it to new pairings. |
| `get tz.offset`, `set tz.offset <hours>` | UTC offset from -12 to +14 hours, initially zero. |
| `get ui.show_clock`, `set ui.show_clock <0-or-1>` | Display clock, hidden by default (`0`). |
| `get ui.auto_off_delay`, `set ui.auto_off_delay <seconds>` | Display timeout, initially 15 seconds. Zero keeps it on. |
| `get ui.nd_name`, `set ui.nd_name <0-or-1>` | Show discovered nodes by key prefix or by name (default `1`). |
| `get ui.gps_action`, `set ui.gps_action <toggle-or-once>` | GPS button with a display and GPS. Defaults to `toggle`. |
| `reboot`, `poweroff`, `shutdown` | Restart or request shutdown |

The headless BLE PIN defaults to `123456`. With a detected M1 display and no
saved PIN, use the random PIN shown at startup. See the
[M1 pairing steps](atlavox_m1.md#pair-and-configure).
Changing the PIN leaves existing Bluetooth bonds valid, so previously paired
clients may reconnect without entering the new PIN.

**M7 BLE companion only:** If pairing fails, forget the M7 in the phone's
Bluetooth settings, then pair again in the MeshCore app.

The offline queue holds 256 messages on M7 and M1 BLE, or 16 on M1 USB and
Ethernet.

Fresh companions use two-byte flood paths, RX delay 0, flood factor 0.5,
direct factor 0.2 and multiple ACKs off. Other
[radio controls](cli_commands.md#radio-and-routing) are available through a
client.

## Provision M7 companion Wi-Fi

Wi-Fi starts off with no credentials. For `ThinkNode_M7_companion_radio_wifi`,
use the flasher's **Console**. For `ThinkNode_M7_companion_radio_ble`, use the
connected Bluetooth or Ethernet client.

When changing networks, run `set wifi.clear` first. Changing only the SSID
retains the old password. Replace the values below. An SSID can use up to
32 bytes and a password 8 to 63 bytes. Leave the password unset for an open
network.

```text
set wifi.ssid <ssid>
set wifi.pwd <passphrase>
set wifi.enabled 1
reboot
```

Check `get wifi.status` and `get wifi.ip`. After local USB TCP opt-in, connect
the client to that address on port 5000. `set wifi.enabled 0` stops Wi-Fi.
`set wifi.clear` removes credentials. Restart after changes.

For repeater Wi-Fi, use [MQTT fallback](mqtt_observer.md#wi-fi-fallback).
