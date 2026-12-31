# Radio payload layouts

Use the type in the [packet header](packet_format.md#payload-types). Numbers in
parentheses are byte counts. Integers are little-endian except for
CayenneLPP values, which are big-endian. Times are Unix seconds unless a
field specifies a duration. A node hash here is the first byte of its public
key.

## Advertisements

Read the public key (32), timestamp (4), Ed25519 signature (64) and optional
application data. The signature covers the key, timestamp and application data.

The first application byte holds the role in its low four bits. Values 1 through
4 identify a companion, repeater, room server and sensor respectively. Read
optional fields in flag order.

| Flag | Field |
| --- | --- |
| `0x10` | Latitude and longitude, two signed 32-bit integers in millionths of a degree |
| `0x20` | Feature 1 (2) |
| `0x40` | Feature 2 (2) |
| `0x80` | Node name in the remaining bytes |

## Encrypted messages

Each prefix below ends with a two-byte message authentication code (MAC). The
remaining bytes are ciphertext. The following sections describe the decrypted
fields.

| Type | Prefix |
| --- | --- |
| Request, response, direct text or returned path | Destination hash (1), source hash (1), MAC (2) |
| Anonymous request | Destination hash (1), sender public key (32), MAC (2) |
| Group text or data | First byte of SHA-256 of the channel key (1), MAC (2) |

### Direct text

Read the timestamp (4), flags (1) and text. The low two flag bits encode the
attempt modulo four. Plain text attempts 4 through 254 append a zero byte
and the full attempt byte after the text. Room pushes use the same suffix
after all four flag values have been sent. The signed post ACK excludes
the suffix. The high six flag bits select the text type.

| Type | Content |
| --- | --- |
| 0 | Plain text |
| 1 | CLI command or reply |
| 2 | Sender key prefix (4), then text |
| 3 | Explicit CLI command |

### Requests and responses

A request starts with the timestamp (4) and subtype (1). Responses depend on the
request and role. Server replies commonly echo the timestamp as a tag before the
result.

| Subtype | Request | Request data or result |
| --- | --- | --- |
| `0x01` | Repeater or room status | Read battery voltage, airtime, uptime and role-specific counters. |
| `0x02` | Direct room keepalive | Optionally send the last received post timestamp (4). With a known return path the room replies with an ACK (4) and the unsynced post count (1). |
| `0x03` | Telemetry | Send an inverse permission mask (1). Zero requests all permitted readings. Bits 0, 1 and 2 exclude base, location and environment respectively on companions. |
| `0x04` | M1 sensor battery history | You need read-only access or higher. Send start and end ages in seconds (4 each), then two zero bytes. Samples satisfy `end ≤ age < start`. The reply gives the tag and current time (4 each). If samples exist, channel (1), type (1) and minimum, maximum and mean voltage in centivolts (2 each) follow. |
| `0x05` | Access list | Administrators send two reserved zero bytes. Each returned entry has a public key prefix (6) and permissions (1). The list may be partial. Rooms return only administrators. |
| `0x06` | Repeater neighbors | Send version 0 (1), count (1), offset (2), sort order (1), key prefix length up to 32 bytes (1) and a random tag (4). |
| `0x07` | Repeater owner info | The firmware identifier, node name, two line feeds and owner text share 156 bytes for direct requests or 157 minus the path byte count for floods. The owner text ends at a complete UTF-8 character. The repeater skips the response if the first two fields and line feeds do not fit. |
| `0x08` | Subscribe to telemetry | Send a push tag (4), timeout in seconds (2), reserved zero (1), length (1) and 3 to 14 bytes of change thresholds. |
| `0x09` | Unsubscribe | Send no additional fields. |

On GPS-equipped M1 repeaters, a read-only or higher `0x03` request includes
the current sensor coordinates when GPS is on and mask bit 1 is clear.
Guests receive only base telemetry. A fresh fix is not required.

For `0x06`, use 0 for newest first, 1 for oldest, 2 for strongest or 3 for
weakest. After the timestamp tag, read the total and returned counts (2 each).
Each entry has the requested key prefix, seconds since reception (4) and
signed SNR multiplied by four (1). The age uses uptime, independently of
the mesh clock. A long return path can reduce the page size. Advance the
offset by the returned count.

#### Telemetry subscriptions

Repeaters and M1 sensors accept `0x08` and `0x09` with read-only access or
higher. Subscriptions start empty and clear on restart. Use a matching named
scope or configure a [default scope](cli_commands.md#flood-regions).
Repeaters cap the timeout at 3600 seconds. Sensors accept up to 65535 seconds.
After the tag, read the applied timeout (2), two reserved bytes and the scope
name. A zero timeout gives no active interval.

Use complete CayenneLPP records with channel, type and threshold. Scalar
values use up to four bytes. Humidity thresholds use two bytes in tenths
of a percent, while samples use one byte in half-percent steps. The node
checks every 60 seconds and reports changes that exceed a threshold.
Set zero to report any change in the encoded reading.
Repeater updates send the full sample, including GPS when enabled, even
for a read-only subscriber monitoring another reading.

M1 sensors accept an 11-byte GPS record. After the channel and type, send
an unsigned movement threshold in millimetres (4, big-endian) and five
unused bytes. All records together must fit in 14 bytes.
Shared sensor logins cannot request movement alerts.

### Anonymous requests

Start with the timestamp (4). For repeater or sensor login, append the password.
For room login, insert the last synchronization timestamp (4) before the
password.

Direct anonymous repeater queries instead carry the query type (1), encoded
reply path length (1) and reply path. Types 1, 2 and 3 request regions, owner
information and basic clock and status information respectively.

### Group text and datagrams

- Group text contains a timestamp (4), flags (1, normally zero) and UTF-8 text
  in the form `<name>: <message>`. The name is unverified. Anyone with the
  channel key can choose it.
- Group data contains an [application type](#group-data-types) (2), byte
  count (1) and that many application bytes. It carries no built-in sender or
  timestamp.

### Group data types

The two-byte type identifies the receiving application. Check the
[allocation registry](https://docs.meshcore.io/number_allocations/)
for registered values.

| Hex range | Use |
| --- | --- |
| `0000` to `00FF` | MeshCore reserves these types for internal use. Companions reject sends with type `0000`. |
| `0100` to `FEFF` | Registered applications |
| `FF00` to `FFFF` | Development |

### Returned path

Read the encoded path length (1), then the indicated path bytes. The next byte
identifies the bundled payload in its low four bits. Common extras include an
acknowledgment or response. A marker of `0xFF` followed by four random bytes
indicates no application data.

## Acknowledgments and multipart packets

The first four bytes identify the acknowledged message. A room keepalive
appends one count byte. Some ACKs carry two additional bytes. An ACK can
arrive alone or inside a returned path. CLI messages do not request text ACKs.

For multipart ACKs, the first byte contains the remaining count in the high four
bits and ACK type `0x03` in the low four bits. The ACK follows.

## Trace and discovery

A direct trace carries a tag (4), authorization code (4), flags (1) and hop
hashes. The low two flag bits encode the base-2 exponent of the hash width. Each
relay adds a signed SNR reading multiplied by four to the packet path.

Discovery uses zero-hop control packets.

| Control | Fields |
| --- | --- |
| Request | Flags (1) with high nibble `0x8` and bit 0 for prefix only, role mask (1), tag (4), optional earliest timestamp (4) |
| Response | Flags (1) with high nibble `0x9` and low nibble for role, signed SNR multiplied by four (1), echoed tag (4), key prefix (8) or full key (32) |

Raw custom payloads use the sending application's format.
