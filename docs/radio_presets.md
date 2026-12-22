# Radio settings and LoRa transmission

**Attach antennas before power.** Fresh installs receive with LoRa transmission (TX) off. A saved grant can enable TX at boot, even offline. Isolate used radios until checked.

## Choose a profile

Match the first four values to your mesh. Set power for your hardware and antenna. Check local frequency, power and airtime limits separately. The defaults select no region.

| Setting | Fresh server, companion or terminal | Accepted by the firmware |
| --- | --- | --- |
| Frequency | 869.618 MHz | 150 to 960 MHz |
| Bandwidth | 62.5 kHz | 62.5, 125, 250 or 500 kHz on either board |
| Spreading factor | 8 | 5 to 12 |
| Coding rate | 5 (4/5) | 5 to 8 |
| TX power | 22 dBm | M1 from -9 to 22 dBm, M7 from -17 to 22 dBm |

The M1 also accepts 7.8, 10.4, 15.6, 20.8, 31.25 and 41.7 kHz. The companion binary power command accepts -9 to 22 dBm on both boards. These are requested settings. They do not measure RF output. Hardware and regional limits may be lower. KISS starts the radio with the build settings but its host profile reads zero until configured. [Set both fields before confirming](kiss_modem_protocol.md#radio-and-transmission).

Use only supported bandwidths in Repeater Setup. For frequencies below 400 MHz, SF5, SF6, power below 1 dBm or duty cycles above 50%, use the [USB commands](cli_commands.md#radio-and-routing).

The default airtime factor of 1 gives a 50% firmware duty cycle. Check `get dutycycle` after reboot on a [server](cli_commands.md#radio-and-routing) or through a [companion client](companion_cli.md).

- Repeater Setup converts percentages to airtime factors. The firmware rejects `set af` above 9. For server duty cycles below 10%, use `set dutycycle <percent>` over USB and verify the result.
- Companions limit the factor to 9 at startup, so values below 10% become 10% after restart. Leave TX off if the radio cannot meet your limits.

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

**If a save fails, isolate the radio. Previous permission may return on restart.**

1. For USB text, click **Console** on the [flasher](https://flasher.meshcore.io/) or use a terminal at 115200 baud with carriage return. Check `get radio`, `get tx` and `get lora.tx`.
2. If needed, enter `set radio <MHz>,<kHz>,<SF>,<CR>` and `set tx <dBm>` with your values. Each saves separately. Use `reboot` to apply a text profile change. Terminal chat needs a power cycle for profile or power changes. Binary companion commands request an immediate change. Check TX status after applying it.
3. Check all five values again. Enter `lora tx confirm` locally. Expect `OK - LoRa TX on` and verify `get lora.tx` returns `> on`. Confirmation sends nothing by itself. Replies and forwarding can start immediately.

Bluetooth, TCP and MQTT cannot authorize TX. Changing a profile value revokes permission. Identical saves preserve it. Restart restores a verified primary grant for the same role and profile only. M7 also checks the saved identity. A missing binding requires fresh local confirmation. Check server advert timers before confirming. Missing or invalid permission resets them to zero. See the [KISS permission replies](kiss_modem_protocol.md#radio-and-transmission).

## Stop transmitting

**A failed save can leave the old permission on disk.**

1. Enter `lora tx off`. New sends stop and the radio discards pending sends. A frame already on air can finish.
2. Check for `OK - LoRa TX off` and `> off` from `get lora.tx`. No restart is required. Repeating a successfully saved off command does not write again.

`TX off persisted (settings save failed)` means a separate off record was saved when the settings save failed. TX stays off after reboot, even if an older settings backup is used. After `Error: TX off locally, save failed. Check after reboot`, TX is off only for this session. A complete storage failure can leave the old grant on disk. Keep the radio isolated, fix storage, retry and verify `> off` after reboot.

## Path width

Fresh and reset companions, repeaters, rooms and sensors use two bytes per hop for new floods, including flood adverts. The M1 terminal uses two bytes for Public messages and messages to contacts without a saved route. Compatible updates keep saved choices. Check `get path.hash.mode` on a server or through a companion client. Where supported, use `set path.hash.mode 0` for one byte, `1` for two or `2` for three. Check again after applying a preset or importing settings.

Longer prefixes reduce collisions but expose more of the public key. With two bytes the path fits 32 hops, compared with 63 for one byte or 21 for three. Each extra byte per hop uses frame space and adds airtime. Older peers without multibyte support can drop these packets. Forwarders keep the incoming width. Stored direct paths, [payload addresses](packet_format.md) and host-supplied KISS frames retain their own encoding.

## More defaults

| Setting | Fresh value |
| --- | --- |
| Automatic adverts | Off at boot and on confirmation. Local and flood timers both zero. |
| Server and companion routing | Two-byte flood paths (mode 1), multiple ACKs off |
| Delays | RX 0, flood factor 0.5, direct factor 0.3 for repeaters and 0.2 for rooms, sensors and companions |
| Reception | CAD off, interference threshold 0, AGC reset interval 0. KISS uses 32 seconds. |
| RX gain preference | On for M1 repeaters, rooms and companions. Off on M7 and M1 sensor. The sensor driver starts boosted. |
| Repeater | Minimal loop detection and power saving off. Home region and default scope unset. |
| Flood limits | 64 hops overall on repeaters, rooms and sensors. Repeaters and rooms also limit unscoped floods to 64 and adverts to 8. |
| Server and sensor location | GPS off, coordinates 0, 0, advert source `prefs`. Use `set advert.loc none` to omit position. |
| Access | Admin, guest, read-only and Ethernet passwords unset, owner information empty |
| M1 names | `RAK4631 Repeater`, `RS232 Bridge`, `Test Room` (USB), `RAK4631 Room Server` (Ethernet), `RAK4631 Sensor` |
| M7 names | `ThinkNode M7 Repeater`, `ThinkNode M7 Room Server`, `ThinkNode M7 Observer` |

See [server commands and timers](cli_commands.md), [companion defaults](companion_cli.md) and [MQTT defaults](mqtt_observer.md).

## What a reset removes

**Back up the identity and data first.** A settings export alone cannot restore the private key.

- Server and sensor `erase` formats the primary filesystem. M7 restarts automatically. Restart M1 immediately after success. Separate M1 companion contacts and channels can survive. An interrupted M1 erase can finish on restart.
- M7 server and observer filesystem erasure leaves MQTT and fallback Wi-Fi settings in NVS. A new identity can report to saved brokers. [Disable reporting and clear fallback](mqtt_observer.md#stop-reporting) before erasing.
- A companion factory reset clears both M1 stores and invalidates old contact snapshots, or clears the M7 filesystem and NVS. M1 resets can leave old bytes in flash. A full M7 chip erase also removes the firmware and requires a [merged image](installation.md#m7-recovery).
