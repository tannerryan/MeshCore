#pragma once

#include <Arduino.h>
#include <Mesh.h>

#define OUT_PATH_UNKNOWN   0xFF

/// Holds a contact's identity, route, permissions and cached metadata.
struct ContactInfo {
  mesh::Identity id;
  char name[32];
  uint8_t type;   // One of ADV_TYPE_*.
  uint8_t flags;
  uint8_t out_path_len;  // Encoded path length, or OUT_PATH_UNKNOWN.
  mutable bool shared_secret_valid; // flag to indicate if shared_secret has been calculated
  uint8_t out_path[MAX_PATH_SIZE];
  uint32_t last_advert_timestamp;   // Sender clock, in seconds.
  uint32_t lastmod;  // Local clock, in seconds.
  int32_t gps_lat, gps_lon;    // Millionths of a degree.
  uint32_t sync_since;

  /// Returns a contact secret cached until the contact identity changes.
  const uint8_t* getSharedSecret(const mesh::LocalIdentity& self_id) const {
    if (!shared_secret_valid) {
      self_id.calcSharedSecret(shared_secret, id.pub_key);
      shared_secret_valid = true;
    }
    return shared_secret;
  }

  /// Returns whether the contact is marked as a favorite.
  bool isFav() const { return flags & 0x01; }
  /// Returns whether basic telemetry is permitted.
  bool isTelemBaseAllowed() const { return flags & 0x02; }
  /// Returns whether location telemetry is permitted.
  bool isTelemLocAllowed() const { return flags & 0x04; }
  /// Returns whether environmental telemetry is permitted.
  bool isTelemEnvAllowed() const { return flags & 0x08; }
  /// Returns whether remote CLI access is permitted.
  bool isRemoteCLIAllowed() const { return flags & 0x10; }
  /// Returns whether the identity key marks an unused contact slot.
  static bool isEmptyKey(const uint8_t* key) {
    for (int i = 0; i < PUB_KEY_SIZE; i++) {
      if (key[i] != 0) return false;
    }
    return true;
  }

  /// Return whether this slot contains the all-zero identity key.
  bool isEmptySlot() const { return isEmptyKey(id.pub_key); }

private:
  mutable uint8_t shared_secret[PUB_KEY_SIZE];
};
