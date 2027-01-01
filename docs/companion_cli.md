# Companion controls

Use a MeshCore client for settings and chat. Fresh companions have 350 contact
slots and 40 channel slots. Slot 0 is **Public**. The default name is the first
four public key bytes in hex. Forwarding, location sharing, GPS and telemetry
access start off. No default scope is set.

The [factory radio settings](radio_presets.md#choose-a-profile) apply until
changed. A compatible update keeps saved settings. Changes save and apply
immediately unless stated otherwise.

Contact edits take effect immediately and save about five seconds after the
first change. Failed saves retry after five minutes. Check `get storage` for
`contacts saved` before restarting. A button shutdown saves pending contact
edits first. If the save fails, the companion stays on.

## Auto Add Contacts

**Auto Add All** is the default after installation or factory reset. In
**Contact Settings**, choose **Auto Add Selected** and check chat users,
repeaters, room servers or sensors. Leave all types unchecked for Off. Save with
the checkmark. The hop limit starts at 0 (unlimited). Use 1 for direct
contacts. A limit of `N` from 2 to 64 allows up to `N - 1` hops.
Overwriting the oldest non-favorite starts off.

Existing contacts still update. To add one manually, open **Discover
Contacts**, select the node and tap **Add Contact**. See the
[protocol values](companion_protocol.md#common-commands) for client developers.

## Choose the interface

For [identity backup and restore](installation.md#identity-backup), use the
USB admin password. Bluetooth pairing and TCP access cannot authorize either command.

- On a Bluetooth, Ethernet or Wi-Fi companion, the
  [flasher](https://flasher.meshcore.io/) USB **Console** accepts
  `get public.key`, `get storage`, `get radio.health`, `reboot`,
  [identity commands](installation.md#identity-backup), `get radio`,
  `set radio`, `get tx`, `set tx` and [TX controls](radio_presets.md#enable-transmission).
  The Wi-Fi-only M7 also accepts Wi-Fi commands.
- On USB companion firmware, send
  [binary CLI frames](companion_protocol.md#console-commands). Follow the
  [LoRa confirmation and disable steps](radio_presets.md). Only local USB can
  change TX permission.
- For other commands below, use a client with companion CLI support. Companion
  TCP starts off on M1 Ethernet and M7 Wi-Fi, Ethernet and Bluetooth builds.

**TCP port 5000 has no login or encryption.** Use it only on a trusted
isolated network. Over local USB, use `set tcp on` to allow connections or
`set tcp off` to close sessions and disable the listener. One saved choice
applies to the companion build that enabled it. Switching back to that
build can restore access. Check `get tcp` after a change. If saving fails,
TCP stays off locally but may resume at restart.

On the M7 Bluetooth build, Ethernet and Wi-Fi share a TCP listener. The
first transport to deliver a complete frame owns the session until it
disconnects. The radio discards frames from other transports in the meantime.

If `CLI Rescue` appears after a long button press during the first eight
seconds of startup, restart to resume companion service.

On the M7, verify your [identity backup](installation.md#identity-backup)
before using `rebuild confirm`. Keep power on while the device erases
storage and restores the identity.

## Client commands

Bluetooth scans show up to 29 bytes of the name, including any prefix.
Bluetooth name and PIN settings affect Bluetooth builds. The text commands
for node and Bluetooth names reject square brackets, backslashes, colons,
commas, question marks and asterisks. The optional M1 OLED uses the display
settings below. Use `0` and `1` for switches even if the CLI accepts other
values.

| Command | Result |
| --- | --- |
| `board`, `ver` | Read the board and firmware version. |
| `get storage` | Check contact saves, preferences, applied radio and advert cache errors. |
| `get name`, `set name <name>` | Set the advertised name using up to 31 bytes. Reboot to refresh the default Bluetooth name. |
| `get ble.name`, `set ble.name <name>` | Set a Bluetooth name of up to 31 bytes. Omit the value to restore `MeshCore-` plus the node name. Reboot after changes. |
| `set pin <pin>` | Save a PIN from 100000 to 999999. Zero restores the default. Reboot to apply it to new pairings. |
| `get tz.offset`, `set tz.offset <hours>` | Set the clock display offset from UTC in decimal hours from −12 to +14. It starts at zero. |
| `get ui.show_clock`, `set ui.show_clock <0-or-1>` | Show the clock with `1` or hide it with `0` (default). |
| `get ui.auto_off_delay`, `set ui.auto_off_delay <seconds>` | Set the display timeout to 0 to 4294967295 whole seconds. It starts at 15 seconds. Zero keeps the display on. |
| `get ui.nd_name`, `set ui.nd_name <0-or-1>` | Show discovered nodes by key prefix (`0`) or name (`1`, default). |
| `get ui.gps_action`, `set ui.gps_action <toggle-or-once>` | Use the GPS button to switch GPS on or off (`toggle`, default) or request a single serial GPS fix (`once`, also `trigger` or `1`). |
| `reboot`, `poweroff`, `shutdown` | Restart or request shutdown. |

The Bluetooth PIN defaults to `123456` on headless units. With an M1 display
and no saved PIN, use the random PIN shown at startup. The Bluetooth screen
can turn Bluetooth off until restart. Changing the PIN leaves existing bonds
valid. If pairing fails, forget the device on the phone and pair again.

## Storage

All M7 companions and the M1 Bluetooth build queue 256 incoming messages.
M1 USB and Ethernet companions queue 16. A full queue replaces the oldest
channel message if one exists. Otherwise it drops the new message. If a
new direct message cannot enter the inbox, the radio withholds its ACK.
Restarting clears the queue. See [room delivery and cursor saves][receive].

[receive]: companion_protocol.md#receive-messages

M1 uses a 28 KiB settings volume and a 148 KiB contact and channel volume.
Its cache retains up to 100 received adverts of at most 166 bytes each.
M7 shares an 896 KiB LittleFS partition across settings, identity, contacts,
channels and cached adverts. It normally stores at most one advert for each
of the 350 contacts. It skips cache writes when space is needed for contact
checkpoints and other saved data.
An imported or manually added contact can have no cached advert. Cache
writes and deletions can fail independently of contact saves. Check
`get storage` for those errors.

A full contact checkpoint contains 53,200 bytes of records and the change
journal allows 8 KiB before compaction. Each complete 40-slot channel file
takes 2,720 bytes. During a save, the previous and pending copies may both
occupy space. Capacity depends on filesystem metadata and available space for
these writes.

On M1, an interrupted rename can leave the backup as the only contact
checkpoint. If the primary exists but cannot be validated, startup enters
[storage recovery](installation.md#m1-storage-recovery) with TX off. Back up
flash before erasing.

See [contact export limits](companion_protocol.md#common-commands) for large
adverts. Stored contact times can advance the clock at startup.

## Radio and GPS

Use `get <field>` or `set <field> <value>` in a companion client. The
[radio reference][radio] covers the profile, power, duty cycle and path
width. The [server radio table][server] gives the same ranges and defaults
for `cad`, `radio.rxgain`, `int.thresh`, `rxdelay`, `agc.reset.interval`,
`multi.acks` and `txdelay`. `direct.txdelay` uses the room default. `get freq`
reads the configured frequency. Change it as part of `set radio` and reboot.
Use the [binary commands][binary] to apply radio settings without restarting
or to set forwarding, telemetry, scope and advert location.

[radio]: radio_presets.md
[server]: cli_commands.md#radio-and-routing
[binary]: companion_protocol.md#common-commands

On M1, use the client CLI for [GPS acquisition](cli_commands.md#sensors-and-gps)
or send the custom variable `gps:1` or `gps:0` to enable or disable a detected
receiver. For the coordinate update interval, use the custom variable
`gps_interval` with the same value as `sensor set gps_interval`. Both
variables save and apply immediately.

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

Use `get wifi.ssid`, `get wifi.enabled` and `get wifi.pwd` to check saved
settings. The password query reports only whether one is set. Use
`set wifi.enabled 0` to disable Wi-Fi, `set wifi.clear` to disable it and
remove both credentials, or `set wifi.pwd` without a value to clear just the
password. Changes save immediately and take effect after restart.

Check `get wifi.status` and `get wifi.ip` after restarting. Once TCP is
enabled over USB, connect to that address on port 5000. Wi-Fi and Ethernet
use DHCP and retry failed listener startup after 30 seconds.

For repeater Wi-Fi, use [MQTT fallback](mqtt_observer.md#wi-fi-fallback).
