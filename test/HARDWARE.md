# Hardware checks

Use an Atlavox M1, both M7 gateway models (LMM15507D and LML15607D), a reference companion and a reference repeater. Use disposable data, local brokers, isolated RF and stable power. [Back up before flashing or interrupting power](../docs/installation.md#updates-and-recovery).

Record target, file SHA-256, firmware and bootloader versions, board revision, radio settings, antenna or fixture geometry, accessories and slots, supply, temperature and instruments. For each M7, record USB bridge ID, eFuse state, partition layout, flash, PSRAM and network configuration. Use test credentials. Synchronize serial, RF, power and broker timestamps.

## Installation and recovery

1. Clean install each role. Verify its interface, reboot and update without erasing. Compare identity, permission, settings, contacts and channels. Interrupt an installation on a disposable unit and verify bootloader recovery.
2. Interrupt settings and contact saves at different times. Include full and nearly full M1 volumes. Require a complete old or new record after interruption and the new record after confirmed storage. Check that mount failures preserve data.
3. Cold boot the M7 on USB and PoE with and without Ethernet. Verify the 3 MiB application slot and USB recovery. Log CH390 reset and chip ID attempts (up to three per initialization). Check cable return and power cycling separately.

## Radio and clients

1. Use two profiles per role. Monitor RF through boot, pairing, configuration, incoming traffic, delayed work, reset and interrupted saves. Require silence without permission and at all times on the dedicated observer.
2. Confirm locally. Check one requested send, disable with work pending and verify no backlog escapes. Change the profile and check that it needs confirmation again. Check offline restart with a saved grant.
3. Exchange adverts, direct and flood messages, ACKs, discovery and scoped traffic with reference peers in both directions. Compare frames, one-, two- and three-byte paths, ordering and latency. Repeat with observation off, active, saturated and disconnected.
4. Change the BLE PIN, restart both ends, remove stale bonds and reconnect. Sync a full list, delete an entry and reboot. Pause reads on each transport. Verify partial writes, frame boundaries and queued delivery across reconnects.
5. Check M1 TCP port 23 with distinct Ethernet and mesh passwords. Only the Ethernet password should work. Rotate and clear it. Check session closure and USB-only `erase` and `start ota` on a recovery unit.

## Observation and endurance

1. Use two brokers with distinct regions. Check topics, payloads, online status, valid and revoked test credentials, trust chain and hostname handling. Require disconnection on untrusted chains, hostname mismatches and rejected credentials. Count stable concurrent TLS sessions.
2. Interrupt Ethernet, DHCP, DNS, NTP and one broker separately. Test Wi-Fi disabled and configured, Ethernet return and a stalled peer. Check queue bounds, loss, recovery, healthy delivery and RF independence.
3. Save slot and fallback changes while capturing. Verify direct repeater adverts populate up to 20 passive neighbors. Exclude relayed and companion adverts. Request a snapshot and check for zero RF discovery. Disable all slots, verify Wi-Fi stops and re-enable. Confirm fresh reports resume.
4. Set M7 mesh time over USB and vary NTP independently. Mesh time should follow USB and MQTT time should follow NTP. Test soft reset, sleep and power loss. Check M1 uptime and adverts at tick and millisecond rollovers. Verify peer acceptance and room sync.
5. Measure current and TX LEDs during boot, idle, sustained RX and TX, wake and shutdown. Check intended wake events and reception after wake. Repeat at several signal levels. Record heap, largest free block, stack margin, flash writes and erases, drops and recovery times.
6. Run for 24 hours, then 30 days with scheduled faults. Require stable resources, continued reception and recovery without unexplained resets or manual changes.

Repeat comparisons at least three times per revision with identical traffic, power and geometry. Report counts, delivery rates, average and peak current, median and 95th percentile latency, worst delays and missing measurements. Use repeated baseline runs to set tolerances for packet counts, latency, heap and recovery. Keep estimates separate from instrument readings.

| Target and SHA-256 | Baseline and candidate versions | Setup and fault timing | Result and raw logs | Pending measurements or retests |
| --- | --- | --- | --- | --- |
| | | | | |
