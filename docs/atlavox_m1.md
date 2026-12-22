# Set up an Atlavox M1 Bluetooth companion

Use `RAK_4631_companion_radio_ble`. Only local builds are available. [Build and verify this target](../CONTRIBUTING.md#prepare-the-build-tools). Choose `out/RAK_4631_companion_radio_ble/RAK_4631_companion_radio_ble-<tag>-<sha8>.zip`. Leave it zipped. The notices ZIP contains licenses.

## Flash the BLE build

1. Open [MeshCore Flasher](https://flasher.meshcore.io/) in desktop Chrome or Edge. Use **Custom Firmware** to flash and **Console** for USB setup.
2. **Back up the identity, contacts, channels and settings before flashing.** A settings export omits the identity. [Choose the installation path](installation.md). Isolate a used radio until you check saved transmit permission.
3. Attach the correct band antenna to the RAK4631 LoRa port before power. Use a USB data cable and stable power. Double-press WisBlock reset. Check `RAK4631/INFO_UF2.TXT` for RAK4631 and S140 6.1.1. [Stop if either differs or the drive is missing](installation.md#m1-recovery).
4. Select the application ZIP in **Custom Firmware**. Skip erasure. Click **Flash!**, select the bootloader port and wait for **Flashing complete!** and restart. Click **Close**. For an explicit storage fault, see [M1 storage recovery](installation.md#m1-storage-recovery).

## Pair and set the radio

1. Allow Bluetooth access in the MeshCore phone app. Choose **Connect**, then Bluetooth. Look for `MeshCore-` followed by eight hex digits on a fresh radio.
2. Enter the saved PIN, the PIN on the detected display or `123456` on a fresh headless unit. Wait for sync. In **Bluetooth Settings**, choose **Custom**, save a unique PIN from 100000 to 999999 and reboot. Reconnect. If needed, forget the old pairing on the phone first.
3. Set a public name. Leave location sharing off unless you want to publish your precise position. Check the phone clock and sync the device time. **Auto Add All** and [five-second autosave](companion_cli.md#auto-add-contacts) start enabled. The hop filter starts unlimited.
4. In **Radio Settings**, choose the local preset and save. Check power against [local limits](radio_presets.md). After saving, check **Default Path-Hash Size**. Keep two bytes for a new installation or your saved choice on an update. A client can explicitly change this setting.

## Austin Mesh example

Use a 915 MHz LoRa antenna. [Austin Mesh](https://www.austinmesh.org/join/meshcore-setup/) calls the preset **USA/Canada Recommended**. Select **USA** if the list separates countries. Check 910.525 MHz, 62.5 kHz, SF7 and CR5. The Canada entry can select three-byte paths. Verify the width again after reconnecting.

This example uses 20 dBm only if permitted for your antenna and site. Outside Austin substitute your own settings. In the flasher's **Console**, choose the application USB port. Enter one line at a time. A new unit starts at 869.618 MHz, 62.5 kHz, SF8, CR5 and 22 dBm before client changes.

```text
get storage
get lora.tx
```

Expect clean preferences, saved contacts and TX off. On a used radio [disable TX](radio_presets.md#stop-transmitting) before changing settings. Stop on any save failure. Rebooting can restore an earlier grant if storage cannot save either the settings or the fallback off record.

```text
set tx 20
set radio 910.525,62.5,7,5
reboot
```

## Enable LoRa transmission over USB

Reconnect the console to the application port.

```text
get storage
get radio
get tx
get lora.tx
```

Wait for `radio applied`. Verify the four radio values, 20 dBm and `> off`. The frequency may display as 910.5250244. Only after checking the profile and local limits, enter the following.

```text
lora tx confirm
get lora.tx
```

Expect `OK - LoRa TX on` and `> on`. To stop, enter `lora tx off` and verify `> off`.

## Check both directions

1. Reconnect the app. Automatic adverts start off. Optionally send one **Flood Routed Advert** from the signal icon to announce the node.
2. Send a distinctive message on **Public**. Anyone can read it. A positive **Heard … repeat(s)** means the radio heard a relay. Check delivery on a second companion with the same radio profile and channel, then read its reply on your phone.
3. If there is no repeat, check the antenna, placement and nearby coverage. For missing replies check both transmit permissions and channel keys. Contacts may take time to appear.
4. Austin also uses `#meetup`, `#jokes`, `#music`, `#bot` and `#testing`.
