# Set up a ThinkNode M7 receive-only observer

Use `ThinkNode_M7_observer`. Only local builds are available. [Build and verify this target](../CONTRIBUTING.md#prepare-the-build-tools). Choose `out/ThinkNode_M7_observer/ThinkNode_M7_observer-<tag>-<sha8>-merged.bin` for a clean install. For a [compatible update](installation.md#m7-application-update), use the application `.bin` without `-merged`.

## Flash the observer

1. Open [MeshCore Flasher](https://flasher.meshcore.io/) in desktop Chrome or Edge. Choose **Custom Firmware**.
2. **Erasing destroys the identity, firmware and credentials.** Back up your identity separately from settings. [Check the install and erase choices](installation.md) before proceeding.
3. Attach the band antenna to **LoRa** and the wireless antenna to **WLAN/BT** before power. Use a data cable on **USB-5V (Console)**.
4. Select the merged file for a clean installation. Recheck **Erase device** is checked. Click **Flash!**, select the M7 and wait for **Flashing complete!**. Click **Close**. Choose **Console** and open the application port.
5. Connect Ethernet with DHCP, DNS and NTP. Follow the [fresh observer example](#fresh-receive-only-observer) below, substituting your radio settings and broker outside Austin.

## Reporting and privacy

MQTT starts off on the [M7 repeater](thinknode_m7.md#optional-mqtt-on-the-same-firmware), room server and receive-only observer. It cannot authorize LoRa or inject broker traffic into the mesh.

**Check the destination first.** Ordinary packet reports include the full frame in hex even with separate raw reports off. Reports identify your node. Snapshots can expose scope names. Read the [TLS warning](../SECURITY.md#m7-network-firmware).

## Connect a broker

1. Apply the [radio profile](radio_presets.md), reboot and verify it with `get radio` first. Connect Ethernet with DHCP, DNS and NTP. Set mesh time separately.
2. Disconnect Repeater Setup. Choose **Console** on the [flasher](https://flasher.meshcore.io/) and select the USB application port.
3. Run `get mqtt.presets`. Ask the operator for a TLS preset, region code and credentials.
4. Enter `set mqtt.iata <code>`, `set mqtt1.preset <name>` and any required credentials. The region selects topics only.
5. Check each reply for `OK`. Use `mqtt discard` to cancel or `mqtt save` to store changes in NVS and apply them immediately. Expect `Saved and applied`. [Check the connection](#check-the-connection).

## Austin, TX

Optional on the ThinkNode M7. The [MeshTexas guide](https://meshtexas.org/connect/?region=AUS#observer) lists `AUS`. The `meshtexas` preset uses `wss://mqtt.meshtexas.org:443/mqtt` with certificate and hostname checks. The radio signs its login for `mqtt.meshtexas.org`. No account, password or manual enrollment is listed for Austin.

Connect Ethernet with DHCP, DNS and NTP. Use the [web flasher](https://flasher.meshcore.io/) USB Serial Console. Enter one line at a time. **Pause after the first `clock`.** Confirm the role, `meshtexas` in the presets, no unsaved changes and `mqtt1 preset=none state=off`. If occupied, replace `mqtt1` throughout with an unused slot from 1 to 6. The region applies only to that slot. Stop on errors.

### Working repeater

Keep the existing firmware and radio settings. Check forwarding first. `mqtt save` enables reporting immediately without a reboot.

```text
get role
get public.key
get mqtt.status
get mqtt.presets
clock
```

After the slot check, apply the following.

```text
set mqtt1.preset meshtexas
set mqtt1.iata AUS
mqtt save
get mqtt.status
get mqtt1.diag
clock
```

### Fresh receive-only observer

Use a 915 MHz LoRa antenna. Check for `observer` on the USB Serial Console. This role is permanently receive-only. The [Austin Mesh profile](https://www.austinmesh.org/join/meshcore-setup/) uses 910.525 MHz, 62.5 kHz, SF7 and CR5. Choose a public name. The default is 869.618 MHz, 62.5 kHz, SF8 and CR5. The name starts as `ThinkNode M7 Observer`. All reporting slots start off.

```text
get role
get public.key
get mqtt.status
get mqtt.presets
clock
```

After the slot check, set the radio first.

```text
set name AustinObserver
set radio 910.525,62.5,7,5
reboot
```

Reconnect after reboot.

```text
get role
get radio
stats-packets
```

Verify `observer` and the Austin profile before enabling MQTT. The frequency can read back as `910.5250244`. Record `recv`. Repeat `stats-packets` after known nearby traffic and check that `recv` rises. If it stays flat, check the port, antenna and profile. Enable reporting only after verifying local reception. Expect `Saved and applied`.

```text
set mqtt1.preset meshtexas
set mqtt1.iata AUS
mqtt save
get mqtt.status
get mqtt1.diag
clock
```

### Optional Wi-Fi fallback

Replace both values locally. These settings affect all slots. Ethernet takes priority.

```text
set mqtt.wifi.ssid YourNetwork
set mqtt.wifi.password YourPassphrase
mqtt save
get mqtt.status
get mqtt1.diag
clock
```

### Verify reports

Check `stats-packets` for a rising local `recv` count as new traffic arrives. Use `get radio.health` to check the [age of the last valid RF read](cli_commands.md#diagnostics-and-recovery). MQTT connectivity alone does not confirm radio reception. Status reports the applied profile. Packet reports use the radio settings at reception, including for packets queued before a retune.

After `Saved and applied`, allow time to connect. Repeat the final three lines after a restart or new local traffic. Look for `link=ethernet` or `link=wifi`, `time=synced`, `preset=meshtexas state=connected` and a rising `published` count. `clock` shows separate mesh time.

In [MeshTexas Analyzer](https://analyzer.meshtexas.org/#/observers), filter for Austin. Open your observer and match its ID to `get public.key`. Check **Last Packet Observation** and **Recent Packets** for traffic you recognize. Local counters alone cannot confirm receipt.

## Broker settings

Replace `N` with 1 through 6. Each slot starts off. Memory and certificates limit simultaneous TLS connections. Regions, owner details, network names, credentials and overrides start empty. A preset change clears the endpoint, topic and login. Recheck retained region, filters, report switches and neighbors when reusing a slot.

| USB command | Use |
| --- | --- |
| `set mqttN.preset <name>` | Select a preset, `custom` or `none`. |
| `set mqttN.iata <code>` | Override the shared region. Omit to inherit. Both codes allow up to 12 letters, digits, underscores or hyphens and store uppercase. |
| `set mqttN.server <URI>` | Set the custom endpoint first, up to 114 bytes. Use `mqtts://` or `wss://` with any required path. A change clears audience, username, password and token. |
| `set mqttN.audience <value>` | Sign in with the radio identity on custom TLS. Up to 95 bytes. Changes clear username and password. |
| `set mqttN.username <value>`, `set mqttN.password <value>` | Up to 67 and 96 bytes for password login, including `inwmesh` and `marwoj`. |
| `set mqttN.token <value>` | MeshRank requires a token, up to 96 bytes. It appears in topic names. |
| `set mqtt.owner <public-key>`, `set mqtt.email <value>` | Optional owner key (64 hex digits) and email (up to 64 bytes) for signed login. |

The 40 TLS presets check the hostname, certificate dates and trust chain. Most use signed login, including `analyzer-us`, `analyzer-eu` and `meshmapper`.

**Plaintext exposes traffic and credentials.** Selecting `mqtt://`, `ws://` or a plaintext preset opts in. The presets are `tennmesh`, `nashmesh` and `ctmesh` (username and password), `eastidahomesh` (anonymous) and `mesh-chaun14` (public key and slot password). Signed login requires TLS.

## Reports and payloads

| USB command | Default and choices |
| --- | --- |
| `set mqttN.filter <types>` | `all`. Use `none` or comma-separated [payload numbers](packet_format.md) from 0 to 15 or names such as `advert,ack,grp_txt`. |
| `set mqttN.rx on`, `set mqttN.tx off` | Received packets on, local transmissions off. |
| `set mqttN.packets on`, `set mqttN.raw off` | Packet reports on, separate raw reports off. MeshRank disallows raw reports. |
| `set mqttN.topic <pattern>` | Custom only, up to 95 bytes. Use `{iata}`, `{device}`, `{token}` and `{type}`. Omit to reset. |
| `set mqtt.origin <name>` | Node name at boot. Override up to 31 bytes. |
| `set mqtt.interval <minutes>` | Status on connect and every 5 minutes. Range 1 to 60. |
| `set mqtt.ntp <hostname>` | Primary `pool.ntp.org` (up to 95 bytes), secondary `time.cloudflare.com`. |
| `set mqtt.neighbors <mode>`, `set mqttN.neighbors <mode>` | Both `auto`. Either `off` overrides `on`. |
| `set mqtt.neighbors.interval <hours>` | Every 24 hours. Range 12 to 336. |

For status only, set `packets`, `raw` and `neighbors` to `off` for the slot. Topics use `meshcore/<region>/<public-key>/` or `meshrank/uplink/<token>/<public-key>/` followed by `status`, `packets`, `raw` or `neighbors`.

Every slot reports the full uppercase hex public key as `origin_id`. The MQTT connection ID uses the key prefix and slot number. Renaming the node or updating firmware leaves both IDs unchanged. Status `client_version` and the signed login claim `client` both use `meshcore/<firmware-identifier>`.

- Status and the offline will use QoS 1. Other reports use QoS 0. Status, will and neighbors are retained except on custom, MeshRank and `waev` slots.
- Keepalive is 55 seconds, 45 for custom and MeshRank, or 60 for `ctmesh` and `mesh-chaun14`.

### Passive neighbors

Automatic snapshots apply to `cascadiamesh`, `chimesh`, `comchan`, `meshat.se`, `meshmapper`, `rflab` and `virginiamesh`. The observer keeps up to 20 directly heard repeaters with verified zero-hop adverts until replaced or restarted.

Use `get mqtt.neighbors` to inspect capture and `mqtt neighbors` to publish a nonempty snapshot. Check local scopes, keys, SNR, ages and truncation. No discovery packets go on air.

## Wi-Fi fallback

1. Wi-Fi starts off. Enter `set mqtt.wifi.ssid <name>` (up to 32 bytes), then `set mqtt.wifi.password <passphrase>` (empty or 8 to 64 bytes). Changing the SSID clears the password.
2. Run `mqtt save`. With an active slot, configured Wi-Fi normally starts after 15 seconds without an Ethernet address. Ethernet takes priority when its address returns. Broker outages alone leave the link unchanged.

## Check the connection

1. Run `get mqtt.status`, `get mqtt.stats` or `get mqtt1.diag`. Enter `clock` to flush buffered lines. Diagnostics show active settings. The word `unsaved` indicates pending edits.
2. Verify `link=ethernet` or `link=wifi`, `time=synced` and `state=connected`. Check again after restart.
3. Confirm fresh status and traffic at the receiver. The `published` counter tracks local acceptance. A connection attempt that times out after 16 seconds counts as one failure.

| Symptom | Check |
| --- | --- |
| `link=down` | Check cable, DHCP and fallback credentials. Ethernet startup retries every 30 seconds while reporting is enabled. |
| `time=waiting` | Check DNS and NTP. All slots wait for time sync. |
| `state=retrying` | Check host, registration, credentials, certificate dates and trust chain. |
| `state=unavailable` | Check free memory, largest internal block and active slots. |
| Rising `dropped` | Each slot holds eight captures and drops new arrivals when full. Captures older than 45 seconds expire. Failed reports and setting changes can also cause losses. |

## Stop reporting

1. Enter `set mqtt1.preset none` for each active slot, changing the number.
2. To clear fallback credentials, enter `set mqtt.wifi.ssid` and `set mqtt.wifi.password` without values.
3. Run `mqtt save`. Check every slot shows `state=off`. Reporting and Wi-Fi stop. Ethernet and some memory stay allocated until restart. Active reporting prevents repeater light sleep.
