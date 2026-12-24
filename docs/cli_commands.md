# Repeater, room server and sensor commands

Use the [flasher's **Console**](installation.md#connect-after-flashing) or
**Console** in [Repeater Setup](https://config.meshcore.io/) for repeaters and
rooms. Enter one command per line.

Settings save on change. A save error can leave a change active in RAM until
restart. See [MQTT](mqtt_observer.md),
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
access-list grant survives a password change and can still log in after a
compatible update. Over local USB, run `get acl`, remove an unwanted grant
with `setperm <full-public-key> 0` and run `get acl` again. Check that the
removal was saved before relying on it after restart.

| Command | Purpose |
| --- | --- |
| `set name <name>` | Save up to 31 UTF-8 bytes. An advert carries up to 23 name bytes when it includes coordinates. |
| `get owner.info`, `set owner.info <text>` | Owner information, initially empty. Stores the first 119 bytes. Repeaters include it in owner replies. A vertical bar inserts a line break. |
| `set lat <degrees>`, `set lon <degrees>` | Both default to 0 degrees. Use latitude within ±90 and longitude within ±180. |
| `get advert.loc`, `set advert.loc <policy>` | Use `none` (default, omit position), `prefs` (saved coordinates) or `share` (GPS). |
| `password <value>` | Set the remote administrator password. |
| `get guest.password`, `set guest.password <value>` | Check status or set guest access. Room guests can post. Omit the value to clear. |
| `get ro.password`, `set ro.password <value>` | Check or set repeater or sensor read-only access. Omit the value to clear. |
| `get allow.read.only`, `set allow.read.only on`, `set allow.read.only off` | Control room reading without a valid password. Initially off. |
| `get acl`, `setperm <public-key> <permission>` | List access over USB or set access for a full key. Use 0 to remove, 1 for read-only, 2 for read-write or 3 for admin. |
| `room.post <text>` | Post as the room server with TX on. It holds 32 recent posts in RAM. |

The factory name appends a hyphen and eight public-key hex digits to the
target label. The M1 labels are `RAK4631 Repeater`, `RS232 Bridge`,
`Test Room`, `RAK4631 Room Server` for Ethernet, and `RAK4631 Sensor`.
M7 labels are `ThinkNode M7 Repeater`, `ThinkNode M7 Room Server` and
`ThinkNode M7 Observer`. The name command rejects brackets, backslashes,
colons, commas, question marks and asterisks. Adverts use the name bytes
that fit after the selected data fields.

There are 32 access-list slots. Room servers save administrator grants only.
On repeaters and sensors, shared guest and read-only sessions are transient
and cannot evict saved entries. Explicit non-guest grants are saved. Changes
are saved immediately or retried after five seconds on failure. On the
sensor, add 64 to a nonzero role to receive low-priority alerts or 128 for
critical alerts.
Both flags can be set together. Use a whole public key to grant access.
A unique even-length key prefix is also accepted to remove access.

Room posts are limited to 151 text bytes and the oldest post is overwritten
when the queue fills. Posts become eligible for synchronization after six
seconds. A room waits 12 seconds for a flood ACK, or four seconds plus two
seconds for each hop and the final link for a direct ACK. After three missed
ACKs, pushes to that client pause until it resumes contact. The post queue
clears on restart.

## Radio and routing

Read the [defaults, limits and save warnings](radio_presets.md) first. The
dedicated observer stays receive-only and rejects changes to transmit and
forwarding policy. Use `get <field>` to inspect a setting or
`set <field> <value>` to change it on a role that supports it.

The table applies to repeaters, room servers and sensors unless the target
column narrows it. Changes save immediately. A radio profile or frequency
change needs a reboot to reach the driver. Other settings apply without a
reboot, subject to the maintenance timing noted below.

| Field | Accepted value and units | Fresh default | Targets |
| --- | --- | --- | --- |
| `radio`, `freq` | `<MHz>,<kHz>,<SF>,<CR>` or MHz alone for local `freq`. Frequency 150 to 960 MHz, bandwidth 62.5, 125, 250 or 500 kHz, SF 5 to 12, CR 5 to 8. M1 also accepts 7.8, 10.4, 15.6, 20.8, 31.25 and 41.7 kHz. Reboot to apply. | 910.525 MHz, 62.5 kHz, SF7, CR5 | All three roles |
| `tx` | Requested power: M1 −9 to 22 dBm, M7 −17 to 22 dBm. Check TX status after a change. | 22 dBm | All three roles |
| `dutycycle` | 0.1 to 100% long-term budget refill. | 50% | All three roles |
| `repeat` | Forwarding `on` or `off`. TX permission is also required. | Repeater: on. Room and sensor: off. | All three roles |
| `radio.rxgain` | Boosted gain `on` or `off` where the radio supports it. | On | All three roles on M1 and M7 |
| `cad` | Channel activity detection `on` or `off`. Driver update occurs on the next two-second maintenance tick. | Off | All three roles |
| `int.thresh` | Interference threshold 0 to 255 dB. Zero disables it. Driver update occurs on the next maintenance tick. | 0 dB | All three roles |
| `agc.reset.interval` | 0 to 1020 seconds. Values round down to a multiple of four. Zero disables resets. | M1: 4 seconds. M7: 0. | All three roles |
| `txdelay` | Flood delay factor 0 to 2, dimensionless. | 0.5 | All three roles |
| `direct.txdelay` | Direct delay factor 0 to 2, dimensionless. | Repeater: 0.3. Room and sensor: 0.2. | All three roles |
| `rxdelay` | RX delay base 0 to 20, dimensionless. | 0 | All three roles |
| `multi.acks` | Multiple acknowledgments, 0 or 1. | 0 | Repeater and room |
| `path.hash.mode` | 0, 1 or 2 for one, two or three bytes per hop. | 1 | All three roles |
| `loop.detect` | `off`, `minimal`, `moderate` or `strict`. | `minimal` | Repeater |
| `flood.max` | 0 to 64 hops. | 64 hops | All three roles |
| `flood.max.unscoped` | 0 to 64 hops. | 64 hops | Repeater and room |
| `flood.max.advert` | 0 to 64 hops. | 8 hops | Repeater and room |

Check `get lora.tx`. Only USB can run `lora tx confirm` or `lora tx off`. A
different profile with `tempradio <MHz>,<kHz>,<SF>,<CR>,<minutes>` revokes
permission. Wait for the saved profile to return after 1 to 35791 minutes before
confirming. The temporary profile is scheduled two seconds after the command.

## Adverts and discovery

1. Check `get lora.tx`. After confirmation, `advert.zerohop` requests a local
   advert and `advert` requests a flood. Neither boot nor confirmation sends an
   advert.
2. Check `get advert.interval` and `get flood.advert.interval`. Fresh repeaters
   use 240 minutes and 23 hours. Rooms and sensors start at zero. Zero
   disables a timer. The dedicated observer cannot advertise.
3. For periodic adverts use `set advert.interval <minutes>` (0 or even
   minutes from 60 to 240) or `set flood.advert.interval <hours>` (0 or 3 to
   168). Changes save and update timers immediately. Timers also restart
   after reboot or TX reactivation.

M1 sensors sample every 60 seconds. Battery history holds 288 five-minute
samples in RAM. Battery alerts require eligible contacts and TX permission.
Low triggers below 3.6 V with one send attempt per contact. Critical triggers
below 3.4 V with up to four attempts per contact. An attempt waits up to eight
seconds for an ACK. The alert queue holds four entries. A sensor or repeater
client can subscribe to scoped telemetry with mesh request type `0x08` and
unsubscribe with `0x09`. The timeout is in seconds. Repeaters clamp it to
one hour. Sensors accept the 16-bit timeout supplied by the client.
Subscriptions are held in RAM.

On repeaters, use `neighbors` to list up to 50 directly heard repeater
neighbors, newest first. The list starts empty and replaces the oldest entry
when full. Use `neighbor.remove <public-key-prefix>` to delete one.
`discover.neighbors` requests radio replies.
[Passive MQTT snapshots](mqtt_observer.md#passive-neighbors) use received
adverts only.

## Advanced: flood regions

Repeaters, rooms and sensors store up to 32 named regions, plus the wildcard
`*`. The wildcard allows unscoped floods by default. Home starts at `*` and
no default scope is selected. Names can use up to 30 bytes. Use `#name` for
a public named scope. A scoped flood needs a matching allowed region.

1. Inspect `region`, `region get <name>`, `region list allowed` or
   `region list denied`.
2. Add or move a region with `region put <name> [parent]`. This allows flooding
   even for a previously denied entry. Use `region denyf <name>` to block it or
   `region allowf <name>` to allow it.
3. Inspect the result before `region save`. An error can leave earlier changes
   in memory.

| Command | Use |
| --- | --- |
| `region home [name]`, `region default [name]` | Read or set the home region and default scope. Setting a default allows flooding there and saves the map immediately. Use `region default <null>` to clear the default scope. |
| `region remove <name>` | Remove a region after moving or removing its children. |
| `region load` | Replace the map with indented lines. |
| `region def <tokens>` | Create nested regions with flooding allowed. |

Use the flasher's **Console** to preserve leading spaces during `region load`.
A blank line applies a valid import in RAM and removes omitted regions.
Run `region save` to keep the result after restart. Start with one space and
add one per level, up to seven. Append ` F` to allow flooding on a new entry.
Existing names retain their flags.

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
  `log erase`. The log file shares flash space with settings and has no
  firmware size limit or rotation. The on/off choice clears at reboot.
- Check `power` or [M1 power diagnostics](nrf52_power_management.md). Repeater
  power saving starts off. Use `powersaving`, `powersaving on` or
  `powersaving off`. The setting saves immediately. M1 sleeps when idle.
  M7 begins checking after two minutes and can wake on radio activity or
  after 30 seconds. Running MQTT workers keep the M7 awake.
- Use `clock sync` from a remote admin to advance time to the sender's
  timestamp. If the clock is ahead, `clkreboot` resets time and restarts. Set
  the correct time again.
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
3. Over USB, enter `set eth.console off` to close the session and listener. The
   choice survives reboot. Changing the password also closes the session. Use
   `set eth.password` without a value to clear it.

The console uses DHCP and accepts one client. After loss of link or a
failed lease, it retries after 30 seconds. Command and reply queues each
hold two entries. A full command queue returns `Busy`. The room server
console accepts up to 151 bytes per command and the repeater accepts 159.

## M1 accessories

GPS starts off and requires a GPS provider. The RS-232 builds exclude GPS.
The GPS-power repeater can switch the shared slot rail for a serial GPS.
Standard M1 builds use the detected I²C or serial receiver with the power
controls available for that target.

- **RS-232:** Check `get bridge.type` and `get bridge.enabled`. The bridge
  starts enabled. Use `set bridge.enabled on` or `off`. `bridge.baud` defaults
  to 115200 (range 9600 to 115200), `bridge.delay` to 500 ms (range 0 to
  10000), and `bridge.source` to `tx`. Source also accepts `rx`, `logTx` and
  `logRx`. Changes save and apply without a reboot. The Serial1 and Serial2
  targets select the matching hardware UART.
- **Sensors:** Use `sensor list [start]` and `sensor get gps` to inspect
  GPS status when detected. The GPS coordinate interval is set as shown below.
  Environmental sensors are detected automatically and expose measurements
  through telemetry. The M1 builds include AHTx0, BME280, BMP280, SHTC3,
  SHT4x, LPS22HB, INA3221, INA219, INA226, INA260, MLX90614, VL53L0X,
  BMP085, RAK12035 and BME680 with BSEC. Availability depends on the attached
  hardware. See the
  [M1 build configuration](../variants/rak4631/platformio.ini).
- **GPS:** Use `gps on`, `gps off`, `gps fix`, `gps fix_stats`, `gps diag` or
  `gps once`. Use `gps` for acquisition status. `gps once -s` also requests
  clock sync, and `gps sync` requests it using the provider. `gps period
  <duration>` enables periodic fixes and saves a period from 0 to
  4,294,967,295 seconds. The fresh period is zero, meaning continuous when
  GPS is enabled. `gps firstfix <duration>` sets the first periodic search
  timeout from 0 (unlimited) to 86400 seconds, initially 300 seconds.
  Later periodic searches and serial one-shot requests use a 300-second
  acquisition window. The I²C RAK12500 supports periodic searches.
  Durations accept `s`, `m`, `h` or `d` suffixes.
  `sensor set gps_interval <seconds>` saves how often to copy the current
  coordinates (0 to 86400, with 0 using one second). Its fresh value is 0.
  The saved interval applies at startup.
- **Location:** `gps setloc` saves the current coordinates for adverts. Check
  the location policy first.
