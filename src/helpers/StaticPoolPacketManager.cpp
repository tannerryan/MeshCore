#include "StaticPoolPacketManager.h"
#include <new>

PacketQueue::PacketQueue(int max_entries)
  : _entries(max_entries > 0 ? new (std::nothrow) Entry[max_entries] : nullptr),
    _size(_entries ? max_entries : 0) {}

int PacketQueue::countBefore(uint32_t now) const {
  int n = 0;
  for (int j = 0; j < _num; j++) {
    if (_entries[j].due(now)) n++;
  }
  return n;
}

mesh::Packet* PacketQueue::get(uint32_t now, uint8_t* priority) {
  int best_idx = -1;
  for (int j = 0; j < _num; j++) {
    if (!_entries[j].due(now)) continue;
    if (_entries[j].priority == 0) {
      if (priority) *priority = 0;
      return removeByIdx(j);
    }
    if (best_idx < 0 || _entries[j].priority < _entries[best_idx].priority) {
      best_idx = j;
    }
  }
  if (best_idx >= 0 && priority) *priority = _entries[best_idx].priority;
  return removeByIdx(best_idx);
}

mesh::Packet* PacketQueue::removeByIdx(int i) {
  if (i < 0 || i >= _num) return NULL;  // invalid index

  mesh::Packet* item = _entries[i].packet;
  _num--;
  while (i < _num) {
    _entries[i] = _entries[i + 1];
    i++;
  }
  return item;
}

bool PacketQueue::add(mesh::Packet* packet, uint8_t priority, uint32_t scheduled_for, bool airtime) {
  if (_num == _size) {
    return false;
  }
  _entries[_num++] = {packet, scheduled_for, priority, airtime, false};
  return true;
}

void PacketQueue::retryAirtimeWaits(uint32_t now) {
  for (int i = 0; i < _num; ++i) {
    if (_entries[i].airtime) _entries[i].scheduled_for = now;
  }
}

mesh::Packet* PacketQueue::removeAirtimeWait(uint32_t now, bool reserveWait) {
  int candidate = -1;
  for (int i = _num - 1; i >= 0; --i) {
    const bool due = _entries[i].due(now);
    if ((due ? reserveWait : _entries[i].airtime) &&
        (candidate < 0 || _entries[i].priority > _entries[candidate].priority)) candidate = i;
  }
  return removeByIdx(candidate);
}

StaticPoolPacketManager::StaticPoolPacketManager(int pool_size)
  : _pool_size(pool_size > 0 ? pool_size : 0),
    _free_links(_pool_size ? new (std::nothrow) int[_pool_size] : nullptr),
    _packets(_free_links ? new (std::nothrow) mesh::Packet[_pool_size] : nullptr),
    send_queue(_packets ? _pool_size : 0),
    rx_queue(send_queue.capacity()) {
  if (!_packets || rx_queue.capacity() == 0) {
    _free_links.reset();
    _packets.reset();
    _pool_size = 0;
    return;
  }
  for (int i = 0; i < _pool_size - 1; i++) {
    _free_links[i] = i + 1;
  }
  _free_links[_pool_size - 1] = NO_FREE_SLOT;
  _first_free = 0;
  _free_count = _pool_size;
}

mesh::Packet* StaticPoolPacketManager::allocNew() {
  if (_first_free == NO_FREE_SLOT) return nullptr;
  const int index = _first_free;
  _first_free = _free_links[index];
  _free_links[index] = IN_USE;
  --_free_count;
  _packets[index]._ackSource = 0;
  return &_packets[index];
}

void StaticPoolPacketManager::free(mesh::Packet* packet) {
  if (!packet || !_packets) return;
  const uintptr_t offset = reinterpret_cast<uintptr_t>(packet) - reinterpret_cast<uintptr_t>(_packets.get());
  const uintptr_t index = offset / sizeof(mesh::Packet);
  if (offset % sizeof(mesh::Packet) != 0 || index >= static_cast<uintptr_t>(_pool_size) || _free_links[index] != IN_USE) {
    MESH_DEBUG_PRINTLN("StaticPoolPacketManager: invalid packet release");
    return;
  }
  _free_links[index] = _first_free;
  _first_free = static_cast<int>(index);
  ++_free_count;
}

void StaticPoolPacketManager::queueOutbound(mesh::Packet* packet, uint8_t priority, uint32_t scheduled_for, bool airtime) {
  if (packet == NULL) return;
  if (!send_queue.add(packet, priority, scheduled_for, airtime)) {
    MESH_DEBUG_PRINTLN("queueOutbound: send queue full, dropping packet");
    free(packet);
  }
}

mesh::Packet* StaticPoolPacketManager::getNextOutbound(uint32_t now, uint8_t* priority) {
  auto packet = send_queue.get(now, priority);
  if (packet) packet->_ackSource = 0;
  return packet;
}

int  StaticPoolPacketManager::getOutboundCount(uint32_t now) const {
  return send_queue.countBefore(now);
}

int  StaticPoolPacketManager::getOutboundTotal() const {
  return send_queue.count();
}

int StaticPoolPacketManager::getFreeCount() const {
  return _free_count;
}

mesh::Packet* StaticPoolPacketManager::getOutboundByIdx(int i) {
  return send_queue.itemAt(i);
}
mesh::Packet* StaticPoolPacketManager::removeOutboundByIdx(int i) {
  return send_queue.removeByIdx(i);
}

void StaticPoolPacketManager::queueInbound(mesh::Packet* packet, uint32_t scheduled_for) {
  if (packet == NULL) return;
  if (!rx_queue.add(packet, 0, scheduled_for)) {
    MESH_DEBUG_PRINTLN("queueInbound: rx queue full, dropping packet");
    free(packet);
  }
}
mesh::Packet* StaticPoolPacketManager::getNextInbound(uint32_t now) {
  return rx_queue.get(now);
}
