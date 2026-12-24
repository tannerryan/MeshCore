# Companion controls

Use a MeshCore client for settings and chat. Fresh companions have 350 contact
slots and 40 channel slots. Slot 0 is **Public**. The default name is the first
four public key bytes in hex. Forwarding, location sharing, GPS and telemetry
access start off. No default scope is set.

The fresh radio profile is USA/Canada Recommended. Saved settings take
precedence on a compatible update. Client settings save when changed and
apply immediately unless a command below says to reboot.

Contact edits take effect immediately and save about five seconds after the
first change. A failed save retries after five minutes. Check `get storage`
before restarting with unsaved edits.

## Auto Add Contacts

**Auto Add All** is the default after installation or factory reset. In
**Contact Settings**, choose **Auto Add Selected** and check chat users,
repeaters, room servers or sensors. Leave all types unchecked for Off. Save with
the checkmark. The saved hop limit accepts 0 for unlimited, 1 for direct or
2 to 64 for routed discovery. It starts at 0. Overwriting the oldest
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

Display commands apply only to builds with a screen. Use `0` and `1` for
display switches. The CLI does not reliably reject other input for them.

| Command | Result |
| --- | --- |
| `board`, `ver` | Board and firmware version |
| `get storage` | Check contact saves, preferences, applied radio and advert cache errors. |
| `get name`, `set name <name>` | Advertised node name, up to 31 bytes. |
| `get ble.name`, `set ble.name <name>` | Bluetooth name, up to 31 bytes. Omit the value to restore `MeshCore-` plus the node name. Reboot after changes. |
| `set pin <pin>` | Save a PIN from 100000 to 999999. Zero restores the default. Reboot to apply it to new pairings. |
| `get tz.offset`, `set tz.offset <hours>` | UTC offset from -12 to +14 hours, initially zero. |
| `get ui.show_clock`, `set ui.show_clock <0-or-1>` | Display clock, hidden by default (`0`). |
| `get ui.auto_off_delay`, `set ui.auto_off_delay <seconds>` | Display timeout, initially 15 seconds. Accepts unsigned whole seconds from 0 to 4294967295. Zero keeps it on. |
| `get ui.auto_off_blank`, `set ui.auto_off_blank <0-or-1>` | On an M1 screen, blank the display at timeout instead of switching it off. Initially 0. |
| `get ui.auto_off_keep_msgs`, `set ui.auto_off_keep_msgs <0-or-1>` | Keep messages visible when timeout blanking is enabled. Initially 1. |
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

The RAM queue holds 256 messages on M7 and M1 BLE, or 16 on M1 USB and
Ethernet. When full, it replaces the oldest queued channel message if one
exists and otherwise drops the new message. Restart clears the queue.

### Storage

M1 uses a 28 KiB settings volume and a 148 KiB contact and channel volume.
Its cache retains up to 100 received adverts. M7 shares a 896 KiB LittleFS
partition across settings, identity, contacts, channels and cached adverts.
It normally stores at most one received advert for each of the 350 contacts.
An imported or manually added contact can have no cached advert. Cache
writes and deletions can fail independently of contact saves. Check
`get storage` for those errors.

A full contact checkpoint contains 53,200 bytes of records and the change
journal allows 8 KiB before compaction. Each complete 40-slot channel file
takes 2,720 bytes. During a save, the previous and pending copies may both
occupy space. Capacity depends on filesystem metadata and available space for
these writes.

Contact export replies hold at most 175 advert bytes after the response
opcode. A larger cached advert stays stored but is unavailable through the
export command. See the
[frame reference](companion_protocol.md#common-commands).

Fresh companions use two-byte flood paths, RX delay 0, flood factor 0.5,
direct factor 0.2 and multiple ACKs off. Duty limits from 0.1 to 100% save
on change and apply to subsequent sends. Stored contact times can advance
the clock at startup.
A client can use `get/set radio`, `tx`, `dutycycle`, `cad`,
`radio.rxgain`, `int.thresh`, `rxdelay`, `agc.reset.interval`,
`path.hash.mode`, `multi.acks`, `txdelay` and `direct.txdelay`. See the
[radio ranges](cli_commands.md#radio-and-routing). Text radio profile
changes require reboot. The
[binary radio changes](companion_protocol.md#common-commands) apply in the
running session.

M1 companions with a GPS provider use a 300-second first-fix timeout for
periodic searches by default. The client custom setting `gps` accepts
`0` or `1` when GPS is detected. The custom setting `gps_interval` saves the
coordinate update interval in seconds (0 to 86400, with 0 using one second).
Clients with CLI support also have the
[GPS acquisition commands](cli_commands.md#m1-accessories).
Advert location sharing is a separate
[binary setting](companion_protocol.md#common-commands).

## Provision M7 companion Wi-Fi

Wi-Fi starts off with no credentials. For `ThinkNode_M7_companion_radio_wifi`,
use the flasher's **Console**. For `ThinkNode_M7_companion_radio_ble`, use the
connected Bluetooth or Ethernet client.

When changing networks, run `set wifi.clear` first. Changing only the SSID
retains the old password. Replace the values below. An SSID can use up to
32 bytes. Use an 8–63 character printable ASCII passphrase or a 64-digit
hexadecimal WPA/WPA2 key. Leave the password unset for an open network.

```text
set wifi.ssid <ssid>
set wifi.pwd <passphrase>
set wifi.enabled 1
reboot
```

Check `get wifi.status` and `get wifi.ip`. After local USB TCP opt-in, connect
the client to that address on port 5000. `set wifi.enabled 0` stops Wi-Fi.
`set wifi.clear` disables Wi-Fi and removes both credentials. Use
`set wifi.pwd` without a value to clear the password alone. Restart after
changes. Wi-Fi uses DHCP. A listener start failure retries after 30 seconds.
The Ethernet builds also use DHCP and retry failed startup after 30 seconds.

For repeater Wi-Fi, use [MQTT fallback](mqtt_observer.md#wi-fi-fallback).
