#pragma once

#include <Arduino.h>   // needed for PlatformIO
#include <Packet.h>
#include "TransportKeyStore.h"

#ifndef MAX_REGION_ENTRIES
  #define MAX_REGION_ENTRIES  32
#endif

#define REGION_DENY_FLOOD   0x01
#define REGION_DENY_DIRECT  0x02   // reserved for future

/// Name a region and store its identifier, parent and routing restrictions.
struct RegionEntry {
  uint16_t id;
  uint16_t parent;
  uint8_t flags;
  char name[31];

  /// Check for the root region, whose identifier is zero.
  bool isWildcard() const { return id == 0; }
};

/// Manage the routing hierarchy, transport scopes and persisted region assignments.
class RegionMap {
  TransportKeyStore* _store;
  uint16_t next_id, home_id, default_id;
  uint16_t num_regions;
  uint32_t modified = 0;
  RegionEntry regions[MAX_REGION_ENTRIES];
  RegionEntry wildcard;

  /// Read the binary map and verify entry layout, parent chains and referenced IDs.
  bool readMap(File& file);
  /// Write a region and its descendants as indented text.
  void printChildRegions(int indent, const RegionEntry* parent, Stream& out) const;

public:
  /// Borrow the key store and start with only the wildcard root.
  RegionMap(TransportKeyStore& store);

  /// Test whether one byte is allowed in a region name.
  static bool is_name_char(uint8_t c);

  /// Load a verified snapshot and replace the active map only when a candidate is found.
  bool load(FILESYSTEM* _fs, const char* path=NULL);
  /// Save and validate the map and its discovery timestamp together.
  bool save(FILESYSTEM* fs, uint32_t timestamp);
  /// Return the saved modification time in mesh-clock seconds.
  uint32_t lastModified() const { return modified; }

  /// Create or reparent a region by name, returning null on failure.
  RegionEntry* putRegion(const char* name, uint16_t parent_id, uint16_t id = 0);
  /// Find an allowed region matching the first transport code, using the wildcard for zero.
  RegionEntry* findMatch(mesh::Packet* packet, uint8_t mask);
  /// Borrow the mutable wildcard entry for unscoped routing.
  RegionEntry& getWildcard() { return wildcard; }
  /// Find a region by name, ignoring a leading hash sign.
  RegionEntry* findByName(const char* name);
  /// Prefer an exact name over a partial prefix match.
  RegionEntry* findByNamePrefix(const char* prefix);
  /// Find a region by ID, returning the wildcard for zero or null for an unknown ID.
  RegionEntry* findById(uint16_t id);
  /// Resolve the home region, using the wildcard when the home ID is zero.
  RegionEntry* getHomeRegion();
  /// Select the home region or pass null to use the wildcard.
  void setHomeRegion(const RegionEntry* home);
  /// Return the default region, or null when no default is selected.
  RegionEntry* getDefaultRegion();
  /// Set the default region or pass null to clear it.
  void setDefaultRegion(const RegionEntry* def);
  /// Remove a named leaf and clear any home or default references to it.
  bool removeRegion(const RegionEntry& region);
  /// Clear named entries and assignments while preserving the wildcard and next ID.
  bool clear();
  /// Prepare an empty import map with the source assignments, wildcard flags and next ID.
  void resetFrom(const RegionMap& src) {
    num_regions = 0;
    next_id = src.next_id;
    modified = src.modified;
    home_id = src.home_id;
    default_id = src.default_id;
    wildcard.flags = src.wildcard.flags;
  }
  /// Parse one mutable indented line, reusing existing IDs and updating the parent stack.
  bool importLine(char* line, RegionEntry* (&stack)[8], RegionMap& active);
  /// Clear home and default references absent from the rebuilt map.
  void resolveReferences();
  /// Count named entries, excluding the wildcard.
  int getCount() const { return num_regions; }
  /// Borrow a named entry by index. The caller must supply an index below getCount().
  const RegionEntry* getByIdx(int i) const { return &regions[i]; }
  /// Borrow the wildcard root for read-only traversal.
  const RegionEntry* getRoot() const { return &wildcard; }
  /// Write comma-separated names selected by the flag mask and return bytes excluding the terminator.
  int exportNamesTo(char *dest, int max_len, uint8_t mask, bool invert = false);
  /// Load private keys or write one automatic region key. Provide space for at least one key.
  int getTransportKeysFor(const RegionEntry& src, TransportKey dest[], int max_num);

  /// Write the full indented hierarchy to a stream, starting with the wildcard.
  void    exportTo(Stream& out) const;
  /// Export a terminated hierarchy into the supplied buffer and return bytes excluding the terminator.
  size_t  exportTo(char *dest, size_t max_len) const;
 
};
