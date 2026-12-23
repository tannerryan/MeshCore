# Set up an Atlavox M1 Bluetooth companion

Build `RAK_4631_companion_radio_ble` using the
[local build instructions](../CONTRIBUTING.md#prepare-the-build-tools). Choose
`out/RAK_4631_companion_radio_ble/RAK_4631_companion_radio_ble-<tag>-<sha8>.zip`
and leave it zipped. For a used device, check the
[installation path](installation.md) first.

## Flash the companion

1. Attach the correct band antenna to the RAK4631 LoRa port before power.
   Connect a USB data cable and double-press the WisBlock reset control.
2. Check `RAK4631/INFO_UF2.TXT` for RAK4631 and S140 6.1.1. If either differs
   or the drive is missing, use [M1 recovery](installation.md#m1-recovery).
3. In [MeshCore Flasher](https://flasher.meshcore.io/), choose **Custom
   Firmware** and the application ZIP. Leave erasure off. Click **Flash!**,
   select the bootloader port and wait for **Flashing complete!** and restart.
4. Click **Close**. If startup reports a storage error, stop before erasing and
   see [M1 storage recovery](installation.md#m1-storage-recovery).

Pair the device, then choose your own radio profile or the optional Austin
example before enabling transmission.

## Pair and configure

1. In a MeshCore phone app, choose **Connect**, then Bluetooth. A fresh radio
   advertises `MeshCore-` followed by eight hex digits.
2. Enter the saved PIN, the PIN on the detected display or `123456` on a fresh
   headless unit. In **Bluetooth Settings**, save a unique PIN from 100000 to
   999999, reboot and reconnect. If pairing fails after a PIN change, forget
   the old pairing on the phone first.
3. Set a public name and sync the clock. Leave precise location sharing off
   unless intended. **Auto Add All** and delayed autosave start enabled.
4. For your own mesh, choose its profile and permitted power in **Radio
   Settings**. Save, then check **Default Path-Hash Size**. A fresh device uses
   two bytes. A compatible update keeps its saved choice. For Austin, follow
   the [optional example](#optional-austin-mesh-example) instead.

## Enable LoRa transmission

For your own mesh profile, open **Console** in MeshCore Flasher on the
application USB port. The phone app cannot grant TX permission. Check the
applied profile and TX state before confirming locally.

```text
get storage
get radio
get tx
get lora.tx
```

Check the antenna, radio values and [local limits](radio_presets.md). If a save
failed, stop and check storage before restarting. Then authorize the profile.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` and `> on`. To stop transmission, enter `lora tx off`
and verify `> off`.

## Optional Austin Mesh example

This optional alternative uses the
[Austin Mesh profile](https://www.austinmesh.org/join/meshcore-setup/):
910.525 MHz, 62.5 kHz, SF7 and CR5. Use a 915 MHz LoRa antenna. This example
requests 22 dBm only where suitable for the antenna and local limits. Other
meshes need their own settings.

On a fresh or locally disabled companion, use the application USB **Console**.
Enter one line at a time. Skip this block if you selected your own profile.

```text
get lora.tx
set tx 22
set radio 910.525,62.5,7,5
reboot
```

Reconnect and check the applied profile. In the phone app, set **Default
Path-Hash Size** to two bytes. A preset may change it, so retain your saved
choice on an update.

```text
get radio
get tx
get lora.tx
lora tx confirm
get lora.tx
```

## Send and receive

1. Reconnect the phone app and send one **Flood Routed Advert** from the signal
   icon to announce the node. Companions do not schedule automatic adverts.
2. Send a message on **Public**. Anyone can read it. **Heard … repeat(s)**
   indicates that a relay heard the message.
3. For missing replies, check that both devices share the radio profile and
   channel key, have TX permission and can hear each other.
