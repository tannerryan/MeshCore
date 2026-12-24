# USB KISS modem

Use `RAK_4631_kiss_modem` or `ThinkNode_M7_kiss_modem` with a binary KISS client
at 115200 baud, 8N1, no flow control. The host sends and receives
[raw radio packets](packet_format.md). The modem stores its identity in flash.
KISS link options stay in RAM. SetHardware `09` and `0A` update the working
profile. Successful TX confirmation saves the profile and permission to flash.

## Frame format

Frame each packet with `C0` at both ends. The type byte holds port zero (high
nibble) and command (low nibble). Limit type and data to 512 unescaped bytes.
Escape `C0` as `DB DC` and `DB` as `DB DD`.

| Type | Command | Data and default |
| --- | --- | --- |
| `00` | Data | One radio packet of 1 to 255 bytes in either direction |
| `01` | TXDELAY | One byte in 10 ms units, initially 50 (500 ms) |
| `02` | Persistence | One byte from 0 to 255, initially 63 |
| `03` | SlotTime | One byte in 10 ms units, initially 10 (100 ms) |
| `04` | Reserved | Accepted and ignored |
| `05` | FullDuplex | One byte, zero by default. Nonzero bypasses carrier checks. |
| `06` | SetHardware | Subcommand byte followed by its data |
| `FF` | Return | Ignored |

In half duplex the modem waits for a clear channel. If a random byte is at most
the persistence value, transmission follows TXDELAY. Otherwise the modem waits
one slot and tries again. If reception stays busy for 1.5 times the estimated
airtime of a 255-byte frame, the modem proceeds to TXDELAY. The send deadline
is 1.5 times the estimated airtime of the actual frame.

Send one packet at a time. A second pending packet triggers TxBusy. Keep reading
the two-slot output queue. Busy errors and completion events can be delayed
until output space is available.

## Radio and transmission

**Attach the antenna before power.** If disabling reports a storage failure,
an older TX grant may resume after restart. Keep the modem isolated until
permission is checked.

1. Read status with `22`. GetRadio and GetTxPower read zero on blank storage.
   Set both using SetHardware `09` and `0A`.
2. Read back `0B` and `0C`. Verify frequency and bandwidth in **Hz**, spreading
   factor, coding rate and signed power in dBm against the
   [operating limits](radio_presets.md).
3. Use subcommand `22` to confirm the profile and save permission. Check the
   reply before sending data. A saved grant resumes at boot.

| Action | Complete request frame in hex |
| --- | --- |
| Read status | `C0 06 22 C0` |
| Confirm | `C0 06 22 63 6F 6E 66 69 72 6D C0` |
| Disable | `C0 06 22 6F 66 66 C0` |

Expect `C0 06 A2 01 C0` for on or `C0 06 A2 00 C0` for off. Disabled sends are
discarded with unsuccessful TxDone. If the output queue is full, confirmation
returns TxBusy without saving. Disable takes effect immediately and its result
waits for space. A storage error leaves TX off locally and rejects a profile
change. A fallback off record may have saved, but the host cannot infer that
from the error. Retry disable and verify off after restart.

## SetHardware reference

Subcommands are hex. Multibyte fields are little-endian. Parentheses give byte
counts. A dash means no data.

| Request | Operation | Request data | Reply | Reply data |
| --- | --- | --- | --- | --- |
| `01` | GetIdentity | - | `81` | Public key (32) |
| `02` | GetRandom | Count (1), 1 to 64 | `82` | Requested bytes |
| `03` | VerifySignature | Key (32), signature (64), data | `83` | Valid (1) |
| `04` | SignData | Data | `84` | Ed25519 signature (64) |
| `05` | EncryptData | Key (32), plaintext | `85` | MAC (2), ciphertext |
| `06` | DecryptData | Key (32), MAC (2), ciphertext | `86` | Plaintext |
| `07` | KeyExchange | Peer public key (32) | `87` | Shared secret (32) |
| `08` | Hash | Data | `88` | SHA-256 (32) |
| `09` | SetRadio | Frequency (4), bandwidth (4), SF (1), CR (1) | `F0` | - |
| `0A` | SetTxPower | Signed dBm (1) | `F0` | - |
| `0B` | GetRadio | - | `8B` | Same layout as SetRadio |
| `0C` | GetTxPower | - | `8C` | Signed dBm (1) |
| `0D` | GetCurrentRssi | - | `8D` | Signed dBm (1) |
| `0E` | IsChannelBusy | - | `8E` | Busy (1) |
| `0F` | GetAirtime | Packet length (1) | `8F` | Estimated milliseconds (4) |
| `10` | GetNoiseFloor | - | `90` | Signed dBm (2) |
| `11` | GetVersion | - | `91` | Version 2 (1), reserved zero (1) |
| `12` | GetStats | - | `92` | RX, TX and receive error counts (4 each) |
| `13` | GetBattery | - | `93` | Millivolts (2) |
| `14` | GetMCUTemp | - | `94` | Signed tenths of a degree Celsius (2) |
| `15` | GetSensors | Permission mask (1) | `95` | CayenneLPP data |
| `16` | GetDeviceName | - | `96` | Board name without terminator |
| `17` | Ping | - | `97` | - |
| `18` | Reboot | - | `F0` | USB can disconnect. |
| `19`, `1A` | Set or get signal reporting | Enable (1) or empty | `9A` | Enabled (1) |
| `1B` | GetCapabilities | - | `9B` | Capability mask (4) |
| `1C`, `1D` | Set or get AGC interval | Seconds (2) or empty | `9D` | Effective seconds (2) |
| `1E`, `1F` | Reserved external gain compatibility | Apply and value masks (1 each) or empty | `9F` | Both masks are zero on these boards. A request to change a gain bit returns error `08`. |
| `20`, `21` | Set or get boosted RX gain | Enable (1) or empty | `A1` | Effective state (1) |
| `22` | LoRaTx | ASCII `confirm`, `off` or empty | `A2` | TX allowed (1) |

Key exchange uses X25519. Encryption uses AES-128 with zero padding and a
two-byte truncated HMAC-SHA256. Protect the serial connection and keep keys out
of logs.

## Hardware options

- Query capabilities first. Bits 0 to 3 indicate AGC interval control, external
  RX gain, external TX gain and radio RX boost. Unsupported controls can differ
  by board.
- For sensor data, bits 0 to 2 request battery, location and environment. Use
  `07` for all three.
- The default AGC reset interval is 32 seconds. Values up to 1020 round down to
  a multiple of four. Zero disables resets. Resets wait for idle time and
  preserve RX boost.
- Radio RX boost can return TxBusy while transmitting or when output is blocked.
  A gain change can interrupt reception. Check the returned state. AGC and gain
  settings revert to board defaults on reboot. Boosted RX defaults on for both
  supported radios.

## Events and errors

| Subcommand | Data |
| --- | --- |
| `F0` | Success |
| `F1` | One error byte |
| `F8` | TxDone with one byte, 1 for success or 0 for failure |
| `F9` | RxMeta with signed SNR multiplied by four and signed RSSI in dBm (1 each) |

Signal reporting starts on. RxMeta follows received data when output space
permits. TxDone reports local transmission only.

| Error | Meaning | Error | Meaning |
| --- | --- | --- | --- |
| `01` | Invalid length | `05` | Unknown subcommand |
| `02` | Invalid parameter or failed permission request | `06` | Encryption failed |
| `03` | Missing callback | `07` | Transmitter or output busy |
| `04` | MAC verification failed | `08` | Unsupported hardware |
| `09` | Permission storage failure | | |
