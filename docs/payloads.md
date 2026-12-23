# Radio payload layouts

Use the type in the [packet header](packet_format.md#payload-types). Numbers in
parentheses are byte counts. Multibyte integers are little-endian. Times are
Unix seconds unless a field specifies a duration. A node hash here is the first
byte of its public key.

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
attempt. The high six bits select the text type.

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
| `0x01` | Status | Returns role-specific statistics such as battery voltage, airtime, uptime and packet counts. |
| `0x02` | Keepalive | Role-specific |
| `0x03` | Telemetry | Inverse permission mask (1). Zero requests all permitted values. |
| `0x04` | Sensor minimum, maximum and average | Start and end in seconds ago (4 each), then two zero bytes |
| `0x05` | Access list | Two reserved zero bytes |
| `0x06` | Repeater neighbors | Version 0 (1), count (1), offset (2), sort order (1), key prefix length (1), random tag (4) |
| `0x07` | Repeater owner info | Firmware identifier, node name and owner text, separated by line feeds. The three fields together must fit 170 bytes for direct requests or 155 bytes minus the path length in bytes for floods. Oversized replies are skipped. |
| `0x08` | Subscribe to telemetry | Push tag (4), timeout in seconds (2), reserved zero (1), length (1), then minimum changes in CayenneLPP format |
| `0x09` | Unsubscribe | No additional fields |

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
[allocation registry](https://github.com/meshcore-dev/MeshCore/blob/main/docs/number_allocations.md)
for registered values.

| Hex range | Use |
| --- | --- |
| `0000` to `00FF` | Internal. Companion sends reject `0000`. |
| `0100` to `FEFF` | Registered applications. |
| `FF00` to `FFFF` | Development. The companion example uses `FFFF`. |

### Returned path

Read the encoded path length (1), then the indicated path bytes. The next byte
identifies the bundled payload in its low four bits. Common extras include an
acknowledgment or response. A marker of `0xFF` followed by four random bytes
indicates no application data.

## Acknowledgments and multipart packets

The first four bytes identify the acknowledged message. Some ACKs carry two
additional bytes. An ACK can arrive alone or inside a returned path. CLI
messages do not request text ACKs.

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
