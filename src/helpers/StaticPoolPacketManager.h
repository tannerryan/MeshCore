#pragma once

#include <Dispatcher.h>
#include <memory>

class PacketQueue {
  struct Entry {
    mesh::Packet* packet;
    uint32_t scheduled_for;
    uint8_t priority;
  };

  std::unique_ptr<Entry[]> _entries;
  int _size;
  int _num = 0;

public:
  PacketQueue(int max_entries);
  mesh::Packet* get(uint32_t now);
  bool add(mesh::Packet* packet, uint8_t priority, uint32_t scheduled_for);
  int count() const { return _num; }
  int capacity() const { return _size; }
  int countBefore(uint32_t now) const;
  mesh::Packet* itemAt(int i) const {
    if (i < 0 || i >= _num) return NULL;
    return _entries[i].packet;
  }
  mesh::Packet* removeByIdx(int i);
};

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
  StaticPoolPacketManager(int pool_size);

  mesh::Packet* allocNew() override;
  void free(mesh::Packet* packet) override;
  void queueOutbound(mesh::Packet* packet, uint8_t priority, uint32_t scheduled_for) override;
  mesh::Packet* getNextOutbound(uint32_t now) override;
  int getOutboundCount(uint32_t now) const override;
  int getOutboundTotal() const override;
  int getFreeCount() const override;
  mesh::Packet* getOutboundByIdx(int i) override;
  mesh::Packet* removeOutboundByIdx(int i) override;
  void inhibitDelayedReplies() override {
    for (int i = 0; i < rx_queue.count(); ++i) rx_queue.itemAt(i)->_localOnly = true;
  }
  void queueInbound(mesh::Packet* packet, uint32_t scheduled_for) override;
  mesh::Packet* getNextInbound(uint32_t now) override;
};
