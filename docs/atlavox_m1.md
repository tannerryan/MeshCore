# Set up an Atlavox M1 Bluetooth companion

Download the `RAK_4631_companion_radio_ble` application ZIP from the
[latest release](https://github.com/tannerryan/MeshCore/releases/latest)
or [build it locally](../CONTRIBUTING.md#prepare-the-build-tools).
[Verify the files](../RELEASE.md#check-the-files). For a used device, check
the [update instructions](installation.md#m1-update) first. A saved LoRa
transmission (TX) grant can resume at startup.

## Flash the companion

1. Attach a suitable LoRa antenna before power. Connect a USB data cable and
   double-press the WisBlock reset control.
2. Open `INFO_UF2.TXT` on the `RAK4631` drive. Stop before flashing if the
   drive is missing, the board is not RAK4631 or S140 is not 6.1.1. See
   [M1 recovery](installation.md#m1-recovery).
3. In [MeshCore Flasher](https://flasher.meshcore.io/), choose **Custom
   Firmware**. Select the application ZIP without unzipping it. Skip
   `-notices.zip`. Leave **Erase Flash** off. Click **Flash!**, select
   the bootloader port and wait for **Flashing complete!** and restart.
4. Click **Close**. Open **Console** on the application port. Stop on a
   storage error and back up flash.
   [M1 storage recovery](installation.md#m1-storage-recovery)
   requires the startup fault prompt.
5. Enter `lora tx off`, even if the current session reports TX off.
   [Verify the save reply](radio_presets.md#stop-transmitting). Run
   `get lora.tx` and check for `> off` before changing settings.

## Pair and configure

1. In a MeshCore phone app, choose **Connect**, then Bluetooth. A fresh radio
   advertises `MeshCore-` followed by eight hex digits.
2. Pair using the [Bluetooth PIN](companion_cli.md#client-commands). In
   **Bluetooth Settings**, save a unique PIN, reboot and reconnect. If pairing
   fails, forget the device on the phone and pair again.
3. Set a public name and sync the clock in the app. Leave precise location
   sharing off unless intended. Review [contact settings][contacts].
4. In **Radio Settings**, set the profile and power for your mesh and local
   limits. Check **Default Path-Hash Size** for
   [compatibility with other nodes][path-width].

[contacts]: companion_cli.md#auto-add-contacts
[path-width]: radio_presets.md#path-width

## Authorize LoRa transmission over USB

Use the flasher's **Console** for these checks. The phone app cannot grant
TX permission.

```text
get storage
get radio
get tx
get lora.tx
```

Check the antenna, radio profile, power and [local limits](radio_presets.md).
Wait for `radio applied` if storage reports `radio pending`. Confirm
`contacts saved` and `prefs clean`. If storage reports `radio unapplied`,
check the radio settings before continuing. Authorize TX only after confirming
these checks and that TX is off.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` and `> on`. To stop transmission, enter `lora tx off`
and check `get lora.tx` again.

## Send and receive

To announce yourself, tap the phone app's signal icon and send a **Flood
Routed Advert**. Companions do not schedule automatic adverts.
Send a message on **Public** only if you want it readable by anyone.
**Heard … repeat(s)** means a relay heard the message. If replies are missing,
check that both devices share the radio profile and channel key, have TX
permission and can hear each other.
