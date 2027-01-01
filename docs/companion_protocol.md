# Companion protocol

See the [JavaScript](https://github.com/meshcore-dev/meshcore.js) and
[Python](https://github.com/meshcore-dev/meshcore_py) clients.

Frames hold up to 176 bytes including the opcode at offset zero. Parentheses
give byte counts. Use UTF-8, Unix seconds and little-endian integers except in
CayenneLPP.

## Bluetooth

1. Pair with the radio and discover the UART service.
2. Subscribe to TX notifications. Write one command per RX write, using a
   response where supported.
3. Treat each notification as one frame. A 176-byte frame needs a negotiated
   ATT MTU of at least 179 to fit in one notification.

Notification refusal retries within the current connection. Persistent
failure closes that connection. On M1, a partial notification also closes the
connection. Reconnect and start a new session. Frame queues belong to their
connection. On M7, clients without notifications enabled can read the latest
reply from the TX characteristic.

| Attribute | UUID |
| --- | --- |
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` |
| RX | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` |
| TX | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` |

## USB and TCP framing

Use USB at 115200 baud or TCP port 5000 after [USB opt-in](companion_cli.md) on
a trusted isolated network. For lengths above 176 bytes, USB discards the
declared payload and TCP closes the connection.

Prefix each frame with direction (1) and length (2). The client sends
`0x3C` and the radio sends `0x3E`. Length excludes these three bytes. Buffer
partial reads and split joined frames.

## Start a session

1. Send `0x16` and the client's protocol version (1). Read the `0x0D` device
   reply.
2. Send `0x01`, seven reserved zero bytes and an optional application name. Read
   the `0x05` self information.
3. Check the time, fetch contacts and read channel slots. Drain queued messages
   after connection and on a `0x83` notification.

Validate lengths, match replies by opcode and process notifications separately.
Serialize ambiguous requests. Restart the session after disconnect.

### Device reply (0x0D)

| Offset | Field |
| --- | --- |
| 1 | Firmware protocol level, currently 14 |
| 2 | Contact capacity divided by two |
| 3 | Channel count |
| 4 | Saved PIN (4) on Bluetooth or USB, zero on TCP |
| 8 | Build date (12) |
| 20 | Model (40) |
| 60 | First 19 characters of the firmware identifier, padded with zeros (20) |
| 80 | Repeat preference |
| 81 | Path hash mode |

### Self information (0x05)

| Offset | Field |
| --- | --- |
| 1 to 3 | Advert type, requested TX power (signed dBm), maximum TX power |
| 4 | Public key (32) |
| 36, 40 | Signed latitude and longitude in millionths of a degree (4 each) |
| 44, 45 | Multiple ACKs and location policy |
| 46 | Telemetry modes, two bits each for base, location and environment from low to high |
| 47 | Contact mode (1). Bit 0 starts clear. See `0x26`. |
| 48, 52 | Frequency in kHz and bandwidth in Hz (4 each) |
| 56, 57 | Spreading factor and coding rate |
| 58 onward | Device name |

## Common commands

| Opcode | Bytes after opcode | Reply |
| --- | --- | --- |
| `0x04` | Optional last modification time (4) | `0x02` and unfiltered count (4), `0x03` records with all `0x09` fields, then `0x04` and the next cursor (4) |
| `0x05` | None | `0x09` and device time (4) |
| `0x06` | Current or later time (4) | OK |
| `0x07` | Omit the argument or send 0 for a local advert. Send 1 for a flood using the saved default scope. | OK |
| `0x08` | Advertised name (1 or more bytes, truncated to 31) | OK |
| `0x09` | Key (32), type (1), flags (1), encoded path length (1), path (64), name (32), advert time (4), optional lat/lon (4 each) and optional modification time (4) | OK |
| `0x0B` | Frequency in kHz (4), bandwidth in Hz (4), SF (1), CR (1), optional repeat flag (1) | OK |
| `0x0C` | Signed power in dBm (1) | OK |
| `0x0D`, `0x0F` | Contact public key (32) | OK. The radio resets the path or removes the contact, respectively. |
| `0x0E` | Signed latitude and longitude in millionths of a degree (4 each). An optional four-byte altitude field is ignored. | OK |
| `0x11` | Empty for self, or a contact public key (32) | `0x0B` and up to 175 advert bytes, or error 2 if unavailable or too large |
| `0x12` | Advert bytes from `0x11`, without the `0x0B` reply code | OK when queued for processing |
| `0x14` | None | `0x0C`, battery in mV (2), used and total KiB (4 each) for the M1 contacts volume or M7 shared storage |
| `0x15` | Unsigned RX delay base (4) and airtime factor (4) in thousandths. Encoded ranges are 0 to 20000 and 0 to 999000, initially 0 and 1000. | OK |
| `0x1F` | Channel index (1) | `0x12`, index (1), name (32), secret (16) |
| `0x20` | Index (1), name (32), secret (16) | OK |
| `0x25` | PIN (4), zero or 100000 to 999999 | OK. Reboot before pairing with a changed PIN. |
| `0x26` | Contact mode (1), then optional telemetry modes (1), advert location policy (1) and extra ACKs (1). Extra ACKs accept `0` or `1`. Omit trailing settings to leave them unchanged. | OK |
| `0x28`, `0x29` | Empty to list [custom variables](companion_cli.md#radio-and-gps), or `key:value` to set one | `0x15` and comma-separated `key:value` pairs, or OK |
| `0x2B` | None | `0x17` and both `0x15` values (4 bytes each), rounded to the nearest thousandth |
| `0x32` | Contact key (32), [request subtype and data](payloads.md#requests-and-responses) without a timestamp | `0x06`, route (1), tag (4), timeout in ms (4) |
| `0x36` | Mode (1) and optional key (16). Mode 0 sets the override or clears it if the key is absent or all zeros. Mode 1 forces unscoped sends. | OK |
| `0x38` | Statistics subtype (1) | [Statistics frame](stats_binary_frames.md) |
| `0x3A` | Auto-add mask (1), optional hop limit (1) | OK |
| `0x3B` | None | `0x19`, mask (1), hop limit (1) |
| `0x3C` | None | `0x1A` and pairs of lower and upper repeat frequencies in kHz (4 each) |
| `0x3D` | Reserved zero (1), path hash mode (1) | OK. Use 0, 1 or 2 for one, two or three bytes per hop. |
| `0x3F` | Default scope name (1 to 30 bytes padded with zeros to 31) and key (16). Omit both to clear. | OK |
| `0x40` | None | `0x1C` followed by the name and key, or just `0x1C` if unset. |

Companion preferences save immediately and survive restart. The `0x36`
override affects contact and channel floods until changed or restarted.
It starts clear, with no default scope. For `0x15`, divide the encoded
airtime factor by 1000. The refill percentage is `100 / (1 + factor)`.

Profile or power changes revoke [TX permission][tx]. For `0x0B` and `0x0C`,
OK means the request was saved. Application can still be pending. Check
`get storage` for `radio pending`, `radio applied` or `radio unapplied`.
An immediate driver rejection returns error 4 and leaves TX off with the
previous configured values if saving succeeds. A save failure returns error
5. The [radio reference][profile] lists the accepted values. Repeat defaults
off and requires
433000, 869495 or 918000 kHz when enabling it with `0x0B`. Use zero for off
and a nonzero byte for on. Omitting the flag clears the repeat preference.
A text `set radio` command leaves the preference unchanged.

[tx]: radio_presets.md#enable-transmission
[profile]: radio_presets.md#choose-a-profile

Coordinates start at zero. Latitude is limited to ±90000000 and longitude
to ±180000000. A GPS fix can replace coordinates set with `0x0E`. Saving
preferences also saves the current coordinates.

For each `0x26` telemetry field, use 0 to deny access (default), 1 for
contacts with the corresponding flag or 2 for everyone. Replies require
base permission. GPS telemetry also requires GPS on.
The location policy starts at 0 (omit). Set it to 1 to share coordinates in
adverts and exported self contact cards. The local self-information response
includes current coordinates. Contact flags use bit 0 for favorites and bits
1 through 3 to permit base, location and environment telemetry respectively.
Bit 4 permits remote CLI commands from that contact. TX authorization
still requires local USB.

Contact mode uses bit 0. Mode `0` means Auto Add All (default). Mode `1`
with mask `0` means Off. The mask starts at zero. Bits 1 to 4 select chat,
repeater, room and sensor respectively. Bit 0 permits overwriting the oldest
non-favorite. The [hop limit](companion_cli.md#auto-add-contacts) applies
in both modes. Values above 64 are capped at 64. Omitting the limit
preserves it.

Sending `0x33` followed by ASCII `reset` erases companion storage and
restarts the device.

For `0x32`, wait for `0x8C`, a reserved byte, the matching tag (4) and the
response. Sending another request replaces the pending one.

M1 caches adverts up to 166 bytes. M7 can cache larger adverts, but `0x11`
returns error 2 if the advert exceeds 175 bytes.

After `0x12` returns OK, auto-add rules or a full contact list can still
prevent insertion. To confirm a new contact, request `0x04` without a cursor
and check the returned records for its full public key.

Private key export (`0x17`) and import (`0x18` with 64 key bytes) return
`0x0F` (disabled). Use [identity commands over USB](installation.md#identity-backup).

Temporary peers used for anonymous requests do not appear in contact sync.
Use a nonzero contact type with `0x09` to save a peer in an ordinary slot.
Omitted coordinates default to zero on a new contact and remain unchanged on
updates. Contact edits return OK when applied in RAM. Check `get storage` for
`contacts saved` before restarting. A deletion during sync can reduce the number
of records sent. Read through the end frame. Incremental sync includes the
cursor second. A cursor ahead of the device clock triggers a full sync.
Merge by full public key and retain the end cursor even when records repeat.
Last-heard times update in RAM and ride with the next scheduled
contact save. They never schedule a save alone.

## Console commands

Send `0x42` and at least two bytes of [command text](companion_cli.md) without a
terminator. The reply begins with `0x1D` followed by text. An optional
two-character tag followed by a vertical bar is echoed in the reply.

**If disabling TX fails, an old grant may return after restart.**
[Check the text reply](radio_presets.md#stop-transmitting).

On USB companions, check `get radio`, `get tx` and `get lora.tx` before
confirmation. Append the ASCII text to each prefix.

| USB prefix in hex | ASCII command |
| --- | --- |
| `3C 0C 00 42` | `get lora.tx` |
| `3C 10 00 42` | `lora tx confirm` |
| `3C 0C 00 42` | `lora tx off` |

Bluetooth and TCP cannot change permission. Other companion builds use the
separate USB text console.

## Channels

1. Read slots from zero through the reported count minus one. Slot 0 starts with
   Public and can be overwritten.
2. Choose an empty slot for a new channel. Write a name of up to 31 UTF-8 bytes
   padded with zeros to 32 bytes and a 16-byte key. A 32-byte key is rejected.
3. To clear a slot, write an empty name and all-zero key. Protect channel
   replies and [QR codes](qr_codes.md) because they contain the key.

Public uses `8b3387e9c5cdea6ac9e5edbaa115cd72`. Hashtag channels use the first
16 bytes of SHA-256 of the name including the leading `#`. Anyone who guesses
the name can join. For a private channel, use a random 16-byte key shared only
with participants.

## Send a message

| Opcode | Fields after opcode | Reply |
| --- | --- | --- |
| `0x02` | Text type (1), attempt (1), timestamp (4), recipient key prefix (6), text | `0x06` |
| `0x03` | Zero (1), channel index (1), timestamp (4), text | OK |
| `0x3E` | Channel index (1), encoded path length (1), path, [application type](payloads.md#group-data-types) (2), data | OK |

Direct sends accept [text types](payloads.md#direct-text) 0, 1 and 3. Limit
text to 1 to 160 bytes, or 158 bytes for plain text with an attempt above 3.
The `0x06` reply gives the route (1, zero for direct or one for flood),
expected ACK (4) and suggested timeout in milliseconds (4). Match a later
`0x82` notification by ACK (4), followed by round-trip milliseconds (4).
For CLI messages the radio supplies the timestamp and expects no ACK.
Limit plain room posts to 1 through 151 bytes of complete UTF-8 text.
The companion rejects longer posts to known rooms before transmission.
Start a room post at attempt zero. The companion timestamps new posts with
the same clock it uses for login. To retry, increment the attempt and keep
the app timestamp and text unchanged. The companion reuses the post time
while the matching send is among the last eight plain messages in the
session. Otherwise it uses the app timestamp.

Channel text includes the name and `: ` separator on air. The combined limit is
160 bytes. Excess text is truncated at a complete UTF-8 character. A
successful command alone cannot establish delivery.

For datagrams, use `0xFF` to flood without path bytes or supply an
[encoded path](packet_format.md#routes-and-paths). Limit payloads to 165 bytes
within the frame limit.

## Receive messages

Send `0x0A` once per message until the reply opcode is `0x0A`. For replies
`0x10`, `0x11` and `0x1B`, read signed SNR (1) and skip two reserved bytes after
the opcode. Divide SNR by four for dB. Then read the fields below.

| Reply | Fields |
| --- | --- |
| `0x07` or `0x10` | Contact key prefix (6), path length (1), text type (1), timestamp (4), sender prefix (4) only for type 2, text |
| `0x08` or `0x11` | Channel index (1), path length (1), text type (1), timestamp (4), text |
| `0x1B` | Channel index (1), path length (1), application type (2), data length (1), data |

Path length `0xFF` means direct. Other values describe floods. No path bytes
follow. Notifications include adverts (`0x80`) and RF logs (`0x88`).

A radio ACK for a room push confirms inbox acceptance. After a successful
login, the companion can repeat one ACK for a matching retained post that
reaches it again. Relays still suppress duplicate frames.

For BLE notifications, the companion waits for the stack to accept the
whole reply on the same connection. USB counts bytes written, including
retries of the unwritten suffix. TCP requires the full header and payload
on the original connection. A failed reply stays at the inbox head.

On M7, polling advances the room cursor when the reply is queued. Read the
whole reply before fetching the next message. A later reply can replace an
unread or partial one. Use notifications for confirmed stack handoff.

None of these signals proves app receipt. The cursor saves with contact
changes. Use `get storage` to check the save status. After a restart,
a password login with cursor zero can replay posts the room still holds.
A passwordless zero preserves the room's existing cursor.

## Command results

Replies start with `0x00` for OK or `0x01` for errors followed by an optional
code.

| Code | Meaning |
| --- | --- |
| 1 | Unsupported command |
| 2 | Missing contact or channel |
| 3 | Full queue or table |
| 4 | Invalid state, including send requests with TX disabled |
| 5 | Storage failure |
| 6 | Invalid argument or length |
