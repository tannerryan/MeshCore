# Repeater, room server and sensor commands

Use the [flasher's **Console**](installation.md#connect-after-flashing) or
**Console** in [Repeater Setup](https://config.meshcore.io/) for repeaters and
rooms. Enter one command per line.

Settings save on change. Check important changes after restart because some
commands return `OK` even when a save fails. See [MQTT](mqtt_observer.md),
[companions](companion_cli.md) and [terminal chat](terminal_chat_cli.md) for
their controls.

## Identity and access

Check `get role`, `get public.key` and `get name` before making changes. After
power loss, check `clock` and use `time <epoch-seconds>` before remote
administration. Passwords start unset. Set distinct values over USB, up to
15 bytes each.

Fresh repeaters and sensors allow no guest or read-only login. Fresh rooms
allow neither guest posting nor passwordless read-only access. A room guest
password permits posting. `set allow.read.only on` permits read-only access.
An unset admin password blocks new password-based admin logins. A saved admin
access-list grant can still log in after a compatible update.

| Command | Purpose |
| --- | --- |
| `set name <name>` | Use up to 31 UTF-8 bytes, 23 with coordinates. |
| `get owner.info`, `set owner.info <text>` | Public owner information, up to 119 bytes, initially empty. |
| `set lat <degrees>`, `set lon <degrees>` | Both default to 0 degrees. Use latitude within ±90 and longitude within ±180. |
| `get advert.loc`, `set advert.loc <policy>` | Use `none` (default, omit position), `prefs` (saved coordinates) or `share` (GPS). |
| `password <value>` | Set the remote administrator password. |
| `get guest.password`, `set guest.password <value>` | Check status or set guest access. Room guests can post. Omit the value to clear. |
| `get ro.password`, `set ro.password <value>` | Check or set repeater or sensor read-only access. Omit the value to clear. |
| `get allow.read.only`, `set allow.read.only on`, `set allow.read.only off` | Control room reading without a valid password. Initially off. |
| `get acl`, `setperm <public-key> <permission>` | List or set access for a full key. Use 0 to remove, 1 for read-only, 2 for read-write or 3 for admin. |
| `room.post <text>` | Post as the room server with TX on. It holds 32 recent posts in RAM. |

Only room administrators in the access list persist after restart.

## Radio and routing

Read the [defaults, limits and save warnings](radio_presets.md) first. The
dedicated observer stays receive-only. For a setting, use `get <field>` to
inspect it or `set <field> <value>` to change it.

| Field | Values and effect | Fresh default |
| --- | --- | --- |
| `radio`, `freq` | `<MHz>,<kHz>,<SF>,<CR>` or just MHz for local `freq`. Reboot to apply. | USA/Canada Recommended: 910.525 MHz, 62.5 kHz, SF7, CR5 |
| `tx` | Power in dBm. Check TX status after a change. | 22 dBm requested |
| `dutycycle`, `af` | Duty cycle from 1 to 100%, or airtime factor from 0 to 9. | 50%, factor 1 |
| `repeat` | Forwarding `on` or `off`. Rooms reject `on`. | On for repeaters. Off for rooms and sensors. |
| `radio.rxgain`, `cad` | Boosted gain where supported and channel activity detection. Use `on` or `off`. | Gain on for M1 repeater and room, off for M7 and M1 sensor. CAD off. |
| `int.thresh` | Interference threshold, 0 to 255 dB. Zero disables it. | 0 |
| `agc.reset.interval` | Multiples of 4 seconds from 4 to 1020, or 0 to disable. | 0 |
| `txdelay`, `direct.txdelay`, `rxdelay` | Flood and direct factors 0 to 2. RX base 0 to 20. | 0.5, 0.3 on repeaters or 0.2 on rooms and sensors, 0 RX |
| `multi.acks` | Multiple acknowledgments off (0) or on (1). | 0 |
| `path.hash.mode` | Modes 0, 1 and 2 use one, two and three bytes per hop. | 1 (two bytes) |
| `loop.detect` | Repeater only. Choose `off`, `minimal`, `moderate` or `strict`. | minimal |
| `flood.max`, `flood.max.unscoped`, `flood.max.advert` | Each accepts 0 to 64 hops. Sensors apply only the overall limit. | 64, 64, 8 |

Check `get lora.tx`. Only USB can run `lora tx confirm` or `lora tx off`. A
different profile with `tempradio <MHz>,<kHz>,<SF>,<CR>,<minutes>` revokes
permission. Wait for the saved profile to return after 1 to 35791 minutes before
confirming.

## Adverts and discovery

1. Check `get lora.tx`. After confirmation, `advert.zerohop` requests a local
   advert and `advert` requests a flood. Neither boot nor confirmation sends an
   advert.
2. Check `get advert.interval` and `get flood.advert.interval`. Fresh repeaters
   use 240 minutes and 23 hours. Rooms and sensors start at zero. Zero
   disables a timer. The dedicated observer cannot advertise.
3. For periodic adverts use `set advert.interval <minutes>` (60 to 240, rounded
   down to an even minute) or `set flood.advert.interval <hours>` (3 to 168).
   Timers restart after reboot or reactivation.

M1 sensors sample every 60 seconds. Battery alerts require eligible contacts
and TX permission. Low triggers below 3.6 V and critical below 3.4 V.

On repeaters, use `neighbors` to list recent direct repeater adverts (initially
empty, newest first) and `neighbor.remove <public-key-prefix>` to delete one.
`discover.neighbors` requests radio replies.
[Passive MQTT snapshots](mqtt_observer.md#passive-neighbors) use received
adverts only.

## Advanced: repeater flood regions

The wildcard `*` allows unscoped floods by default. Scoped floods require a
matching allowed region.

1. Inspect `region`, `region get <name>`, `region list allowed` or
   `region list denied`.
2. Add or move a region with `region put <name> [parent]`. This allows flooding
   even for a previously denied entry. Use `region denyf <name>` to block it or
   `region allowf <name>` to allow it.
3. Inspect the result before `region save`. An error can leave earlier changes
   in memory.

| Command | Use |
| --- | --- |
| `region home [name]`, `region default [name]` | Read or set the home region and default scope. Setting a default allows flooding there and saves the map immediately. |
| `region remove <name>` | Remove a region after moving or removing its children. |
| `region load` | Replace the map with indented lines. |
| `region def <tokens>` | Create nested regions with flooding allowed. |

Before `region load`, record the current map. A blank line replaces it and
omitted regions are removed. Use the flasher's **Console** to preserve leading
spaces. Start with one space and add one per level, up to seven. Append ` F`
to allow flooding on a new entry. Existing names retain their flags.

For `region def`, start at `*`. Append a vertical bar and a name to jump to
that region after each insertion.

## Advanced: diagnostics and recovery

- Use `stats-core`, `stats-radio` and `stats-packets` over USB. Compare
  `flood_rx` and `flood_tx` during traffic. Record counters before
  `clear stats`.
- Use `get radio.health` over local USB on text-console roles, including
  companions and terminal chat. `rx` counts complete CRC-checked RF reads, and
  `age_s` is seconds since the last such read or `never`. `rec` counts
  successful radio recovery events. `last` is `startup`, `rx-start`, `header` or
  `none`. `fail` counts failed startup and receive-arm attempts. Scheduled AGC
  maintenance is not counted. These RAM values reset on reboot. `clear stats`
  also resets them where available. A quiet channel does not trigger recovery.
- On a repeater or room logging starts off. Use `log start`, `log stop` and
  `log` to capture and read packet logs. Save any needed records before
  `log erase`.
- Check `power` or [M1 power diagnostics](nrf52_power_management.md). Repeater
  power saving starts off. Use `powersaving`, `powersaving on` or
  `powersaving off`.
- Use `clock sync` from a remote admin to advance time to the sender's
  timestamp. If the clock is ahead, `clkreboot` resets time and restarts. Set
  the correct time again.
- Use `reboot` to restart or `poweroff` or `shutdown` to request shutdown. On
  M1, `start ota` over USB opens a two-minute BLE DFU connection window.
- The USB command `erase` removes the role's identity and settings. Check
  [what survives](radio_presets.md#what-a-reset-removes). M7 restarts
  automatically. Restart M1 after success.

## Atlavox M1 Ethernet console

The RAK13800 repeater and room server console starts off after installation or
reset. **Use only on a trusted isolated network.** Credentials and commands
travel in plaintext.

1. Over USB, set a separate admin password with `set eth.password <value>`
   (default unset). Enter `set eth.console on`, verify `get eth.console` and
   read the address with `eth.status`.
2. Connect to TCP port 23. Send `auth <password>` within 15 seconds as the first
   line. Wait for `OK`.
3. Over USB, enter `set eth.console off` to close the session and listener. The
   choice survives reboot. Changing the password also closes the session. Use
   `set eth.password` without a value to clear it.

## M1 accessories

GPS starts off and requires a GPS provider. The RS-232 builds exclude GPS.

- **RS-232:** Check `get bridge.type` and `get bridge.enabled`. The bridge
  starts enabled. Use `set bridge.enabled on` or `off`. `bridge.baud` defaults
  to 115200 (range 9600 to 115200), `bridge.delay` to 500 ms (range 0 to
  10000), and `bridge.source` to `tx` (`rx` is optional).
- **Sensors:** Use `sensor list [start]`, `sensor get <key>` and
  `sensor set <key> <value>` for attached drivers.
- **GPS:** Use `gps on`, `gps off`, `gps fix`, `gps fix_stats`, `gps diag` or
  `gps once`. `gps once -s` also syncs time. `gps period <duration>` enables
  periodic fixes. Zero means continuous. `gps firstfix <duration>` defaults
  to 3600 seconds. Durations accept `s`, `m`, `h` or `d` suffixes.
- **Location:** `gps setloc` saves the current coordinates for adverts. Check
  the location policy first.
