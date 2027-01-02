# MQTT reporting and configuration on ThinkNode M7

M7 repeaters, room servers and receive-only observers can report mesh traffic
to MQTT brokers. Reporting starts off on a fresh device. Follow the
[M7 repeater guide](thinknode_m7.md) or
[choose another target](installation.md#choose-a-target). Configure MQTT
through the USB **Console** in [MeshCore Flasher](https://flasher.meshcore.io/).

## Observer controls

The observer never transmits over LoRa. Check `get role` and `get radio`.
The latter shows the configured profile. Reboot after `set radio` or
`set freq` and check `stats-packets` during known nearby traffic.

Use the [server commands](cli_commands.md) for the node name, clock, regions
and power saving. The observer shares the M7 repeater's receive defaults and
limits for `radio`, `freq`, `tempradio`, `radio.rxgain`, `int.thresh` and
`agc.reset.interval`. The saved `tx` setting uses the same M7 range and
default but has no effect on the observer. Forwarding and advert timers
stay off. Use [passive neighbors](#passive-neighbors) for nearby repeaters.

## Reporting and privacy

MQTT cannot inject broker traffic into the mesh or authorize LoRa
transmission. Packet reports include the full received frame in hex even
when separate raw reports are off. Reports identify your device and may
expose scope names. Check the
[MQTT security guidance](../SECURITY.md#mqtt-security) before choosing a broker.

## Connect a broker

**Keep a reused M7 offline before power-up.** Disconnect Ethernet and
prevent access to saved Wi-Fi networks. Saved slots can resume reporting
across role changes, even with LoRa TX off. Disconnect Repeater Setup and
check the following over USB in **Console**.

```text
get role
get public.key
get mqtt.presets
get mqtt.status
```

[Disable unwanted slots](#stop-reporting) before connecting Ethernet with
DHCP, DNS and network time or configuring [Wi-Fi fallback](#wi-fi-fallback).
All brokers require network time, including plaintext brokers.

Choose a free slot from 1 through 6. Substitute its number for `1` below.
Select a signed TLS preset and a [region code][topics]. The region selects
MQTT topics independently of the radio profile. Available memory limits
how many TLS slots can connect at once.

```text
set mqtt1.preset <signed-TLS-preset>
set mqtt1.iata <REGION>
mqtt save
```

Expect `Saved and applied` or a reply that the capture policy is applying.
Run `get mqtt.status` and `get mqtt1.diag`.
Look for `time=synced` and `state=connected`, then
[check delivery](#check-the-connection).

[topics]: #broker-settings

## Broker settings

Replace `N` with the slot number. Settings without a number apply to all
slots. Each `set` edits a draft. Use `mqtt save` to validate all slots, save
to NVS and apply without restarting. Use `mqtt discard` to cancel unsaved
changes. Status marks pending edits `unsaved`. It omits destinations and
effective per-slot filters. If unsure about a slot, stay offline, run
`set mqttN.preset none` and save before connecting.

Settings belong to the radio identity and can carry over between M7 server
roles. A new identity starts with reporting off. Changing a preset clears the
endpoint, audience, username, password, token and custom topic while keeping
report settings and the region override. Omit the value to clear optional text
fields where supported.

| USB command | Accepted value and effect | Factory default |
| --- | --- | --- |
| `set mqttN.preset <name>` | Choose a listed preset, `custom` or `none`. | `none` |
| `set mqtt.iata <code>` | Use up to 12 letters, digits, underscores or hyphens. The device stores letters in uppercase. | Empty |
| `set mqttN.iata <code>` | Override the shared code using the same limits. | Empty, uses shared region |
| `set mqttN.server <URI>` | Supply a custom URI up to 114 bytes with a host and no spaces, `@`, `#` or backslashes. Use `mqtts://` or `wss://` for TLS. `mqtt://` and `ws://` are plaintext. Changing it clears the audience, credentials and token. | Empty |
| `set mqttN.audience <value>` | Set the audience for a custom signed TLS login using up to 95 bytes. Changing it clears the username and password. | Empty |
| `set mqttN.username <value>` | Supply a username of up to 67 bytes. | Empty |
| `set mqttN.password <value>` | Supply a password of up to 96 bytes. | Empty |
| `set mqttN.token <value>` | Use up to 96 UTF-8 bytes without MQTT wildcards for MeshRank or a custom `{token}`. MeshRank requires a token and `raw off` before saving. | Empty |
| `set mqtt.owner <public-key>` | Optionally include a 64-digit hex owner key in signed logins. | Empty |
| `set mqtt.email <value>` | Optionally supply an owner email address of up to 64 bytes. | Empty |

Standard MeshCore topics require three ASCII letters or digits. The code
`XXX` is reserved. If a slot override is empty, reserved or invalid for a
standard topic, the slot uses the shared code. Saving fails if neither works.
Custom `{iata}` uses the same slot check and falls back to the shared value,
which may be empty. Other templates and MeshRank need no region.

For a custom broker, set the server first. Set an audience for signed TLS
login, supply a username with an optional password, or leave all three
empty for anonymous access. Password presets require both fields unless the
preset uses the public key as the username.

### Preset endpoints

Use `get mqtt.presets` to list names. The TLS presets check certificate dates,
hostname and trust chain. Plaintext presets and custom plaintext endpoints
send traffic and credentials without TLS.

Signed presets use the broker hostname as the token audience and
`v1_<public-key>` as the username. A signed token starts at 24 hours,
or 55 minutes for Waev. Each higher slot subtracts five minutes, or
165 seconds for Waev. The device renews a 24-hour token five minutes
before expiry. Waev gets a new token on reconnect. The MeshRank token
appears in its topic and is configured separately. The last column applies
when both neighbor settings are `auto`.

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
| `marwoj` | `mqtts://mqtt.marwoj.net:8883` | Signed | On | 55 | Off |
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

| USB command | Accepted value and effect | Factory default |
| --- | --- | --- |
| `set mqttN.filter <types>` | Choose `all` (also empty), `none` or a comma-separated list of payload numbers from 0 to 15 or names `req`, `response`, `txt_msg`, `ack`, `advert`, `grp_txt`, `grp_data`, `anon_req`, `path`, `trace`, `multipart`, `control` and `raw_custom`. | `all` |
| `set mqttN.rx on\|off` | Enable or disable received reports. | `on` |
| `set mqttN.tx off\|advert\|on` | `advert` reports only this node's transmitted adverts. `on` reports matching transmitted packets. Observers accept only `off`. | `advert` for repeaters, `off` for rooms and observers |
| `set mqttN.packets on\|off` | Enable or disable packet reports. | `on` |
| `set mqttN.raw on\|off` | Enable or disable separate raw reports. | `off` |
| `set mqttN.topic <pattern>` | For the custom preset, supply up to 95 bytes. Use `{iata}`, `{device}`, `{token}` and `{type}`. Other braces are literal. Expanded topics require 1 to 255 UTF-8 bytes without MQTT wildcards. | Empty, uses the preset topic |
| `set mqtt.origin <name>` | Override node name with up to 31 bytes. Empty restores the boot-time name. | Boot-time node name |
| `set mqtt.status on\|off` | Enable or disable online status and offline wills for all slots. Saving a change reconnects active slots. | `on` |
| `set mqtt.interval <minutes>` | Send status every 1 to 60 minutes. | 5 minutes |
| `set mqtt.ntp <hostname>` | Specify a nonempty primary time host of up to 95 bytes. Network time serves MQTT and TLS. The mesh clock is independent. | `time.cloudflare.com` |
| `set mqtt.neighbors <mode>`, `set mqttN.neighbors <mode>` | Choose `auto`, `on` or `off`. Either `off` overrides `on`. Two `auto` values select the preset choice. | Both `auto` |
| `set mqtt.neighbors.interval <hours>` | Send snapshots every 12 to 336 hours. | 24 hours |

RX, TX and payload filters apply to packet and raw reports. Status and
passive neighbors have separate controls. A change to the destination,
credentials, origin, owner, email or packet selection discards affected
queued captures and retires the affected broker's old outbox. Turning off
status or neighbor reports alone keeps permitted captures queued. Each
affected slot reconnects and loses all unsent reports in its outbox.
Wait for `Capture policy applying` to clear in `get mqtt.status`.

Network time tries the primary for 30 seconds before trying `time.google.com`
for 30 seconds. If Google is the primary, Cloudflare is the fallback. Each
round starts with the primary, one hour after success or five minutes after
both attempts fail.

If the save reports unavailable resources, the settings are still stored.
`get mqtt.status` shows `allocation=retrying` while a worker or queue is
missing. Retries start after five seconds and double up to one minute.
Running slots continue to operate.

Each active slot queues eight captures. A full queue drops the oldest.
Captures expire after 45 seconds.

The `radio` field in packet reports gives the profile used for that packet
as frequency in MHz, bandwidth in kHz, spreading factor and coding rate
denominator.

Standard topics use `meshcore/<region>/<public-key>/<type>`. MeshRank uses
`meshrank/uplink/<token>/<public-key>/<type>`. In custom topics, `{device}`
is the public key and `{type}` is `status`, `packets`, `raw` or `neighbors`.

The MQTT 3.1.1 client uses QoS 1 for status and the offline will.
Packet, raw and neighbor reports use QoS 0.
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
including an empty list after expiry or startup. Use `get mqtt.neighbors`
to check capture status, the count and any truncation. Use `mqtt neighbors`
to request a snapshot. This sends no discovery packet over LoRa.

## Wi-Fi fallback

Wi-Fi starts off with no saved credentials. Ethernet takes priority.
With a broker configured, Wi-Fi can take over if Ethernet has no address
after about 15 seconds. Both default to DHCP. If Ethernet gets an address,
Wi-Fi stops. Ethernet startup retries every 30 seconds. Wi-Fi retries
every minute. Changing the SSID clears the old password.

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

`get mqtt.status` and `get mqtt.stats` show the link, network time and all
slots. Use `clock` for the separate mesh clock. Check `stats-packets` and
`get radio.health` for RF reception.

`get mqttN.diag` shows one slot. Its `published` count advances once per
capture when the device accepts at least one packet or raw report for
sending. Confirm receipt at the broker.

| Symptom | Check |
| --- | --- |
| `link=down` | Check the cable, DHCP and fallback credentials. |
| `time=waiting` | Check DNS and network time. |
| `state=retrying` | Verify the endpoint, registration, credentials and TLS trust. |
| `state=unavailable` | Check free memory and active slots. |
| Rising `dropped` | Check for an overloaded queue, expired captures or a full outbox. |

## Stop reporting

Set the preset to `none` for each slot you want to stop, then run `mqtt save`.
Check `get mqtt.status` for `state=off` and wait until
`Capture policy applying` clears. That message tracks retirement of the old
outbox. Reports already sent can remain at the broker. To stop slot 1, use
these commands. Other slots and shared Wi-Fi credentials keep their settings.

```text
set mqtt1.preset none
mqtt save
get mqtt.status
```

To stop all reporting, disable every active slot. To remove the shared
fallback credentials, enter `set mqtt.wifi.ssid` and `set mqtt.wifi.password`
without values, then run `mqtt save`. A server or observer
[erase](radio_presets.md#what-a-reset-removes) also clears MQTT settings.
