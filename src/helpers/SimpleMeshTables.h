#pragma once

#include <Mesh.h>

#ifdef ESP32
  #include <FS.h>
#endif

#define MAX_PACKET_HASHES  (128+32)

/// Detect duplicate packets with a rolling hash history and separate direct and flood counters.
class SimpleMeshTables : public mesh::MeshTables {
  uint8_t _hashes[MAX_PACKET_HASHES*MAX_HASH_SIZE];
  int _next_idx;
  uint32_t _direct_dups, _flood_dups;

public:
  /// Clear the hash history and duplicate counters.
  SimpleMeshTables() { 
    memset(_hashes, 0, sizeof(_hashes));
    _next_idx = 0;
    _direct_dups = _flood_dups = 0;
  }

#ifdef ESP32
  /// Read the saved hash ring and insertion index from the current file position.
  void restoreFrom(File f) {
    f.read(_hashes, sizeof(_hashes));
    f.read((uint8_t *) &_next_idx, sizeof(_next_idx));
  }
  /// Write the hash ring and insertion index without saving duplicate counters.
  void saveTo(File f) {
    f.write(_hashes, sizeof(_hashes));
    f.write((const uint8_t *) &_next_idx, sizeof(_next_idx));
  }
#endif

  /// Check for a duplicate and count matches without inserting new packets.
  bool wasSeen(const mesh::Packet* packet) override { return lookup(packet, false); }
  /// Count duplicates and remember the packet only if it is new.
  bool checkAndMark(const mesh::Packet* packet) override { return lookup(packet, true); }

private:
  /// Check for a matching hash, updating the route counter on a hit and optionally remembering a miss.
  bool lookup(const mesh::Packet* packet, bool remember) {
    uint8_t hash[MAX_HASH_SIZE];
    packet->calculatePacketHash(hash);

    const uint8_t* sp = _hashes;
    for (int i = 0; i < MAX_PACKET_HASHES; i++, sp += MAX_HASH_SIZE) {
      if (memcmp(hash, sp, MAX_HASH_SIZE) == 0) {
        if (packet->isRouteDirect()) {
          _direct_dups++;
        } else {
          _flood_dups++;
        }
        return true;
      }
    }
    if (remember) insert(hash);
    return false;
  }

  /// Copy one hash into the next ring slot, replacing the oldest entry at capacity.
  void insert(const uint8_t* hash) {
    memcpy(&_hashes[_next_idx * MAX_HASH_SIZE], hash, MAX_HASH_SIZE);
    _next_idx = (_next_idx + 1) % MAX_PACKET_HASHES;
  }

public:
  /// Remember a packet without first checking the history.
  void markSeen(const mesh::Packet* packet) override {
    uint8_t hash[MAX_HASH_SIZE];
    packet->calculatePacketHash(hash);
    insert(hash);
  }

  /// Clear the first history entry matching this packet.
  void clear(const mesh::Packet* packet) override {
    uint8_t hash[MAX_HASH_SIZE];
    packet->calculatePacketHash(hash);

    uint8_t* sp = _hashes;
    for (int i = 0; i < MAX_PACKET_HASHES; i++, sp += MAX_HASH_SIZE) {
      if (memcmp(hash, sp, MAX_HASH_SIZE) == 0) { 
        memset(sp, 0, MAX_HASH_SIZE);
        break;
      }
    }
  }

  /// Return duplicate matches for direct packets since the last reset.
  uint32_t getNumDirectDups() const { return _direct_dups; }
  /// Return duplicate matches for flooded packets since the last reset.
  uint32_t getNumFloodDups() const { return _flood_dups; }

  /// Reset both counters while preserving packet history.
  void resetStats() { _direct_dups = _flood_dups = 0; }
};
