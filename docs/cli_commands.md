# Repeater, room server and sensor commands

Use the [USB Serial Console](installation.md#connect-after-flashing) or **Console** in [Repeater Setup](https://config.meshcore.io/) for repeaters and rooms. Enter one command per line.

Settings save on change. Verify after reboot because some commands return OK on storage failure. See [MQTT](mqtt_observer.md), [companions](companion_cli.md) and [terminal chat](terminal_chat_cli.md) for their controls.

## Identity and access

1. Check `board`, `ver`, `get role`, `get public.key` and `get name`.
2. Check UTC with `clock` after power loss. Connect Setup or advance time with `time <epoch-seconds>` before remote administration.
3. Passwords start unset. Set distinct values over USB, up to 15 bytes each. Changes leave authorized keys intact. Review `get acl` after restart.

| Command | Purpose |
| --- | --- |
| `set name <name>` | Use up to 31 UTF-8 bytes, 23 with coordinates. |
| `get owner.info`, `set owner.info <text>` | Public owner information, up to 119 bytes, initially empty. |
| `set lat <degrees>`, `set lon <degrees>` | Both default to 0 degrees. Use latitude within ±90 and longitude within ±180. |
| `get advert.loc`, `set advert.loc <policy>` | Use `prefs` (saved coordinates, default), `none` (omit) or `share` (GPS). |
| `password <value>` | Set the remote administrator password. |
| `get guest.password`, `set guest.password <value>` | Check status or set guest access. Room guests can post. Omit the value to clear. |
| `get ro.password`, `set ro.password <value>` | Check or set repeater or sensor read-only access. Omit the value to clear. |
| `get allow.read.only`, `set allow.read.only on`, `set allow.read.only off` | Control room reading without a valid password. Initially off. |
| `get acl`, `setperm <public-key> <permission>` | List access or set a full key to 1 for read-only, 2 for read-write or 3 for admin. Use 0 to remove access. Only room administrators persist after restart. |
| `room.post <text>` | Post as the room server with TX on. It holds 32 recent posts in RAM. |

When a room changes from TX off to on, a retry can receive an ACK for a post the room discarded. Verify the post with a second reader.

## Radio and routing

Read the [defaults, limits and save warnings](radio_presets.md) first. The dedicated observer stays receive-only. For a setting, use `get <field>` to inspect it or `set <field> <value>` to change it.

| Field | Values and effect | Fresh default |
| --- | --- | --- |
| `radio`, `freq` | `<MHz>,<kHz>,<SF>,<CR>` or just MHz for local `freq`. Reboot to apply. | 869.618 MHz, 62.5 kHz, SF8, CR5 |
| `tx` | Power in dBm. Check TX status after a change. | 22 dBm requested |
| `dutycycle`, `af` | Duty cycle (1 to 100%) equals 100 divided by one plus the airtime factor. `set af` accepts 0 to 9. | 50%, factor 1 |
| `repeat` | Forwarding `on` or `off`. Rooms reject `on`. | On for repeaters. Off for rooms and sensors. |
| `radio.rxgain`, `cad` | Boosted gain where supported and channel activity detection. Use `on` or `off`. | Gain on for M1 repeater and room, off for M7 and M1 sensor. CAD off. |
| `int.thresh` | Interference threshold, 0 to 255 dB. Zero disables it. | 0 |
| `agc.reset.interval` | Multiples of 4 seconds from 4 to 1020, or 0 to disable. | 0 |
| `txdelay`, `direct.txdelay`, `rxdelay` | Flood and direct factors from 0 to 2, RX base from 0 to 20. | 0.5, 0.3 on repeaters or 0.2 on rooms and sensors, 0 RX |
| `multi.acks` | Multiple acknowledgments off (0) or on (1). | 0 |
| `path.hash.mode` | Modes 0, 1 and 2 use one, two and three bytes per hop. | 1 (two bytes) |
| `loop.detect` | Repeater only. Choose `off`, `minimal`, `moderate` or `strict`. | minimal |
| `flood.max`, `flood.max.unscoped`, `flood.max.advert` | Each accepts 0 to 64 hops. Sensors apply only the overall limit. | 64, 64, 8 |

Check `get lora.tx`. Only USB can run `lora tx confirm` or `lora tx off`. A different profile with `tempradio <MHz>,<kHz>,<SF>,<CR>,<minutes>` revokes permission. Wait for the saved profile to return after 1 to 35791 minutes before confirming.

## Adverts and discovery

1. Check `get lora.tx`. After confirmation, `advert.zerohop` requests a local advert and `advert` requests a flood. Neither boot nor confirmation sends an advert.
2. Check `get advert.interval` and `get flood.advert.interval`. Both start at zero, which disables the timer.
3. For periodic adverts use `set advert.interval <minutes>` (60 to 240, rounded down to an even minute) or `set flood.advert.interval <hours>` (3 to 168). Timers restart after reboot or reactivation.

M1 sensors sample every 60 seconds. Battery alerts require eligible contacts. Low triggers below 3.6 V and critical below 3.4 V. A recovery while TX is off can leave the next alert suppressed.

On repeaters, use `neighbors` to list recent direct repeater adverts (initially empty, newest first) and `neighbor.remove <public-key-prefix>` to delete one. `discover.neighbors` requests radio replies. [Passive MQTT snapshots](mqtt_observer.md#passive-neighbors) use received adverts only.

## Repeater flood regions

The wildcard `*` allows unscoped floods by default. Scoped floods require a matching allowed region.

1. Inspect `region`, `region get <name>`, `region list allowed` or `region list denied`.
2. Add or move a region with `region put <name> [parent]`. This allows flooding even for a previously denied entry. Use `region denyf <name>` to block it or `region allowf <name>` to allow it.
3. Inspect the result before `region save`. An error can leave earlier changes in memory.

| Command | Use |
| --- | --- |
| `region home [name]`, `region default [name]` | Read or set the home region and default scope. Setting a default allows flooding there and saves the map immediately. |
| `region remove <name>` | Remove a region after moving or removing its children. |
| `region load` | **Record the current map first. A blank line replaces it and drops omitted regions.** Use the flasher's USB Serial Console to preserve indentation. Start with one space, adding one per level up to seven. Append ` F` to allow flooding on a new entry. Existing names retain their flags. |
| `region def <tokens>` | Create nested regions with flooding allowed. Start at `*`. Append a vertical bar and a name to jump to that region after each insertion. |

## Diagnostics and recovery

- Use `stats-core`, `stats-radio` and `stats-packets` over USB. Compare `flood_rx` and `flood_tx` during a [forwarding test](thinknode_m7.md#enable-lora-and-check-forwarding). Record counters before `clear stats`.
- Use `get radio.health` over local USB on text-console roles, including companions and terminal chat. `rx` counts complete CRC-checked RF reads, and `age_s` is seconds since the last such read or `never`. `rec` counts successful radio recovery events. `last` is `startup`, `rx-start`, `header` or `none`. `fail` counts failed startup and receive-arm attempts. Scheduled AGC maintenance is not counted. These RAM values reset on reboot. `clear stats` also resets them where available. A quiet channel does not trigger recovery.
- On a repeater or room logging starts off. Use `log start`, `log stop` and `log` to capture and read packet logs. Save any needed records before `log erase`.
- Check `power` or [M1 power diagnostics](nrf52_power_management.md). Repeater power saving starts off. Use `powersaving`, `powersaving on` or `powersaving off`.
- Use `clock sync` from a remote admin to advance time to the sender's timestamp. If the clock is ahead, `clkreboot` resets time and restarts. Set the correct time again.
- Use `reboot` to restart or `poweroff` or `shutdown` to request shutdown. On M1, `start ota` over USB opens a two-minute BLE DFU connection window.
- **Back up first.** The USB command `erase` formats the primary filesystem, including the identity. Check [what survives](radio_presets.md#what-a-reset-removes) before use. M7 restarts automatically. Restart M1 immediately after success.

## Atlavox M1 Ethernet console

The RAK13800 repeater and room server console starts off after installation or reset. **Use only on a trusted isolated network.** Credentials and commands travel in plaintext.

1. Over USB, set a separate admin password with `set eth.password <value>` (default unset). Enter `set eth.console on`, verify `get eth.console` and read the address with `eth.status`.
2. Connect to TCP port 23. Send `auth <password>` within 15 seconds as the first line. Wait for `OK`.
3. Over USB, enter `set eth.console off` to close the session and listener. The choice survives reboot. Changing the password also closes the session. Use `set eth.password` without a value to clear it.

## M1 accessories

GPS starts off. GPS commands require a GPS provider. Both RS-232 builds exclude GPS.

| Accessory | Commands |
| --- | --- |
| RS-232 | Check `get bridge.type` and `get bridge.enabled`. Use `set bridge.enabled on` or `set bridge.enabled off`. The bridge starts enabled. |
| Bridge timing | Use `get` or `set` with `bridge.baud` (9600 to 115200, default 115200), `bridge.delay` (0 to 10000 ms, default 500) and `bridge.source` (`rx` or default `tx`). |
| Sensors | Use `sensor list [start]`, `sensor get <key>` and `sensor set <key> <value>` for attached drivers. |
| GPS | Use `gps`, `gps on`, `gps off`, `gps fix`, `gps fix_stats` and `gps diag`. Use `gps once` for one fix or `gps once -s` to sync time as well. |
| GPS timing | Use `gps period <duration>` and `gps firstfix <duration>`. Use seconds or suffixes `s`, `m`, `h` or `d`. Setting the period enables GPS. Zero (default) means continuous. First fix defaults to 3600 seconds. Use 0 for unlimited or 1 to 86400 seconds. |
| Location | `gps setloc` saves the current coordinates for adverts. Check your location policy first. |
