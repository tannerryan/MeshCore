# Set up a ThinkNode M7 receive-only observer

Build `ThinkNode_M7_observer` with the
[local build instructions](../CONTRIBUTING.md#prepare-the-build-tools). For a
clean install, choose
`out/ThinkNode_M7_observer/ThinkNode_M7_observer-<tag>-<sha8>-merged.bin`.
For a [compatible update](installation.md#m7-application-update), use the
application `.bin` without `-merged`.
For a used or unknown device, choose the [installation path](installation.md)
before flashing.

## Flash and tune the observer

1. Attach a matching antenna to **LoRa** and the wireless antenna to
   **WLAN/BT** before power. Connect a data cable to **USB-5V (Console)**.
2. In [MeshCore Flasher](https://flasher.meshcore.io/), choose **Custom
   Firmware**. For a clean install select the merged file and recheck **Erase
   device** is on. **Erasing removes identity, settings and credentials.**
   These builds do not provide an identity backup command.
3. Click **Flash!**, select the M7 and wait for **Flashing complete!**. Open
   **Console** on the application port.

Use the setup below or the optional MeshTexas example after flashing.

The observer never transmits on LoRa. Its fresh radio profile is USA/Canada
Recommended: 910.525 MHz, 62.5 kHz, SF7 and CR5. Check the role, identity and
applied profile.

```text
get role
get public.key
get radio
get lora.tx
stats-packets
```

If your mesh uses another profile, replace the four radio values and restart.

```text
set radio <MHz>,<kHz>,<SF>,<CR>
reboot
```

Reconnect and run `get radio` and `stats-packets` again. Check that `recv`
rises during known nearby traffic before enabling reporting. A broker
connection alone cannot confirm RF reception.

## Reporting and privacy

MQTT starts off on the observer, M7 repeater and M7 room server. It cannot
inject broker traffic into the mesh or authorize LoRa transmission. Packet
reports include the full received frame in hex even when separate raw reports
are off. Reports identify your device and may expose scope names. Check the
[MQTT security guidance](../SECURITY.md#mqtt-security) before choosing a broker.

## Connect a broker

Keep the working radio profile on a repeater or room. Verify local reception
on an observer. Connect Ethernet with DHCP, DNS and network time. Mesh time is
separate. Disconnect Repeater Setup and use the flasher's USB **Console**.

First check role, public key, presets and occupied slots without changing
settings.

```text
get role
get public.key
get mqtt.presets
get mqtt.status
```

Pause and choose a free slot from 1 through 6. Replace `1` in every setting
and diagnostic command below if using another slot. Choose a TLS preset and
region code. MQTT starts off, and memory limits how many configured TLS slots
can connect at once.

```text
set mqtt1.preset <TLS-preset>
set mqtt1.iata <REGION>
mqtt save
```

Check the selected slot after saving.

```text
get mqtt.status
get mqtt1.diag
clock
```

Expect `Saved and applied`, then `state=connected` and `time=synced` when the
network is available. `clock` checks the separate mesh clock. A region
selects topics without changing the radio profile. Check
[reception and delivery](#check-the-connection) separately.

## Optional MeshTexas AUS example

[MeshTexas configuration](https://meshtexas.org/connect/?region=AUS#observer)
uses the `meshtexas` preset and `AUS` region. The preset connects over TLS to
`wss://mqtt.meshtexas.org:443/mqtt` and signs in with the device identity.
Choose one of the following role checks before changing settings.

### Working repeater

Keep the existing firmware, radio settings and forwarding choice. Over USB,
check the role, identity, applied radio and occupied slots.

```text
get role
get public.key
get radio
get mqtt.presets
get mqtt.status
```

### Fresh receive-only observer

This optional example uses the
[Austin Mesh profile](https://www.austinmesh.org/join/meshcore-setup/), which
matches the fresh radio settings. Use a suitable 915 MHz LoRa antenna. Over
USB, check the role and profile. A compatible update may retain other values.

```text
get role
get public.key
get radio
get lora.tx
get mqtt.presets
get mqtt.status
stats-packets
```

Expect `> off` for LoRa TX. Its LoRa transmitter is permanently disabled.
Once `recv` rises during known local traffic, continue below.

### Enable the selected slot

Pause and choose a free slot from 1 through 6. Replace `1` in every setting
and diagnostic command if using another slot. This changes no repeater RF
setting.

```text
set mqtt1.preset meshtexas
set mqtt1.iata AUS
mqtt save
```

Check the mesh clock and the selected broker slot separately.

```text
get mqtt.status
get mqtt1.diag
clock
```

The [MeshTexas observer page](https://analyzer.meshtexas.org/#/observers)
can show reports for the full `get public.key` value. Confirm actual broker
receipt there. Local `published` counts only reports accepted for sending.

## Broker settings

Each slot starts with `preset=none`. Credentials, region overrides, owner
information and Wi-Fi fallback start empty. Changing a preset clears the
previous endpoint and login fields. Use `mqtt discard` to cancel unsaved
changes.

| USB command | Use |
| --- | --- |
| `set mqttN.preset <name>` | Select a preset, `custom` or `none`. |
| `set mqtt.iata <code>` | Set the shared region, initially empty. |
| `set mqttN.iata <code>` | Override the shared region for this slot. Up to 12 letters, digits, underscores or hyphens. |
| `set mqttN.server <URI>` | Set a custom `mqtts://` or `wss://` endpoint, up to 114 bytes. Changing it clears login fields. |
| `set mqttN.audience <value>` | Set a custom TLS signed-login audience, up to 95 bytes. |
| `set mqttN.username <value>` | Set a username, up to 67 bytes. |
| `set mqttN.password <value>` | Set a password, up to 96 bytes. |
| `set mqttN.token <value>` | Set a MeshRank token, up to 96 bytes. It appears in topics. |
| `set mqtt.owner <public-key>` | Optional 64-digit hex owner key for signed login. |
| `set mqtt.email <value>` | Optional owner email, up to 64 bytes. |

The 40 TLS presets verify certificate dates, hostname and trust chain.
**Plaintext exposes traffic and credentials.** The five plaintext presets are
`tennmesh`, `nashmesh`, `ctmesh`, `eastidahomesh` and `mesh-chaun14`. Choosing
one, or a custom `mqtt://` or `ws://` endpoint, is an explicit opt-in.

## Reports and payloads

| USB command | Default and choices |
| --- | --- |
| `set mqttN.filter <types>` | `all`. Use `none`, payload numbers 0 to 15 or names such as `advert,ack,grp_txt`. |
| `set mqttN.rx on`, `set mqttN.tx off` | Received reports on. Local TX reports off. |
| `set mqttN.packets on`, `set mqttN.raw off` | Packet reports on. Separate raw reports off. |
| `set mqttN.topic <pattern>` | Custom only. Up to 95 bytes. Supports `{iata}`, `{device}`, `{token}` and `{type}`. |
| `set mqtt.origin <name>` | Node name by default. Override up to 31 bytes. |
| `set mqtt.interval <minutes>` | Status on connect and every 5 minutes. Range 1 to 60. |
| `set mqtt.ntp <hostname>` | Default `time.cloudflare.com`. A configured override uses Cloudflare as fallback. |
| `set mqtt.neighbors <mode>`, `set mqttN.neighbors <mode>` | Both `auto`. Either `off` disables reports. |
| `set mqtt.neighbors.interval <hours>` | Every 24 hours. Range 12 to 336. |

Started broker slots have separate eight-capture queues. A stalled slot can
lose captures. Connection state and local publication counts do not prove
broker receipt or uninterrupted delivery after reconnect.

Topics normally start with `meshcore/<region>/<public-key>/`. Status and the
offline will use QoS 1. Packet and raw reports use QoS 0. Status, will and
neighbor snapshots are retained except for custom, MeshRank and `waev` slots.
Keepalive is 55 seconds, 45 for custom and MeshRank, or 60 for `ctmesh` and
`mesh-chaun14`.

The full public key identifies the observer. Each slot has a stable connection
ID that survives renames and compatible updates. Status `client_version` and
signed login `client` both use `meshcore/<firmware-identifier>`.

### Passive neighbors

Some presets report directly heard repeater adverts. The observer keeps up to
20 such neighbors until replaced or restarted. Use `get mqtt.neighbors` to
inspect them and `mqtt neighbors` to publish a nonempty snapshot. This sends
no discovery packet over LoRa.

## Wi-Fi fallback

Wi-Fi starts off. Ethernet takes priority. If no Ethernet address appears
within about 15 seconds, configured Wi-Fi can provide a fallback. Replace the
values below and save. Changing the SSID clears the old password.

```text
set mqtt.wifi.ssid <network-name>
set mqtt.wifi.password <passphrase>
mqtt save
get mqtt.status
```

Use an SSID up to 32 bytes and a password of 8 to 64 bytes, or leave it empty
for an open network.

## Check the connection

Check the mesh clock with `clock`. `get mqtt.status` shows network time sync
and the broker link. Use `get mqttN.diag` for the selected slot's local
publication counts. `stats-packets` and `get radio.health` show local RF
reception. A rising `published` count means reports were accepted locally.
Confirm receipt at the broker.

| Symptom | Check |
| --- | --- |
| `link=down` | Cable, DHCP or fallback credentials. |
| `time=waiting` | DNS and network time. |
| `state=retrying` | Endpoint, registration, credentials or TLS trust. |
| `state=unavailable` | Free memory and active slots. |
| Rising `dropped` | A slot holds eight captures, drops new arrivals when full and expires them after 45 seconds. |

## Stop one broker

Disable a slot without changing other slots or shared Wi-Fi credentials.
Substitute the slot number for `1`.

```text
set mqtt1.preset none
mqtt save
get mqtt.status
```

Check `state=off`. Other configured slots remain active and shared Wi-Fi
remains configured. Active reporting prevents repeater light sleep.

## Stop all reporting

Inspect `get mqtt.status`, set every configured slot's preset to `none`, then
run `mqtt save`. A server or observer `erase` removes its mesh identity and
settings but leaves MQTT slots and fallback Wi-Fi credentials. A full M7 chip
erase removes those credentials too.

To remove shared Wi-Fi credentials after all slots stop using fallback, enter
the following separately.

```text
set mqtt.wifi.ssid
set mqtt.wifi.password
mqtt save
```
