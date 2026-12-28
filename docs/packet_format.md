# MeshCore radio packets

Read fields in order. The maximum radio frame is 255 bytes. See
[payload layouts](payloads.md) for the body and
[companion frames](companion_protocol.md) for the client interface.

| Field | Bytes | Encoding |
| --- | --- | --- |
| Header | 1 | Route in bits 0 to 1, payload type in 2 to 5, version in 6 to 7 |
| Transport codes | 4 when present | Read two little-endian 16-bit values. The first identifies the scope. Zero means unscoped. The second is reserved. |
| Path length | 1 | Low six bits hold the count. The top two encode hash width minus one. |
| Path | Up to 64 | Count multiplied by hash width |
| Payload | Up to 184 | Remaining bytes |

## Routes and paths

Version 1 uses version bits `00`. Other versions are reserved.

| Route bits | Routing | Transport codes |
| --- | --- | --- |
| `00` | Transport flood | Present |
| `01` | Flood | Absent |
| `10` | Direct | Absent |
| `11` | Transport direct | Present |

Allow up to 63 one-byte, 32 two-byte or 21 three-byte hashes. Width code `11` is
reserved. For example, `0x45` means five two-byte hashes.
[Trace packets](payloads.md#trace-and-discovery) carry signal readings in the
path.

## Payload types

| Value | Payload | Value | Payload |
| --- | --- | --- | --- |
| `0x00` | Request | `0x08` | Returned path |
| `0x01` | Response | `0x09` | Trace |
| `0x02` | Direct text | `0x0A` | Multipart |
| `0x03` | Acknowledgment | `0x0B` | Control |
| `0x04` | Advertisement | `0x0C` | Reserved |
| `0x05` | Group text | `0x0D` | Reserved |
| `0x06` | Group data | `0x0E` | Reserved |
| `0x07` | Anonymous request | `0x0F` | Raw custom |
