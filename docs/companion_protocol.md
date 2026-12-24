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

On M1, a smaller negotiated MTU can split a reply across notifications that
clients may read as separate frames. On M7, a refused notification can consume
a queued reply even when the frame fits the negotiated MTU.

| Attribute | UUID |
| --- | --- |
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` |
| RX | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` |
| TX | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` |

## USB and TCP framing

Use USB at 115200 baud or TCP port 5000 after [USB opt-in](companion_cli.md) on
a trusted isolated network. USB discards the entire declared payload above 176
bytes. Prefix each frame with direction (1) and length (2). The client sends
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
| 1 to 3 | Advert type, signed TX power, maximum TX power |
| 4 | Public key (32) |
| 36, 40 | Signed latitude and longitude in millionths of a degree (4 each) |
| 44, 45 | Multiple ACKs and location policy |
| 46 | Telemetry modes, two bits each for base, location and environment from low to high |
| 47 | Contact mode (1). Bit 0 clear by default. See `0x26`. |
| 48, 52 | Frequency in kHz and bandwidth in Hz (4 each) |
| 56, 57 | Spreading factor and coding rate |
| 58 onward | Device name |

## Common commands

| Opcode | Bytes after opcode | Reply |
| --- | --- | --- |
| `0x04` | Optional last modification time (4) | `0x02` and total count (4), contact records `0x03`, then `0x04` |
| `0x05` | None | `0x09` and device time (4) |
| `0x06` | Current or later time (4) | OK |
| `0x0B` | Frequency in kHz (4), bandwidth in Hz (4), SF (1), CR (1), optional repeat flag (1) | OK |
| `0x0C` | Signed power in dBm (1) | OK |
| `0x14` | None | `0x0C`, battery in mV (2), used and total storage in KB (4 each) |
| `0x1F` | Channel index (1) | `0x12`, index (1), name (32), secret (16) |
| `0x20` | Index (1), name (32), secret (16) | OK |
| `0x26` | Contact mode (1). Send `0` for all or `1` for selected types. Omit trailing settings to leave them unchanged. | OK |
| `0x38` | Statistics subtype (1) | [Statistics frame](stats_binary_frames.md) |
| `0x3A` | Auto-add mask (1), optional hop limit (1) | OK |
| `0x3B` | None | `0x19`, mask (1), hop limit (1) |

Profile changes revoke [TX permission](radio_presets.md#enable-transmission). OK
means the settings were saved. The radio can finish applying them after a
pending packet. Check `get storage` for `radio applied`. Immediate driver
rejection returns error 4 and leaves TX off. Repeat defaults off and requires
433000, 869495 or 918000 kHz.

Mode `0` means Auto Add All (default). Mode `1` with mask `0` means Off. Mask
bits 1 to 4 select chat, repeater, room and sensor respectively. Bit 0 permits
overwriting the oldest non-favorite. The hop limit applies in both modes. Zero
means unlimited (default), 1 means direct and values 2 to 64 allow up to the
value minus one hops. Both setters save immediately.

Contact edits return OK when applied in RAM. Check `get storage` for
`contacts saved` before restarting. A deletion during sync can reduce the number
of records sent. Read through the end frame. Incremental sync includes the
cursor second. Merge by full public key and retain the end cursor even when
records repeat. Last-heard times update in RAM and ride with the next scheduled
contact save. They never schedule a save alone.

## Console commands

Send `0x42` and at least two bytes of [command text](companion_cli.md) without a
terminator. The reply begins with `0x1D` followed by text. An optional
two-character tag followed by a vertical bar is echoed in the reply.

**If both off saves fail, an old permission may return after restart.**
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

Direct sends accept [text types](payloads.md#direct-text) 0, 1 and 3. The `0x06`
reply gives route (1, zero direct or one flood), expected ACK (4) and suggested
timeout in milliseconds (4). Match a later `0x82` notification by ACK (4),
followed by round-trip milliseconds (4). CLI messages expect no ACK.

Channel text includes the name and `: ` separator on air. The combined limit is
160 bytes. Excess text is truncated. A successful command alone cannot establish
delivery.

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
