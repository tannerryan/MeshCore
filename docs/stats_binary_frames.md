# Companion statistics

Send `0x38` and a subtype byte. The reply starts with `0x18` and the same
subtype. For [USB or TCP](companion_protocol.md#usb-and-tcp-framing), the
complete core request is `3C 02 00 38 00`.

Read multibyte values in little-endian order. Offsets start at the reply opcode.
Check the frame length before reading.

## Core (subtype 0, 11 bytes)

| Offset | Type | Field |
| --- | --- | --- |
| 2 | uint16 | Battery millivolts |
| 4 | uint32 | Seconds since boot, independent of mesh clock changes |
| 8 | uint16 | Error flags |
| 10 | uint8 | Outbound queue length |

Bits 0, 1 and 2 indicate a full packet pool, channel activity timeout and
receive startup timeout respectively. Bit 8 depends on the role.

## Radio (subtype 1, 14 bytes)

| Offset | Type | Field |
| --- | --- | --- |
| 2 | int16 | Noise floor in dBm |
| 4 | int8 | Last RSSI in dBm |
| 5 | int8 | Last SNR multiplied by four |
| 6 | uint32 | Transmit airtime in seconds |
| 10 | uint32 | Receive airtime in seconds |

## Packets (subtype 2, 30 bytes)

Each counter is an unsigned 32-bit integer and can wrap. Skip the last field for
a 26-byte reply.

| Offset | Counter |
| --- | --- |
| 2 | Radio packets received |
| 6 | Radio packets sent |
| 10 | Flood packets sent |
| 14 | Direct packets sent |
| 18 | Flood packets received |
| 22 | Direct packets received |
| 26 | Radio receive errors |
