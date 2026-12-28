# Set up an Atlavox M1 Bluetooth companion

[Build `RAK_4631_companion_radio_ble`](../CONTRIBUTING.md)
and [verify the files](../RELEASE.md#check-the-files). For a used device, check
the [update instructions](installation.md#m1-update) first. A saved LoRa
transmission (TX) grant can resume at startup.

## Flash the companion

1. Attach a suitable LoRa antenna before power. Connect a USB data cable and
   double-press the WisBlock reset control.
2. Open `INFO_UF2.TXT` on the `RAK4631` drive. Stop before flashing if the
   drive is missing, the board is not RAK4631 or S140 is not 6.1.1. See
   [M1 recovery](installation.md#m1-recovery).
3. In [MeshCore Flasher](https://flasher.meshcore.io/), choose **Custom
   Firmware**. Select the application ZIP in `out/RAK_4631_companion_radio_ble/`
   without unzipping it. Leave **Erase Flash** off. Click **Flash!**, select
   the bootloader port and wait for **Flashing complete!** and restart.
4. Click **Close**. Open **Console** on the application port. If startup or
   `get storage` reports a storage error, stop and see
   [M1 storage recovery](installation.md#m1-storage-recovery).
5. Run `get lora.tx`. If TX is on, enter `lora tx off` and verify `> off`
   before changing settings.
   [Stop if the save fails](radio_presets.md#stop-transmitting).

## Pair and configure

1. In a MeshCore phone app, choose **Connect**, then Bluetooth. A fresh radio
   advertises `MeshCore-` followed by eight hex digits.
2. Enter the saved PIN, the PIN on a detected display or `123456` on a fresh
   headless unit. In **Bluetooth Settings**, save a unique PIN from 100000 to
   999999, reboot and reconnect. If pairing fails, forget the old phone pairing.
3. Set a public name and sync the clock in the app. Leave precise location
   sharing off unless intended.
   [Auto Add All](companion_cli.md#auto-add-contacts) is the default.
4. In **Radio Settings**, select the profile and power appropriate to your mesh
   and local limits. Save only values that differ. Check **Default Path-Hash
   Size**. Fresh devices use two bytes, while updates keep the saved choice.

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
Confirm that storage shows `contacts saved`, `prefs clean` and `radio applied`.
Verify that TX is off. Only then authorize transmission.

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
