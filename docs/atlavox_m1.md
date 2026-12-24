# Set up an Atlavox M1 Bluetooth companion

Open [MeshCore Flasher](https://flasher.meshcore.io/) and choose **Custom
Firmware**. Build `RAK_4631_companion_radio_ble` using the
[local build instructions](../CONTRIBUTING.md#prepare-the-build-tools). Select
its application ZIP from `out/RAK_4631_companion_radio_ble/` without unzipping
it. Use **Console** for the USB checks after flashing. For a used device, check
the [installation path](installation.md) first.

## Flash the companion

1. Attach a suitable LoRa antenna before power. Connect a USB data cable and
   double-press the WisBlock reset control.
2. Open `INFO_UF2.TXT` on the `RAK4631` drive. Stop before flashing if the
   drive is missing, the board is not RAK4631 or S140 is not 6.1.1. See
   [M1 recovery](installation.md#m1-recovery).
3. In **Custom Firmware**, choose the matching application ZIP. Skip **Erase
   Flash**. Click **Flash!**, select the bootloader port and wait for
   **Flashing complete!** and restart.
4. Click **Close**. If startup reports a storage error, stop before erasing
   and see [M1 storage recovery](installation.md#m1-storage-recovery).

## Pair and configure

1. In a MeshCore phone app, choose **Connect**, then Bluetooth. A fresh radio
   advertises `MeshCore-` followed by eight hex digits.
2. Enter the saved PIN, the PIN on a detected display or `123456` on a fresh
   headless unit. In **Bluetooth Settings**, save a unique PIN from 100000 to
   999999, reboot and reconnect. If pairing fails, forget the old phone pairing.
3. Set a public name and sync the clock in the app. Leave precise location
   sharing off unless intended. **Auto Add All** and delayed autosave start on.
4. In **Radio Settings**, select the profile and power appropriate to your mesh
   and local limits. Save only values that differ. Check **Default Path-Hash
   Size**. Fresh devices use two bytes, while updates keep the saved choice.

## Optional Austin Mesh profile

The [Austin Mesh setup](https://www.austinmesh.org/join/meshcore-setup/) uses
the USA/Canada Recommended profile: 910.525 MHz, 62.5 kHz, SF7 and CR 4/5.
Select it in the app if needed. Two-byte paths and 22 dBm requested power are
fork defaults, not additional Austin profile settings. A fresh device already
has these values, but saved settings or an app preset may differ.

## Authorize LoRa transmission over USB

Open **Console** in MeshCore Flasher on the application USB port. The phone app
cannot grant TX permission. Check storage, applied radio settings, requested
power and TX state together.

```text
get storage
get radio
get tx
get lora.tx
```

Pause here. Verify the antenna, profile, power and
[local limits](radio_presets.md). Confirm storage reports no error, the radio
has applied the chosen settings and `get lora.tx` returns `> off`. If TX is on
on a used device, turn it off locally and recheck before proceeding.

```text
lora tx off
get lora.tx
```

Stop if Off cannot be saved.

Only after these checks, authorize the profile locally.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` and `> on`. To stop transmission, enter `lora tx off`
and verify `> off`.

## Send and receive

After TX is verified On, you may send one **Flood Routed Advert** from the
phone app's signal icon. Companions do not schedule automatic adverts.
Send a message on **Public** only if you want it readable by anyone.
**Heard … repeat(s)** means a relay heard the message. If replies are missing,
check that both devices share the radio profile and channel key, have TX
permission and can hear each other.
