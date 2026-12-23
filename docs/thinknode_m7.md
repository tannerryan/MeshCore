# Set up a ThinkNode M7 repeater

Build `ThinkNode_M7_repeater` using the
[local build instructions](../CONTRIBUTING.md#prepare-the-build-tools). For a
clean install, choose
`out/ThinkNode_M7_repeater/ThinkNode_M7_repeater-<tag>-<sha8>-merged.bin`.
For a [compatible update](installation.md#m7-application-update), use the
application `.bin` without `-merged`.
For a used or unknown device, choose the [installation path](installation.md)
before flashing. Keep its radio isolated until saved TX permission is checked.

## Flash the repeater

1. Attach a matching antenna to **LoRa** and the wireless antenna to
   **WLAN/BT** before power. Connect a data cable to **USB-5V (Console)**.
2. Open [MeshCore Flasher](https://flasher.meshcore.io/) in desktop Chrome or
   Edge and choose **Custom Firmware**.
3. For a clean install, select the merged file. Recheck **Erase device** is on
   after selecting it. **Erasing removes identity, settings and credentials.**
   Back up your identity before erasing or resetting your device.
4. Click **Flash!**, choose the M7 port and wait for **Flashing complete!**.
   Click **Close**, then open **Console** on the application port.

Use the general setup below or the optional Austin example after flashing.

## Configure over USB

Enter one command per line in the flasher's **Console**. A fresh repeater has
LoRa TX off, forwarding on, a 50% firmware duty cycle, local adverts every
240 minutes and flood adverts every 23 hours after TX authorization.
Check the role, identity and permission first.

```text
get role
get public.key
get lora.tx
```

Expect `repeater` and `> off` on a fresh install. On a used device that reads
`> on`, enter `lora tx off` before changing settings. If storage cannot save
that choice, keep the radio isolated. Choose a profile and power for your mesh
and local limits. Replace the values below, then restart.

```text
set name <public-name>
password <admin-password>
set radio <MHz>,<kHz>,<SF>,<CR>
set tx <dBm>
reboot
```

Reconnect to **Console** and check the applied profile, power, path width and
permission. A profile change revokes the old TX grant. Keep any path width
already chosen for a compatible update.

```text
get role
get radio
get tx
get path.hash.mode
get lora.tx
get advert.interval
get flood.advert.interval
clock
```

After checking the antenna, profile and [local limits](radio_presets.md),
confirm TX locally. Confirmation sends no advert. Send one only if you want
the repeater to announce itself.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` and `> on`. Then announce the repeater once if wanted
and check forwarding during real mesh traffic.

```text
advert
stats-packets
```

Set mesh time with `time <epoch-seconds>` or a companion's **Sync Clock** before
remote administration.

## Optional Austin Mesh example

This optional alternative starts after flashing and uses the
[Austin Mesh profile](https://www.austinmesh.org/join/meshcore-setup/):
910.525 MHz, 62.5 kHz, SF7 and CR5. Use a 915 MHz LoRa antenna. The example
requests 22 dBm only where suitable for the antenna and local limits. Replace
the public name and admin password.

On a fresh or locally disabled repeater, enter the following in **Console**.

```text
get role
get lora.tx
set name AustinHill
password <admin-password>
set advert.loc none
set radio 910.525,62.5,7,5
set tx 22
set path.hash.mode 1
set advert.interval 240
set flood.advert.interval 23
reboot
```

The interval settings save while TX is off. Reconnect, check the applied
settings, then authorize and announce the repeater. This example selects two
bytes per hop.

```text
get radio
get tx
get advert.interval
get flood.advert.interval
get path.hash.mode
get lora.tx
clock
lora tx confirm
get lora.tx
```

After `> on`, send one flood advert and inspect recent direct neighbors.

```text
advert
neighbors
```

For repeater timing, count distinct recently heard direct neighbors with
`neighbors`. These settings depend on the site.

| Recent direct neighbors | `txdelay` | `direct.txdelay` | `agc.reset.interval` (s) | `rxdelay` | `multi.acks` |
| --- | --- | --- | --- | --- | --- |
| 0 to 1 | 0.3 | 0.1 | 4 | 3 | 1 |
| 2 to 4 | 0.5 | 0.3 | 4 | 3 | 1 |
| 5 to 9 | 1 | 0.5 | 4 | 3 | 1 |
| 10 to 14 | 1.5 | 1 | 4 | 3 | 1 |
| 15 or more | 2 | 2 | 4 | 3 | 1 |

For five to nine recent neighbors, save the example row and restart.

```text
set txdelay 1
set direct.txdelay 0.5
set agc.reset.interval 4
set rxdelay 3
set multi.acks 1
reboot
```

## Optional Repeater Setup

[Repeater Setup](https://config.meshcore.io/) can send `62.5.0` for 62.5 kHz,
which this firmware accepts. For a precise radio value, use the USB command.
Remove `guest.password` from imported JSON or set it explicitly over USB. An
import can change path width, so recheck `get path.hash.mode` afterward. See
[other tool limits](radio_presets.md#choose-a-profile).

## Optional MQTT

MQTT starts off. The same firmware can report without changing repeater radio
settings. Follow the [general broker steps](mqtt_observer.md#connect-a-broker)
or the [optional MeshTexas example](mqtt_observer.md#working-repeater). Check
what each report discloses before enabling a slot.
