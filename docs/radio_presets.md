# Radio settings and LoRa transmission

**Attach antennas before power.** Fresh installs listen with LoRa transmission
(TX) off. A saved grant can resume at boot, even offline. Keep used radios
isolated until permission is checked.

## Choose a profile

These defaults apply to all roles except KISS. Match the first four values
to your mesh. Check the antenna, power and duty cycle against local limits
before transmitting. The firmware's duty cycle setting alone cannot
establish compliance.

| Setting | Factory default | Accepted by the firmware |
| --- | --- | --- |
| Frequency | 910.525 MHz | 150 to 960 MHz |
| Bandwidth | 62.5 kHz | 62.5, 125, 250 or 500 kHz on either board |
| Spreading factor | 7 | 5 to 12 |
| Coding rate | 5 (4/5) | 5 to 8 |
| TX power | 22 dBm | M1 from −9 to 22 dBm, M7 text and KISS from −17 to 22 dBm. M7 companion binary commands accept −9 to 22 dBm. |

The M1 also accepts 7.8, 10.4, 15.6, 20.8, 31.25 and 41.7 kHz. Power is a
request in whole dBm. Actual output can be lower. The M7 observer never
transmits. [KISS modems](kiss_modem_protocol.md#radio-and-transmission)
require a host to set the profile and power.

For [Repeater Setup](https://config.meshcore.io/) imports, omit
`guest.password` and set it separately over USB. Recheck `get path.hash.mode`
after importing. The firmware accepts `62.5.0` for 62.5 kHz. Use
[USB commands](cli_commands.md#radio-and-routing) for precise values,
frequencies below 400 MHz, SF5, SF6 or power below 1 dBm.

## Airtime budget

Repeaters, room servers, sensors, companions and terminal chat accept
`set dutycycle <percent>` from 0.1 to 100. It saves and applies immediately.
The default refill rate is 50%. KISS hosts control airtime.

Use the USB console for every duty cycle change. Repeater Setup can display
a new percentage without sending it to the radio. For example, to set 10%,
run `set dutycycle 10`, then `get dutycycle`. Check again after restarting.

The budget starts full, allows bursts and holds one hour of refill. Each
packet waits until its estimated airtime fits the available budget. Changing
the duty cycle updates that wait. A packet too large for a full budget is
dropped. At 0.1%, the cap is 3.6 seconds, so a short ACK can still fit even
when a longer packet cannot. After sending, the radio waits for at least
100 ms of airtime credit before sending again.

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

1. Open **Console** in [MeshCore Flasher](https://flasher.meshcore.io/) for
   USB text commands. A serial terminal at 115200 baud also works. For USB
   companions, send the same commands in binary CLI frames.
2. Check `get radio`, `get tx` and `get lora.tx`. These show the configured
   profile, requested power and current TX permission. If TX is on, disable
   it before changing settings.
3. Use `set radio <MHz>,<kHz>,<SF>,<CR>` and `set tx <dBm>` as needed. Reboot
   after a text profile change. Power changes apply without a reboot except
   on terminal chat, which needs a power cycle for either change.
4. Check all five values, forwarding and advert timers. Enter `lora tx confirm`
   locally. Expect `OK - LoRa TX on` and check that `get lora.tx` returns
   `> on`. The driver must have applied the profile for confirmation to work.
   Confirmation sends no advert. Replies and forwarding can start immediately.

Only USB can authorize TX. Changing any of the five values revokes permission.
An identical save preserves it. A saved grant requires the same identity, role
and profile. When firmware recovers settings from a backup, TX stays off.
See [KISS permission replies](kiss_modem_protocol.md#radio-and-transmission).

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

Fresh companions, repeaters, room servers and sensors use two bytes per hop
for new floods, including flood adverts. All M1 terminal-originated floods
use two bytes per hop, including Public messages, ACKs, responses and returned
paths. Compatible updates keep saved choices. Check `get path.hash.mode` on a
server or through a companion client. Where supported, use
`set path.hash.mode 0` for one byte, `1` for two or `2` for three. Check again
after applying a preset or importing settings.

Longer prefixes reduce collisions but expose more of the public key. The
default server flood limit is 64 hops. Encoded paths hold at most 63 hops
at one byte per hop, 32 at two or 21 at three. Each extra byte per hop uses
frame space and adds airtime. Older peers without multibyte support can drop
these packets. Forwarders keep the incoming width. Stored direct paths,
[payload addresses](packet_format.md) and host-supplied KISS frames retain
their own encoding.

See [server settings and timers](cli_commands.md),
[companion controls](companion_cli.md) and [MQTT settings](mqtt_observer.md)
for role-specific defaults.

## What a reset removes

Erasing removes the saved identity. These builds have no supported identity
backup and restore command. A public key cannot restore the private identity.

- Server and sensor `erase` removes their identity and settings. M7 restarts
  automatically. Restart M1 after success. M1 companion contacts and channels
  can survive a server erase.
- M7 server and observer erase also clears saved MQTT slots, broker
  credentials and Wi-Fi fallback settings. Reporting requires local
  configuration after the reset.
- Companion factory reset removes contacts, channels, settings and identity.
  A reset is not a secure erase of residual flash data. A full M7 chip erase
  also removes firmware and needs a [merged image](installation.md#m7-recovery).
