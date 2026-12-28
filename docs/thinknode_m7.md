# Set up a ThinkNode M7 repeater

[Build `ThinkNode_M7_repeater`](../CONTRIBUTING.md#prepare-the-build-tools)
and [verify the files](../RELEASE.md#check-the-files). Choose the image from
`out/ThinkNode_M7_repeater/`.

- For a clean install, use `-merged.bin` with **Erase device** on. Erasure
  removes identity, settings and credentials. There is no identity backup
  command.
- For a [compatible update](installation.md#m7-application-update), use the
  application `.bin` with **Erase device** off. Stop if you need the existing
  identity and cannot verify compatibility. Saved transmission permission
  can resume at startup.

## Flash the repeater

1. Attach a matching antenna to **LoRa** and the wireless antenna to
   **WLAN/BT** before power. Connect a data cable to **USB-5V (Console)**.
2. In [MeshCore Flasher](https://flasher.meshcore.io/), choose **Custom
   Firmware**. Select the image and recheck **Erase device**. Click **Flash!**,
   select the M7 port and wait for **Flashing complete!**.
3. Click **Close**, then open **Console** on the application port.

## Check the role and LoRa transmission (TX)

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

If disabling TX fails, [isolate the radio](radio_presets.md#stop-transmitting).

## Configure the repeater

A fresh repeater requests 22 dBm and forwards traffic once TX is authorized.
The local advert interval is 240 minutes and the flood interval is 23 hours.
Check the [factory radio profile](radio_presets.md#choose-a-profile) against
your mesh. Saved settings may differ.

To change the public name, enter `set name <public-name>`. For optional
remote administration, set a unique password of up to 15 bytes over USB.

```text
password <password>
```

Use `set owner.info <public-contact>` only for details you want to share.

Read the saved profile and requested power.

```text
get radio
get tx
```

If the profile differs from your mesh, set it and reboot. Reconnect to
**Console** after restart.

```text
set radio <MHz>,<kHz>,<SF>,<CR>
reboot
```

Change the requested power only if needed.

```text
set tx <dBm>
```

Run `clock`. If the mesh clock is behind, advance it with the current Unix
time and check again. The `time` command cannot set the clock backward.

```text
time <epoch-seconds>
clock
```

## Authorize transmission

Check the saved settings before confirming. A change to the profile or
requested power revokes the previous grant.

```text
get radio
get tx
get dutycycle
get repeat
get path.hash.mode
get advert.interval
get flood.advert.interval
get lora.tx
```

Check the antenna, profile, power, duty cycle and
[local limits](radio_presets.md).
Confirm only if the settings are correct and TX reads `> off`.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` and `> on`. Confirmation sends no advert. To announce
the repeater once, enter `advert` in **Console**.

## Optional MQTT

MQTT starts off. Follow the [MQTT reporting guide](mqtt_observer.md) to
choose a broker, review what reports disclose and enable a slot. Keep the
repeater's radio settings.
