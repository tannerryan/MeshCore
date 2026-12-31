#pragma once

#include <Dispatcher.h>
#include <memory>

/// Schedule borrowed packet pointers by deadline and priority in a fixed-capacity queue.
class PacketQueue {
  /// Associate a packet with a millisecond deadline and priority, with zero served first.
  struct Entry {
    mesh::Packet* packet;
    uint32_t scheduled_for;
    uint8_t priority;
    bool airtime;
    bool ready;

    /// Keep observed deadlines due through prolonged radio holds and wraps.
    bool due(uint32_t now) {
      if (static_cast<int32_t>(now - scheduled_for) >= 0) ready = true;
      return ready;
    }
  };

  std::unique_ptr<Entry[]> _entries;
  int _size;
  int _num = 0;

public:
  /// Reserve queue storage once, leaving zero capacity if allocation fails.
  PacketQueue(int max_entries);
  /// Remove the first due packet of highest priority, optionally returning that priority.
  mesh::Packet* get(uint32_t now, uint8_t* priority = nullptr);
  /// Append a packet with its priority and deadline, returning false if the queue is full.
  bool add(mesh::Packet* packet, uint8_t priority, uint32_t scheduled_for, bool airtime = false);
  /// Preserve protocol and radio deadlines when the duty cycle changes.
  void retryAirtimeWaits(uint32_t now);
  /// Shorten a future protocol delay without disturbing an observed deadline.
  void advance(int i, uint32_t now, uint32_t delay) {
    if (i < 0 || i >= _num) return;
    auto& entry = _entries[i];
    if (!entry.airtime && !entry.due(now) && entry.scheduled_for - now > delay)
      entry.scheduled_for = now + delay;
  }
  /// Count all queued packets, including future deliveries.
  int count() const { return _num; }
  /// Return the number of entries allocated for this queue.
  int capacity() const { return _size; }
  /// Count packets due at or before the supplied millisecond timestamp.
  int countBefore(uint32_t now) const;
  /// Borrow a queued packet by index, returning null for an invalid index.
  mesh::Packet* itemAt(int i) const {
    if (i < 0 || i >= _num) return NULL;
    return _entries[i].packet;
  }
  /// Remove and return a packet by index, preserving the order of the rest.
  mesh::Packet* removeByIdx(int i);
  /// Displace the newest lowest-priority packet waiting solely for airtime.
  mesh::Packet* removeAirtimeWait(uint32_t now, bool reserveWait);
};

/// Share a fixed packet pool between the outbound and delayed receive queues.
class StaticPoolPacketManager : public mesh::PacketManager {
  static constexpr int NO_FREE_SLOT = -1;
  static constexpr int IN_USE = -2;

  int _pool_size;
  int _free_count = 0;
  int _first_free = NO_FREE_SLOT;
  // An index links to the next free slot, or holds IN_USE while checked out.
  std::unique_ptr<int[]> _free_links;
  std::unique_ptr<mesh::Packet[]> _packets;
  PacketQueue send_queue, rx_queue;

public:
  /// Allocate packets, free-list links and queues once. Allocation failure leaves an empty pool.
  StaticPoolPacketManager(int pool_size);

  /// Check out a reusable packet without clearing its fields, or return null when exhausted.
  mesh::Packet* allocNew() override;
  /// Return a checked-out packet to the pool, ignoring foreign or already released pointers.
  void free(mesh::Packet* packet) override;
  /// Schedule an outbound packet and release it if the queue is full.
  void queueOutbound(mesh::Packet* packet, uint8_t priority, uint32_t scheduled_for, bool airtime = false) override;
  void advanceOutbound(int i, uint32_t now, uint32_t delay) override { send_queue.advance(i, now, delay); }
  void retryAirtimeWaits(uint32_t now) override { send_queue.retryAirtimeWaits(now); }
  /// Take the highest-priority due packet, optionally returning its priority.
  mesh::Packet* getNextOutbound(uint32_t now, uint8_t* priority = nullptr) override;
  /// Count transmissions due by the supplied millisecond timestamp.
  int getOutboundCount(uint32_t now) const override;
  /// Count all pending transmissions, including future sends.
  int getOutboundTotal() const override;
  /// Return the number of packets available for allocation.
  int getFreeCount() const override;
  mesh::Packet* removeAirtimeWait(uint32_t now, bool reserveWait) override {
    return send_queue.removeAirtimeWait(now, reserveWait);
  }
  /// Borrow a pending transmission by index without removing it.
  mesh::Packet* getOutboundByIdx(int i) override;
  /// Remove an outbound packet by index and transfer responsibility for releasing it.
  mesh::Packet* removeOutboundByIdx(int i) override;
  /// Mark all delayed inbound packets for local processing only.
  void inhibitDelayedReplies() override {
    for (int i = 0; i < rx_queue.count(); ++i) rx_queue.itemAt(i)->_localOnly = true;
  }
  /// Schedule a received packet for later processing, releasing it if the queue is full.
  void queueInbound(mesh::Packet* packet, uint32_t scheduled_for) override;
  /// Take the earliest queued inbound packet that is due, or return null.
  mesh::Packet* getNextInbound(uint32_t now) override;
  bool hasInbound() const override { return rx_queue.count() != 0; }
};
