#pragma once

#include <Arduino.h>   // needed for PlatformIO
#include <Packet.h>
#include <helpers/IdentityStore.h>

/// Hold a region transport key, with all zero bytes marking an unscoped flood.
struct TransportKey {
  uint8_t key[16];

  /// Calculate the transport code for the packet type and payload, skipping reserved values.
  uint16_t calcTransportCode(const mesh::Packet* packet) const;
  /// Check whether every byte of the key is zero.
  bool isNull() const;
};

#define MAX_TKS_ENTRIES   16

/// Cache transport keys by region ID in memory. Persistent key storage is unavailable.
class TransportKeyStore {
  uint16_t     cache_ids[MAX_TKS_ENTRIES];
  TransportKey cache_keys[MAX_TKS_ENTRIES];
  int num_cache;

  /// Append a region key only if another cache slot is free.
  void putCache(uint16_t id, const TransportKey& key);
  /// Discard all cached region associations.
  void invalidateCache() { num_cache = 0; }

public:
  /// Start with an empty region key cache.
  TransportKeyStore() { num_cache = 0; }
  /// Reuse a cached key for the ID or derive the automatic key from the public region name.
  void getAutoKeyFor(uint16_t id, const char* name, TransportKey& dest);
  /// Copy up to max_num cached keys for this region and return the count.
  int loadKeysFor(uint16_t id, TransportKey keys[], int max_num);
  /// Invalidate the cache and return false because persistent writes are unsupported.
  bool saveKeysFor(uint16_t id, const TransportKey keys[], int num);
  /// Invalidate the cache and return false because per-region deletion is unsupported.
  bool removeKeys(uint16_t id);
  /// Invalidate the cache and return false because there is no persistent store to clear.
  bool clear();
};
