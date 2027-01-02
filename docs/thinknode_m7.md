# Set up a ThinkNode M7 repeater

Choose the `ThinkNode_M7_repeater` image for your installation.
[Verify the files](../RELEASE.md#check-the-files) before flashing.

- For a clean install, download `-merged.bin` from the
  [latest release](https://github.com/tannerryan/MeshCore/releases/latest)
  and turn **Erase device** on. Erasure removes identity, settings and
  credentials. [Back up the identity](installation.md#identity-backup)
  first if you need it.
- For a [compatible update](installation.md#m7-application-update),
  [build locally](../CONTRIBUTING.md#prepare-the-build-tools) and use the
  application `.bin` without `-merged`. Leave **Erase device** off. Stop if
  you need the existing identity and cannot verify compatibility. Saved
  transmission permission can resume at startup.

**Before powering a reused M7**, unplug Ethernet and keep it out of reach
of saved Wi-Fi networks. Saved MQTT slots can start reporting automatically,
even with LoRa TX off. Check `get mqtt.status` over USB and
[disable unwanted slots](mqtt_observer.md#stop-reporting) before connecting.

## Flash the repeater

1. Attach a matching antenna to **LoRa** and the wireless antenna to
   **WLAN/BT** before power. Connect a data cable to **USB-5V (Console)**.
2. In [MeshCore Flasher](https://flasher.meshcore.io/), choose **Custom
   Firmware**. Select the image and recheck **Erase device**. Click **Flash!**,
   select the M7 port and wait for **Flashing complete!**.
3. Click **Close**, then open **Console** on the application port.

## Check the role and LoRa transmission (TX)

If startup reports unavailable storage or the role check fails, stop and
see [M7 recovery](installation.md#m7-recovery).

```text
get role
get public.key
get lora.tx
```

Expect `> repeater` and `> off` on a fresh device. On a used device, disable
TX locally even if the current session reports `> off`.

```text
lora tx off
get lora.tx
```

[Verify the save reply](radio_presets.md#stop-transmitting) and check for
`> off` before changing settings. If saving fails, isolate the radio.

## Configure the repeater

Check the [factory radio profile](radio_presets.md#choose-a-profile) against
your mesh. Review the [forwarding](cli_commands.md#radio-and-routing) and
[advert intervals](cli_commands.md#adverts-and-discovery) before authorizing
transmission.

To change the public name, enter `set name <public-name>`. For optional
remote administration, enroll a unique [administrator password][access] over
USB on a fresh repeater. If you enrolled on a companion, use
`password <new> <current>` with a different password to enable repeater
login. See [identity backup](installation.md#identity-backup) for role changes.

```text
password <password>
```

[access]: cli_commands.md#identity-and-access

Use `set owner.info <public-contact>` only for details you want to share.

Read the configured profile and requested power.

```text
get radio
get tx
```

If the profile differs from your mesh, set it.

```text
set radio <MHz>,<kHz>,<SF>,<CR>
```

After `OK - reboot to apply`, enter `reboot` and reconnect to **Console**.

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

Check the configured settings before confirming. If setting the power returns
`OK - pending`, wait for the current transmission to finish. Confirmation
requires the configured profile and power to be applied.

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

MQTT starts off on a fresh device. Follow the
[MQTT reporting guide](mqtt_observer.md) to choose a broker, review what
reports disclose and enable a slot.
