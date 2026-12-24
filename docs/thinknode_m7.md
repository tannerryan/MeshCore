# Set up a ThinkNode M7 repeater

Open [MeshCore Flasher](https://flasher.meshcore.io/) and choose **Custom
Firmware**. Build `ThinkNode_M7_repeater` using the
[local build instructions](../CONTRIBUTING.md#prepare-the-build-tools).
For a clean install, use its `-merged.bin` with **Erase device** on. For a
[verified compatible update](installation.md#m7-application-update), use its
application `.bin` with **Erase device** off. Erasure removes identity,
settings and credentials. These builds have no supported identity backup
command. Stop if you must keep an identity and cannot verify update
compatibility.

## Flash the repeater

1. Attach a matching antenna to **LoRa** and the wireless antenna to
   **WLAN/BT** before power. Connect a data cable to **USB-5V (Console)**.
2. Select the correct image in **Custom Firmware** and recheck **Erase device**
   for the chosen installation path. Click **Flash!**, select the M7 port and
   wait for **Flashing complete!**.
3. Click **Close**, then open **Console** on the application port.

## Check role and TX first

Run these read-only commands before setup.

```text
get role
get public.key
get lora.tx
```

Expect `repeater` and `> off` on a fresh device. If a used device reads
`> on`, disable TX locally before changing settings.

```text
lora tx off
get lora.tx
```

Stop if Off cannot be saved. Keep the radio isolated until storage works.
## Configure the repeater

Fresh repeaters use the USA/Canada Recommended radio profile and request
22 dBm. Forwarding is on, with a 240-minute local advert timer and a 23-hour
flood advert timer after TX authorization. Saved settings may differ. Set a
public name if the current one does not suit you.

```text
set name <public-name>
```

For optional remote administration, set a unique administrator password of at
most 15 bytes. Keep it private.

```text
password <password>
```

Public owner contact information is optional and visible to others. Add it
only if intended.

```text
set owner.info <public-contact>
```

Check the current profile and requested power. If the profile differs from
your mesh, set it and reboot to apply. Change power only if needed.

```text
get radio
get tx
```

```text
set radio <MHz>,<kHz>,<SF>,<CR>
reboot
```

```text
set tx <dBm>
```

After any required restart, reconnect to **Console**. Check the mesh clock
before authorizing TX.

```text
clock
```

If it is behind, advance it with a current Unix time and check again. The
clock cannot be set backward.

```text
time <epoch-seconds>
clock
```

Check the applied profile, requested power, path mode, advert timers and TX
state. A profile change revokes an old TX grant.

```text
get role
get radio
get tx
get path.hash.mode
get advert.interval
get flood.advert.interval
get lora.tx
```

Pause here. Verify the role, antenna, settings and
[local limits](radio_presets.md). Expect `> off` for TX. Confirm locally only
when the profile and power are correct.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` and `> on`. Confirmation sends no advert. If you
want to announce the repeater once after verifying On, enter `advert` in
**Console**.

## Optional Repeater Setup

[Repeater Setup](https://config.meshcore.io/) can send `62.5.0` for 62.5 kHz,
which this firmware accepts. For a precise radio value, use the USB command.
Remove `guest.password` from imported JSON or set it explicitly over USB. An
import can change path width, so recheck `get path.hash.mode` afterward. See
[other tool limits](radio_presets.md#choose-a-profile).

## Optional MQTT

MQTT starts off. The same firmware can report without changing repeater radio
settings. Follow the [MQTT reporting guide](mqtt_observer.md) and check what
each report discloses before enabling a slot.
