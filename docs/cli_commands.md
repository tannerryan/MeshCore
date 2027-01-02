# Repeater, room server and sensor commands

Use the [flasher's **Console**](installation.md#connect-after-flashing).
Repeaters and room servers also support **Console** in
[Repeater Setup](https://config.meshcore.io/). Enter one command per line,
up to 175 bytes on repeater USB and 159 on other USB consoles.
Replace placeholders in angle brackets except the literal `<null>`.

Use console commands for the [duty cycle](radio_presets.md#airtime-budget)
and the room's `allow.read.only` setting.

Settings save and apply without restarting unless stated otherwise. A save
error can leave a change active only in RAM. See [MQTT](mqtt_observer.md),
[companions](companion_cli.md) and [terminal chat](terminal_chat_cli.md)
for their controls.

## Identity and access

Repeaters support [identity backup and restore](installation.md#identity-backup)
over local USB. Each operation requires the current administrator password.

Check `get role`, `get public.key` and `get name`. After power loss, check
`clock`. Use `time <epoch-seconds>` to advance it to a later Unix timestamp
before remote administration.

All passwords start unset. Set distinct values of up to 15 bytes over USB.
An unset password disables that login. Changing a password or turning off
`allow.read.only` leaves saved grants and active sessions in place.
When changing administrators, [review the ACL](../SECURITY.md#protect-access).

| Command | Purpose |
| --- | --- |
| `set name <name>` | Save up to 31 UTF-8 bytes. An advert carries up to 23 name bytes when it includes coordinates. |
| `get owner.info`, `set owner.info <text>` | Owner information starts empty. The device saves the first 119 bytes. Repeaters include it in owner replies. A vertical bar inserts a line break. |
| `get lat`, `get lon`, `set lat <degrees>`, `set lon <degrees>` | Set coordinates for `prefs` in decimal degrees. Use −90 to 90 for latitude and −180 to 180 for longitude. Both start at zero. |
| `get advert.loc`, `set advert.loc <policy>` | Use `none` (default) to omit position, `prefs` for saved coordinates or `share` for sensor coordinates. With `share`, the device can send stale coordinates or 0°, 0° without a fix. |
| `password <new>`, `password <new> <current>` | On a repeater use USB to enroll once, then include the current password for changes. Other server roles use the one-value form. |
| `get guest.password`, `set guest.password <value>` | Check or set guest access. A room guest password permits posting. Omit the value to clear. |
| `get ro.password`, `set ro.password <value>` | Check or set repeater or sensor read-only access. Omit the value to clear. |
| `get allow.read.only`, `set allow.read.only on`, `set allow.read.only off` | Allow reading without a valid room password. This starts off. |
| `get acl`, `setperm <public-key> <permission>` | List access over USB or set access for a full key. Use 0 to remove, 1 for read-only, 2 for read-write or 3 for admin. |
| `room.post <text>` | Post as the room server with TX on. |

The factory name uses up to 22 bytes of the label, a hyphen and eight
public-key hex digits. The M1 labels are `RAK4631 Repeater`, `RS232 Bridge`,
`Test Room`, `RAK4631 Room Server` for Ethernet, and `RAK4631 Sensor`.
The M7 labels are `ThinkNode M7 Repeater`, `ThinkNode M7 Room Serv` and
`ThinkNode M7 Observer`. Names cannot contain square brackets,
backslashes, colons, commas, question marks or asterisks.

The access list starts empty and holds 32 entries. Rooms save only
administrator grants. Repeaters and sensors save explicit non-guest grants.
Shared guest and read-only sessions on those roles are temporary and cannot
evict saved entries. Login changes and sensor administrator return paths
save five seconds after the first change. `setperm` saves immediately.
Failed saves keep changes in RAM and retry at five-second intervals.
Reboot and shutdown commands save pending changes first and cancel the
request if saving fails.

Use the full 64-digit hex key. Removal also accepts an even-length prefix
and deletes the first match. On a sensor, add 64 to a nonzero role for
low-priority alerts, 128 for critical alerts or 192 for both. New sensor
administrators who log in by password receive both by default.

Radio access-list replies show up to 22 entries. A longer return path can
reduce that number. Rooms report only administrators over radio. Use
`get acl` over USB for the full list of non-guest entries.

Rooms accept 1 to 151 bytes of complete UTF-8 text per radio post. Longer,
empty or malformed posts receive no ACK. Use this limit even if a client
allows longer messages. With `room.post`, the text limit is 149 bytes over USB
and 141 bytes over M1 Ethernet. When the 32-post queue fills, a new post
replaces the oldest. The queue clears on restart.

Posts become eligible to sync after six seconds. When transmission completes,
the room starts the ACK timer. It waits for up to 12 seconds for a flood ACK
or four seconds plus two seconds per link for a direct ACK, including the
final link. After three missed ACKs, pushes pause until the client resumes
contact. After four missed direct ACKs on a relayed path, the last retry
in a batch can request a return path by flood. This uses the room's default
scope and respects its flood limits and region permissions. If a relay
suppresses every repeated ACK, recovery depends on flood coverage. See
[companion delivery](companion_protocol.md#receive-messages) for host handoff.

## Radio and routing

Check [radio limits and TX permission](radio_presets.md). Use `get <field>`
to read a setting and `set <field> <value>` to change it. The table covers
repeaters and room servers on either board and the M1 sensor. See
[observer controls](mqtt_observer.md) for the receive-only role.

| Field | Accepted value and units | Factory default | Targets |
| --- | --- | --- | --- |
| `radio`, `freq` | Use `<MHz>,<kHz>,<SF>,<CR>` or MHz alone for local `freq`. Reboot to apply. | [Factory profile][profile]. | All three roles |
| `tx` | Set the [requested power][profile]. Check the [application reply][tx]. | [Factory power][profile]. | All three roles |
| `dutycycle` | Set the [airtime budget refill rate][airtime]. | See [airtime budget][airtime]. | All three roles |
| `repeat` | Relay packets with `on` or stop with `off`. Rooms only accept `off`. Forwarding requires TX permission. | On for repeaters, off for rooms and sensors. | All three roles |
| `radio.rxgain` | Turn boosted receive gain `on` or `off`. | On | All three roles |
| `cad` | Check for LoRa activity before TX with `on` or skip the check with `off`. | Off | All three roles |
| `int.thresh` | Treat the channel as busy above 1 to 255 dB over the noise floor. Zero disables this check. | 0 dB | All three roles |
| `agc.reset.interval` | Reset automatic gain control every 0 to 1020 seconds, rounded down to a multiple of four. Zero disables resets. | 4 seconds on M1, off on M7. | All three roles |
| `txdelay` | Scale the random flood retransmission delay by 0 to 2. | 0.5 | All three roles |
| `direct.txdelay` | Scale the random direct retransmission delay by 0 to 2. | 0.3 for repeaters, 0.2 for rooms and sensors. | All three roles |
| `rxdelay` | Set the signal-based receive delay base from 0 to 20. Zero disables the delay. | 0 | All three roles |
| `multi.acks` | Send an extra acknowledgment with 1 or disable it with 0. | 0 | Repeater and room |
| `path.hash.mode` | Set the [path width][width] for originated floods. | See [path width][width]. | All three roles |
| `loop.detect` | Choose `off`, `minimal`, `moderate` or `strict` to control loop detection. | `minimal` | Repeater |
| `flood.max` | Limit all forwarded floods to 0 to 64 hops. | 64 hops | All three roles |
| `flood.max.unscoped` | Limit unscoped floods, including scope code zero, to 0 to 64 hops. | 64 hops | Repeater and room |
| `flood.max.advert` | Limit flooded adverts to 0 to 64 hops. | 8 hops | Repeater and room |

[profile]: radio_presets.md#choose-a-profile
[tx]: radio_presets.md#enable-transmission
[airtime]: radio_presets.md#airtime-budget
[width]: radio_presets.md#path-width

CAD and interference settings reach the driver on the next two-second
maintenance cycle. A new nonzero AGC interval may wait for the current
interval to end.

A flood stops at the first applicable limit. Zero blocks forwarding for
that class. Repeaters also check how often their own key prefix appears in
the path. For one-, two- and three-byte paths, `minimal` stops at 4, 2 and 1
matches respectively. `moderate` stops at 2, 1 and 1. `strict` stops at the
first match at any width. `off` skips this check.

Forwarding preferences may survive a role change. Check `get repeat` and
use `set repeat off` to disable forwarding. Check `get lora.tx` before
[authorizing transmission over USB](radio_presets.md#enable-transmission).

`tempradio <MHz>,<kHz>,<SF>,<CR>,<minutes>` applies a temporary profile
after two seconds for 1 to 35791 minutes. It leaves the saved profile
unchanged. A different profile revokes TX permission. Wait for the saved
profile to return before confirming again.

## Adverts and discovery

With TX on, `advert.zerohop` queues a local advert and `advert` queues a flood.
A queued reply confirms scheduling only. Boot and TX confirmation start
timers without sending an advert. The observer never advertises.

| Field | Accepted value and units | Factory default | Targets |
| --- | --- | --- | --- |
| `advert.interval` | Set the local interval to an even number of minutes from 60 to 240, or 0 to disable. | 240 minutes on repeaters, off otherwise. | All three roles |
| `flood.advert.interval` | Set the flood interval to 3 to 168 hours, or 0 to disable. | 23 hours on repeaters and room servers, off on sensors. | All three roles |

Use `get <field>` and `set <field> <value>`. Changing an interval restarts its
timer. Repeater timers run independently. On rooms and sensors a scheduled
flood also restarts the local timer. A missing interval uses the role default.
An invalid saved interval disables that timer. Check both intervals after
a role change or recovery from backup, which can disable both timers.

M1 sensors sample every 60 seconds. Battery history holds 288 five-minute
samples in RAM. Battery alerts require eligible contacts and TX permission.
Low triggers below 3.6 V with one send attempt per contact. Critical triggers
below 3.4 V with up to four attempts per contact. Queue admission counts as
an attempt. A completed send opens an eight-second ACK window. Removing the
alert permission cancels queued alerts and retries for that recipient. A
frame already on air can finish. The alert rearms when a sample reaches its
threshold. The alert queue holds four entries.

On an M1 repeater with GPS on, read-only users can request coordinates
even with `advert.loc none`. [Telemetry subscriptions](payloads.md#telemetry-subscriptions)
can also include GPS when another reading triggers an update. Coordinates
can be stale or unset while the receiver searches for a fix.

Repeaters cache up to 50 directly heard repeater neighbors. The list starts
empty and replaces the oldest entry when full. The `neighbors` command shows
the newest entries that fit in one reply. Use radio request type `0x06` to
read additional pages and `neighbor.remove <public-key-prefix>` to remove
all matches. `discover.neighbors` requests radio replies.
[Passive MQTT snapshots](mqtt_observer.md#passive-neighbors) use received
adverts only.

## Flood regions

Repeaters, rooms and sensors store up to 32 named regions plus the wildcard
`*`. The wildcard allows unscoped floods by default. Home starts at `*` with
no default scope. Use up to 30 bytes per name. Public scopes match with or
without the leading `#`. Use full names to avoid ambiguous prefix matches.

Repeaters forward floods only in allowed regions. Rooms and sensors use
the map to choose reply scopes but do not apply this forwarding filter.

1. Inspect `region`, `region get <name>`, `region list allowed` or
   `region list denied`. Long lists can be truncated.
2. Add or move a region with `region put <name> [parent]`. This allows flooding
   even for a previously denied entry. Use `region denyf <name>` to block it or
   `region allowf <name>` to allow it.
3. Inspect the result before `region save`. An error can leave earlier changes
   in memory.

| Command | Use |
| --- | --- |
| `region home [name]` | Read or set the home region. |
| `region default [name]` | Read or set the default scope. |
| `region remove <name>` | Remove a region after moving or removing its children. |
| `region load` | Replace the map with indented lines. |
| `region def <tokens>` | Create nested regions with flooding allowed. |

Setting a default allows flooding there. To clear it, type
`region default <null>` literally, including the angle brackets. Either
operation saves the entire pending map immediately.

In `region def`, each space-separated name becomes the parent for the next,
starting at `*`. Append a vertical bar or comma and another name to change
the parent after insertion.

For `region load`, use **Console** to preserve indentation and finish on the
same connection. Start named regions with one space and add a space per
level, up to seven. New entries deny flooding unless followed by ` F`.
Existing entries retain their flags unless explicitly enabled. End with a
blank line to replace the map in RAM.
An invalid line discards the entire import. This includes lines that exceed
the USB console buffer.

An optional unindented `*` can appear on the first line. Append `^` to a
name to select home. Omitted names disappear. If you omit the home region,
home returns to `*` unless you select another. Omitting the default region
clears the default scope. Check the map before `region save`.

## Diagnostics and recovery

- Use `board` and `ver` to identify the device. In the USB `ver` reply,
  read the firmware identifier after `tannerryan/MeshCore`.
- Use `stats-core`, `stats-radio` and `stats-packets` over USB. Compare
  `flood_rx` and `flood_tx` during traffic. Record counters before using
  `clear stats` on a repeater, room server or observer. Airtime totals and
  sensor counters persist until restart.
- Use `get radio.health` over local USB on text-console roles, including
  companions and terminal chat. `rx` counts complete CRC-checked RF reads, and
  `age_s` is seconds since the last such read or `never`. `rec` counts
  successful radio recovery events. `last` is `startup`, `rx-start`, `header` or
  `none`. `fail` counts failed startup and receive-arm attempts. Scheduled AGC
  maintenance is not counted. These RAM values reset on reboot. `clear stats`
  also resets them where available. A quiet channel does not trigger recovery.
- Repeater and room logging starts off. Use `log start`, `log stop` and
  `log` to capture and read packet logs over USB. Save needed records before
  `log erase`. Logging stops when the next record would exceed 4 KiB on M1
  or 64 KiB on M7, when space is reserved for other files or when a write
  fails. Check the USB console for errors. The file survives a reboot and
  logging starts off again.
- Check `power` or [M1 power diagnostics](nrf52_power_management.md). Repeater
  power saving starts off. Use `powersaving`, `powersaving on` or
  `powersaving off`. The M1 sleeps when idle. The M7 can sleep after two
  minutes of uptime. It wakes on radio activity or by the next scheduled
  task and sleeps at most 30 seconds at a time. Buffered USB input, active
  MQTT work and pending startup retries keep the M7 awake.
- A remote administrator can use `clock sync` to advance the clock to one
  second past a later sender timestamp. If the clock is ahead, `clkreboot`
  resets time and restarts. Set the correct time again.
- A valid supported RTC can restore mesh time after a power loss without a
  network connection. The device falls back to its local clock when RTC time
  is invalid. Automatic GPS and contact clock recovery only advance time.
  MQTT time synchronization does not set the mesh clock.
- Use `reboot` to restart or `poweroff` or `shutdown` to request shutdown. On
  M1, `start ota` over USB opens a two-minute BLE DFU connection window.
- The USB command `erase` removes the role's identity and settings. Check
  [what survives](radio_presets.md#what-a-reset-removes). M7 restarts
  automatically. Restart M1 after success.

## Atlavox M1 Ethernet console

The RAK13800 repeater and room server console starts off after installation or
reset. **Use only on a trusted isolated network.** Credentials and commands
travel in plaintext.

1. Over USB, set a separate password of up to 15 bytes with
   `set eth.password <value>` (default unset). Enter `set eth.console on`,
   verify `get eth.console` and read the address with `eth.status`.
2. Connect to TCP port 23. Send `auth <password>` within 15 seconds as the first
   line. Wait for `OK`.
3. Over USB, enter `set eth.console off` to close the session and listener.
   Changing the password also ends the session. Use `set eth.password`
   without a value to clear it.

The M1 saves one opt-in for the role that enabled the console. Switching
roles leaves the listener off. Switching back can restore it. Enabling it
in another role replaces the opt-in. Turning it off clears it for both roles.

If saving fails, the listener stays off until restart. Recheck
`get eth.console` after restarting. If the console reports that its task
is unavailable, reboot to retry.

The console uses DHCP and accepts one client. After loss of link or a
failed lease, it retries after 30 seconds. Command and reply queues each
hold two entries. A full command queue returns `Busy`. The room server
console accepts up to 151 bytes per command and the repeater accepts 159.

## M1 accessories

### RS-232 bridge

Serial1 and Serial2 select the corresponding UART. Check `get bridge.type`.
Use `get <field>` and `set <field> <value>`. Changes save and apply immediately.

| Field | Accepted value and effect | Factory default |
| --- | --- | --- |
| `bridge.enabled` | Start or stop the bridge with `on` or `off`. | `on` |
| `bridge.baud` | Set the UART rate to 9600, 14400, 19200, 28800, 31250, 38400, 56000, 57600, 76800 or 115200 baud. Changing it restarts an enabled bridge. | 115200 baud |
| `bridge.delay` | Wait 0 to 10000 ms before processing packets received from the bridge. | 500 ms |
| `bridge.source` | Send transmitted packets to the UART with `tx` or `logTx`, or received packets with `rx` or `logRx`. | `tx` |

### Sensors and GPS

M1 supports AHTx0, BME280, BMP280, SHTC3, SHT4x, LPS22HB, INA3221, INA219,
INA226, INA260, MLX90614, VL53L0X, BMP085, RAK12035 and BME680 with BSEC.
Detection is automatic.

RS-232 builds exclude GPS. The GPS-power repeater can switch the shared
slot rail for serial GPS. Use the standard repeater if other modules need
continuous power.

With a GPS provider, use `gps`, `gps fix`, `gps fix_stats` and `gps diag`
for status. `gps fix` shows the age of a saved position. M1 companion
clients also support GPS status, power, period
and first-fix commands. Settings save and apply without a restart. Use
whole seconds. Only `gps period` and `gps firstfix` also accept an `s`, `m`,
`h` or `d` suffix.

| Command | Accepted value and effect | Factory default |
| --- | --- | --- |
| `gps on`, `gps off` | Start or stop acquisition. | Off |
| `gps period <duration>` | Enable GPS and wait 0 to 4294967295 seconds between searches. Zero selects continuous operation. | 0 seconds |
| `gps firstfix <duration>` | Set the periodic search limit to 0–86400 seconds when no valid fix is stored. Zero allows an unlimited wait for a position. | 300 seconds |
| `sensor set gps_interval <seconds>` | Copy coordinates every 0 to 86400 seconds. Zero uses one second. | 0 seconds |
| `gps setloc` | Save the current sensor coordinates for `advert.loc prefs`. Check the fix first. | 0°, 0° |

Read back `gps period` and `gps firstfix` without a value. Use
`sensor list [start]`, `sensor get gps` and `sensor get gps_interval` for
custom settings. [Companions](companion_cli.md#radio-and-gps) use binary
custom variables for the update interval.

Each periodic search that starts without a valid fix in memory uses
`gps firstfix`, including retries after a timeout. Searches that start
with a valid fix use 300 seconds. Continuous mode has no search timeout.
On a serial receiver, `gps once` starts a search of up to 300 seconds if
GPS is off or brings the next periodic search forward if GPS is already on.
Use `gps once -s` to request clock sync too. The I²C RAK12500 supports continuous and periodic
fixes. Use `gps sync` to request a clock update from either provider.
