# Room delivery host tests

Run the controls from the repository root with Python 3, a C++17 compiler
with ASan and UBSan, and the OpenSSL development libraries.

```sh
python3 test/room_delivery/run.py
python3 test/room_delivery/run.py --require-delivery
```

Set `CXX` to select a compiler and `OPENSSL_PREFIX` to locate OpenSSL.
Use `--source /path/to/tree` for another room source tree. Add
`--stock /path/to/stock` to either command to use the local stock peer's
role methods, mesh send and receive methods and duplicate table. Record
the stock revision separately.

The controls include a split loss. After three lost ACKs for 101, the
simulated host takes 101 before the peer renews. The fourth loss is for
102. In the separate `stock-natural` control, stock credits RF receipt
without a host handoff. Each dropped ACK must match the peer's decoded
post and the room's completed push.

`--require-delivery` drops four ACKs for 101 on the direct route and on
each leg of a one-hop route. Separate cases drop four copies of 101 itself.
Login resumes the paused batch and renews again after the fourth loss with
cursor zero (forced on stock for ACK loss). A stale ACK for 101 must never
confirm 102.

Both a quiet room and one new post per minute must pass. The peer must
accept 101 then 102 and the room must apply the ACK for 102 before either
post is evicted. Zero eviction time means the post stayed in the room.
Recovery after 101 eviction fails. Any failed case returns a nonzero status.

The driver uses the production dispatcher, mesh, packet pool, duplicate
tables and extracted role methods. The radio, clock, host and shared
secret are simulated. The fork uses its inbox code. Stock acceptance is
observed at its signed message callback. The relay allows forwarding,
including floods, without background traffic.
