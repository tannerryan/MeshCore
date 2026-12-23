# Radio settings and LoRa transmission

**Attach antennas before power.** Fresh installs listen with LoRa transmission
(TX) off. A saved grant can resume at boot, even offline. Keep used radios
isolated until permission is checked.

## Choose a profile

Match the first four values to your mesh. Choose power for the board, antenna
and local limits. No region is selected automatically.

| Setting | Fresh server, companion or terminal | Accepted by the firmware |
| --- | --- | --- |
| Frequency | 869.618 MHz | 150 to 960 MHz |
| Bandwidth | 62.5 kHz | 62.5, 125, 250 or 500 kHz on either board |
| Spreading factor | 8 | 5 to 12 |
| Coding rate | 5 (4/5) | 5 to 8 |
| TX power | 22 dBm | M1 from -9 to 22 dBm, M7 from -17 to 22 dBm |

The M1 also accepts 7.8, 10.4, 15.6, 20.8, 31.25 and 41.7 kHz. These are
requested settings, not measured RF output. Hardware limits may be lower.
[KISS modems](kiss_modem_protocol.md#radio-and-transmission) need a profile
and power set by the host before confirmation.

For frequencies below 400 MHz, SF5, SF6, power below 1 dBm or duty cycles
above 50%, use the [USB commands](cli_commands.md#radio-and-routing) rather
than Repeater Setup.

The default airtime factor of 1 gives a 50% firmware duty cycle. For a server
duty cycle below 10%, use `set dutycycle <percent>` over USB. Companions limit
the factor to 9 at startup, so lower settings become 10% after restart. Leave
TX off if this cannot meet your limits.

## Enable transmission

| Role | Local USB control | Forwarding on a fresh installation |
| --- | --- | --- |
| Repeater, including accessory builds | USB text | On once TX is enabled |
| Room server or M1 sensor | USB text | Off |
| [M1 terminal chat](terminal_chat_cli.md) | USB text | On once TX is enabled |
| Bluetooth, Ethernet or Wi-Fi companion | Separate USB text console | Off |
| USB companion | [Binary CLI frames](companion_protocol.md#console-commands) | Off |
| KISS modem | [SetHardware frames](kiss_modem_protocol.md#radio-and-transmission) | Host controls sends |
| Dedicated M7 observer | USB text for settings and status | Always receive-only |

**If a permission save fails, keep the radio isolated.**

1. For USB text, click **Console** on the
   [flasher](https://flasher.meshcore.io/) or use a terminal at 115200 baud with
   carriage return. Check `get radio`, `get tx` and `get lora.tx`.
2. If needed, enter `set radio <MHz>,<kHz>,<SF>,<CR>` and `set tx <dBm>`.
   Restart to apply text profile changes. Terminal chat needs a power cycle.
   Check TX status again after any change.
3. Check all five values again. Enter `lora tx confirm` locally. Expect
   `OK - LoRa TX on` and verify `get lora.tx` returns `> on`. Confirmation sends
   nothing by itself. Replies and forwarding can start immediately.

Bluetooth, TCP and MQTT cannot authorize TX. Changing a profile value revokes
permission. An identical save preserves it. A saved grant resumes only for the
same identity, role and profile. Check scheduled adverts before confirming.
See the
[KISS permission replies](kiss_modem_protocol.md#radio-and-transmission).

## Stop transmitting

1. Enter `lora tx off`. New sends stop and the radio discards pending sends. A
   frame already on air can finish.
2. Check the reply and `get lora.tx`. Both `OK - LoRa TX off` and
   `TX off persisted (settings save failed)` mean Off was verified in storage,
   including for other roles with older grants. No restart is required.

`Error: TX off locally, save failed. Check after reboot` means TX is off only
for this session. An older grant may return after restart. Keep the radio
isolated, repair storage and repeat the command. After a storage fault, verify
`> off` following a restart.

## Path width

Fresh and reset companions, repeaters, rooms and sensors use two bytes per hop
for new floods, including flood adverts. The M1 terminal uses two bytes for
Public messages and messages to contacts without a saved route. Compatible
updates keep saved choices. Check `get path.hash.mode` on a server or through a
companion client. Where supported, use `set path.hash.mode 0` for one byte, `1`
for two or `2` for three. Check again after applying a preset or importing
settings.

Longer prefixes reduce collisions but expose more of the public key. With two
bytes the path fits 32 hops, compared with 63 for one byte or 21 for three. Each
extra byte per hop uses frame space and adds airtime. Older peers without
multibyte support can drop these packets. Forwarders keep the incoming width.
Stored direct paths, [payload addresses](packet_format.md) and host-supplied
KISS frames retain their own encoding.

## More defaults

| Setting | Fresh value |
| --- | --- |
| Automatic adverts | Repeaters: 240-minute local and 23-hour flood timers. Companions, rooms, sensors and the observer: off. |
| Server and companion routing | Two-byte flood paths (mode 1), multiple ACKs off |
| Delays | RX 0, flood factor 0.5, direct factor 0.3 for repeaters and 0.2 for rooms, sensors and companions |
| Reception | CAD off, interference threshold 0, AGC reset interval 0. KISS uses 32 seconds. |
| RX gain preference | On for M1 repeaters, rooms and companions. Off for M7 servers, observer and companions. M7 KISS starts on. M1 sensor preferences start off while its driver starts boosted. |
| Repeater | Minimal loop detection and power saving off. Home region and default scope unset. |
| Flood limits | 64 hops overall on repeaters, rooms and sensors. Repeaters and rooms also limit unscoped floods to 64 and adverts to 8. |
| Server and sensor location | GPS off, coordinates 0, 0, advert source `prefs`. Use `set advert.loc none` to omit position. |
| Access | Admin, guest, read-only and Ethernet passwords unset, owner information empty |
| M1 names | `RAK4631 Repeater`, `RS232 Bridge`, `Test Room` (USB), `RAK4631 Room Server` (Ethernet), `RAK4631 Sensor` |
| M7 names | `ThinkNode M7 Repeater`, `ThinkNode M7 Room Server`, `ThinkNode M7 Observer` |

See [server commands and timers](cli_commands.md),
[companion defaults](companion_cli.md) and [MQTT defaults](mqtt_observer.md).
No advert is sent immediately at boot or TX confirmation. Repeater timers
start after local TX authorization.

## What a reset removes

**Back up your identity before erasing or resetting your device.**

- Server and sensor `erase` removes their identity and settings. M7 restarts
  automatically. Restart M1 after success. M1 companion contacts and channels
  can survive a server erase.
- M7 server and observer erase leaves MQTT and fallback Wi-Fi settings. A new
  identity can still report to a saved broker.
  [Stop one broker](mqtt_observer.md#stop-one-broker)
  before erasing if that is not intended.
- Companion factory reset removes contacts, channels, settings and identity.
  A reset is not a secure erase of residual flash data. A full M7 chip erase
  also removes firmware and needs a [merged image](installation.md#m7-recovery).
