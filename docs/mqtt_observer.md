# MQTT reporting and configuration on ThinkNode M7

The M7 repeater, room server and dedicated receive-only observer can report
mesh traffic to MQTT brokers. Reporting starts off on all three roles.
Use the [M7 repeater guide](thinknode_m7.md) for repeater installation and
[installation guidance](installation.md) for other roles. Configure and check
reporting through the USB **Console** in
[MeshCore Flasher](https://flasher.meshcore.io/).

The observer never transmits over LoRa. Check its role and applied radio
profile with `get role` and `get radio`. If the profile must change, use
`set radio <MHz>,<kHz>,<SF>,<CR>` and reboot. Check `stats-packets` during
known nearby traffic before using broker receipt to assess RF reception.

## Reporting and privacy

MQTT cannot inject broker traffic into the mesh or authorize LoRa
transmission. Packet reports include the full received frame in hex even
when separate raw reports are off. Reports identify your device and may
expose scope names. Check the
[MQTT security guidance](../SECURITY.md#mqtt-security) before choosing a broker.

## Connect a broker

Keep the working radio profile on a repeater or room. Verify local reception
on an observer. Connect Ethernet with DHCP, DNS and network time. Mesh time is
separate. Disconnect Repeater Setup before using the USB **Console**.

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

For a device in a participating region, the `meshtexas` TLS preset and `AUS`
region are one optional example. Choose a free slot from 1 through 6, then
replace `1` below if needed. This changes no LoRa setting or role. Follow the
[broker connection checks](#connect-a-broker) and confirm receipt with the
broker before relying on reports.

```text
set mqtt1.preset meshtexas
set mqtt1.iata AUS
mqtt save
```

## Broker settings

All six slots start disabled. These settings apply to M7 repeaters, room
servers and dedicated observers. `set` changes a draft. `mqtt save`
validates, persists to NVS and applies it without a restart. `mqtt discard`
cancels unsaved changes. Configuration is bound to the radio identity.
Changing a preset clears the previous endpoint, login and custom topic, but
keeps report policy and region overrides.

| USB command | Accepted value and effect | Fresh default |
| --- | --- | --- |
| `set mqttN.preset <name>` | A listed preset, `custom` or `none`. | `none` |
| `set mqtt.iata <code>` | Up to 12 letters, digits, underscores or hyphens. Stored in uppercase. | Empty |
| `set mqttN.iata <code>` | Slot override with the same limits. | Empty, uses shared region |
| `set mqttN.server <URI>` | Custom endpoint up to 114 bytes. `mqtts://` or `wss://` uses TLS. `mqtt://` or `ws://` is plaintext. A change clears login fields. | Empty |
| `set mqttN.audience <value>` | Custom TLS signed-login audience up to 95 bytes. A change clears username and password. | Empty |
| `set mqttN.username <value>` | Username up to 67 bytes. | Empty |
| `set mqttN.password <value>` | Password up to 96 bytes. | Empty |
| `set mqttN.token <value>` | MeshRank token up to 96 letters, digits, underscores or hyphens. MeshRank requires it and disables separate raw reports. | Empty |
| `set mqtt.owner <public-key>` | Optional 64-digit hex owner key for signed login. | Empty |
| `set mqtt.email <value>` | Optional owner email up to 64 bytes. | Empty |

Enter a region before saving an enabled broker, except for MeshRank or
a custom topic without `{iata}`. Password-based logins require both fields
unless the preset uses the public key as the username.

### Preset endpoints

Use `get mqtt.presets` to list names. The TLS presets check certificate dates,
hostname and trust chain. Plaintext presets and custom plaintext endpoints
send traffic and credentials without TLS.

Signed presets use the broker hostname as the token audience and
`v1_<public-key>` as the username. A signed token starts at 24 hours,
or 55 minutes for Waev. Each higher slot subtracts five minutes, or
165 seconds for Waev. The device renews a 24-hour token five minutes
before expiry. Waev gets a new token on reconnect. The MeshRank token
appears in its topic and is configured separately. The table's neighbor
column applies when both neighbor settings are `auto`.

| Preset | URI | Login | Retained status and neighbors | Keepalive (seconds) | Auto neighbors |
| --- | --- | --- | --- | --- | --- |
| `none` | Disabled | None | Off | N/A | Off |
| `custom` | Configured URI | Signed over TLS, username and password, or anonymous | Off | 45 | Off |
| `analyzer-us` | `wss://mqtt-us-v1.letsmesh.net:443/mqtt` | Signed | On | 55 | Off |
| `analyzer-eu` | `wss://mqtt-eu-v1.letsmesh.net:443/mqtt` | Signed | On | 55 | Off |
| `meshtexas` | `wss://mqtt.meshtexas.org:443/mqtt` | Signed | On | 55 | Off |
| `meshmapper` | `wss://mqtt.meshmapper.net:443/mqtt` | Signed | On | 55 | On |
| `meshrank` | `mqtts://meshrank.net:8883` | Anonymous | Off | 45 | Off |
| `waev` | `wss://mqtt.waev.app:443/mqtt` | Signed | Off | 55 | Off |
| `nz-analyzer` | `wss://meshcore-mqtt-1.baird.io:443` | Signed | On | 55 | Off |
| `meshomatic` | `wss://us-east.meshomatic.net:443/mqtt` | Signed | On | 55 | Off |
| `cascadiamesh` | `wss://mqtt-v1.cascadiamesh.org:443/mqtt` | Signed | On | 55 | On |
| `chimesh` | `wss://mqtt.chimesh.org:443` | Signed | On | 55 | On |
| `meshat.se` | `wss://meshcore-mqtt.meshat.se:443` | Signed | On | 55 | On |
| `coloradomesh` | `wss://mqtt.meshcore.coloradomesh.org:443` | Signed | On | 55 | Off |
| `dutchmeshcore-1` | `wss://collector1.dutchmeshcore.nl:443/mqtt` | Signed | On | 55 | Off |
| `dutchmeshcore-2` | `wss://collector2.dutchmeshcore.nl:443/mqtt` | Signed | On | 55 | Off |
| `meshcore-ca-1` | `wss://mqtt1.meshcore.ca:443/mqtt` | Signed | On | 55 | Off |
| `meshcore-ca-2` | `wss://mqtt2.meshcore.ca:443/mqtt` | Signed | On | 55 | Off |
| `meshcore-fi` | `wss://mc-mqtt.meshcore.fi:443/` | Signed | On | 55 | Off |
| `okimesh-1` | `wss://mqtt1.okimesh.org:9002/mqtt` | Signed | On | 55 | Off |
| `okimesh-2` | `wss://mqtt2.okimesh.org:9002/mqtt` | Signed | On | 55 | Off |
| `inwmesh` | `mqtts://scope.inwmesh.org:8883` | Username and password | On | 55 | Off |
| `bostonmesh` | `wss://mqttmc01.bostonme.sh:443/mqtt` | Signed | On | 55 | Off |
| `rflab` | `wss://mqtt.rflab.io:443` | Signed | On | 55 | On |
| `ipnt.uk` | `wss://mqtt.ipnt.uk:443` | Signed | On | 55 | Off |
| `flmesh` | `wss://mcmqtt.jntconnections.com:443` | Signed | On | 55 | Off |
| `corecomms` | `wss://mqtt.corecomms.net:443/mqtt` | Signed | On | 55 | Off |
| `wcmesh` | `wss://mqtt.wcmesh.com:443` | Signed | On | 55 | Off |
| `atvirastinklas` | `wss://mqtt-mc.atvirastinklas.lt:443` | Signed | On | 55 | Off |
| `gomesh` | `wss://mqtt.gomesh.dev:443` | Signed | On | 55 | Off |
| `idahomesh` | `wss://mqtt.idahomesh.org:443/mqtt` | Signed | On | 55 | Off |
| `ntxmesh` | `wss://ntxmesh.dhovin.me:8883` | Signed | On | 55 | Off |
| `bsmesh` | `wss://mqtt.bsmesh.de:8885` | Signed | On | 55 | Off |
| `marwoj` | `mqtts://mqtt.marwoj.net:8883` | Username and password | On | 55 | Off |
| `sacmesh` | `wss://mqtt.sacmesh.org:443/` | Signed | On | 55 | Off |
| `upstatemesh` | `wss://mqtt.upst8me.sh:443/mqtt` | Signed | On | 55 | Off |
| `comchan` | `wss://obs.comchan.net:443/` | Signed | On | 55 | On |
| `virginiamesh` | `wss://mqtt.virginiamesh.com:8883` | Anonymous | On | 55 | On |
| `meshcore-analyzer-eu` | `wss://mqtt.meshcore-analyzer.eu:443` | Signed | On | 55 | Off |
| `nodakmesh` | `wss://mqtt.nodakmesh.org:443` | Signed | On | 55 | Off |
| `westmichmesh` | `wss://mqtt.westmichmesh.org:443` | Signed | On | 55 | Off |
| `meshsonar` | `wss://mqtt.meshsonar.com:443/mqtt` | Signed | On | 55 | Off |
| `tennmesh` | `mqtt://mqtt.tennmesh.com:1883` | Username and password | On | 55 | Off |
| `nashmesh` | `mqtt://mqtt.nashme.sh:1883` | Username and password | On | 55 | Off |
| `ctmesh` | `mqtt://mqtt.ctmesh.org:1883` | Username and password | On | 60 | Off |
| `eastidahomesh` | `mqtt://live.eastidahomesh.com:1883` | Anonymous | On | 55 | Off |
| `mesh-chaun14` | `mqtt://mqtt.mesh.chaun14.fr:1884` | Public key and password | On | 60 | Off |

## Reports and payloads

These report settings use the same draft and `mqtt save` behavior on all three
M7 roles, except that observers accept only `off` for transmitted reports.

| USB command | Accepted value and effect | Fresh default |
| --- | --- | --- |
| `set mqttN.filter <types>` | `all`, `none`, empty for all, or comma-separated payload numbers 0 to 15 or names `req`, `response`, `txt_msg`, `ack`, `advert`, `grp_txt`, `grp_data`, `anon_req`, `path`, `trace`, `multipart`, `control` and `raw_custom`. | `all` |
| `set mqttN.rx on\|off` | Enable or disable received reports. | `on` |
| `set mqttN.tx off\|advert\|on` | `advert` reports only this node's transmitted adverts. `on` reports matching transmitted packets. Observers accept only `off`. | Repeater: `advert`. Room and observer: `off`. |
| `set mqttN.packets on\|off` | Enable or disable packet reports. | `on` |
| `set mqttN.raw on\|off` | Enable or disable separate raw reports. | `off` |
| `set mqttN.topic <pattern>` | Custom preset only, up to 95 bytes. Supports `{iata}`, `{device}`, `{token}` and `{type}`. Expanded topics allow up to 255 bytes and no MQTT wildcards. | Empty, uses the preset topic |
| `set mqtt.origin <name>` | Override node name with up to 31 bytes. Empty restores the boot-time name. | Boot-time node name |
| `set mqtt.interval <minutes>` | Status interval from 1 to 60 minutes. | 5 minutes |
| `set mqtt.ntp <hostname>` | Nonempty primary network time host up to 95 bytes. Network time serves MQTT and TLS, not mesh time. | `time.cloudflare.com` |
| `set mqtt.neighbors <mode>`, `set mqttN.neighbors <mode>` | `auto`, `on` or `off`. With both on `auto`, use the preset choice. | Both `auto` |
| `set mqtt.neighbors.interval <hours>` | Snapshot interval from 12 to 336 hours. | 24 hours |

Started broker slots have separate eight-capture queues. On overflow, the
oldest capture is discarded. Captures older than 45 seconds are dropped
before publication. Local publication counts measure entries accepted for
sending. Check receipt at the broker.

Topics normally start with `meshcore/<region>/<public-key>/`. MeshRank
uses `meshrank/uplink/<token>/<public-key>/`. The MQTT 3.1.1 client uses QoS 1
for status and the offline will. Packet, raw and neighbor reports use QoS 0.
Each broker has an 8 KiB send outbox. A report is dropped if the outbox has
no space. Failed status publication retries after 15 seconds.

Broker connections time out after 16 seconds. Retries start at 2.5 seconds,
double to a five-minute ceiling and add up to 899 ms of jitter. One TLS
handshake runs at a time. Waiting for that handshake retries after one
second. Insufficient internal heap delays a TLS attempt by 15 seconds.

The full public key identifies the node. Each slot has a stable connection
ID that survives renames and compatible updates. Status `client_version` and
signed login `client` both use `meshcore/<firmware-identifier>`.

### Passive neighbors

Some presets report directly heard repeater adverts. Each node keeps up to
20 neighbors and expires them after 96 hours. A four-entry capture queue
feeds the neighbor table and drops new candidates when full. The first
snapshot is due after one minute. Failed publication retries after one minute.
For retained neighbor topics, the next snapshot replaces previous data,
including an empty list after expiry or startup. Use `get mqtt.neighbors` to
inspect the list or `mqtt neighbors` to request a snapshot. Neighbor reporting
sends no discovery packet over LoRa.

## Wi-Fi fallback

Wi-Fi starts off. Ethernet takes priority. If no Ethernet address appears
within about 15 seconds, configured Wi-Fi can provide a fallback. Replace the
values below and save. Both interfaces use DHCP. If Ethernet acquires an
address later, it takes over and Wi-Fi stops. Ethernet startup retries every
30 seconds and Wi-Fi connection attempts are spaced one minute apart.
Changing the SSID clears the old password.

```text
set mqtt.wifi.ssid <network-name>
set mqtt.wifi.password <passphrase>
mqtt save
get mqtt.status
```

Use an SSID up to 32 bytes and an 8–63 character printable ASCII passphrase
or a 64-digit hexadecimal WPA/WPA2 key. Leave the password empty for an open
network.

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
| Rising `dropped` | A slot holds eight captures, drops the oldest when full and expires captures after 45 seconds. |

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
run `mqtt save`. A server or observer `erase` also clears all saved MQTT slots,
broker credentials and Wi-Fi fallback settings. MQTT settings apply only to
the mesh identity that saved them. A replacement identity starts with reporting
disabled and requires local configuration.

To remove shared Wi-Fi credentials after all slots stop using fallback, enter
the following separately.

```text
set mqtt.wifi.ssid
set mqtt.wifi.password
mqtt save
```
