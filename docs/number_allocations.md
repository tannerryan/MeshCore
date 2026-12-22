# Group data types

The two-byte type in a [group datagram](payloads.md#group-text-and-datagrams) identifies the receiving application. Use the [upstream registry](https://github.com/meshcore-dev/MeshCore/blob/main/docs/number_allocations.md) for current assignments, contacts and new allocations.

| Hex range | Use |
| --- | --- |
| `0000` to `00FF` | Internal. Companion sends reject `0000`. |
| `0100` to `FEFF` | Registered applications |
| `FF00` to `FFFF` | Testing and development. The companion example uses `FFFF`. |
