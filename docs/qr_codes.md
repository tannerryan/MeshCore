# Channel and contact QR codes

Encode a link as a QR code for a compatible MeshCore client. URL-encode names
and scope values. [M1 terminal chat](terminal_chat_cli.md) uses a hex-encoded
advert for contact cards.

## Share a channel

**Anyone who can scan the code gets the channel key.** Keep private channel
codes out of public screenshots. Use a unique 16-byte key written as 32 hex
digits. Add the optional `region_scope` parameter for a scoped channel.

```text
meshcore://channel/add?name=Example&secret=0123456789abcdef0123456789abcdef
```

## Share a contact

Use the contact's 64-digit hexadecimal public key. Set `type` to 1 for a
companion, 2 for a repeater, 3 for a room server or 4 for a sensor.

```text
meshcore://contact/add?name=Example+Contact&public_key=9cd8fcf22a47333b591d96a2b848b73f457b1bb1a3ea2453a885f9e5787765b1&type=1
```
