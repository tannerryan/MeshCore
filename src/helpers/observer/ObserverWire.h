#pragma once

#include <stddef.h>
#include <stdint.h>
#include <MeshCore.h>
#include <helpers/LoRaProfile.h>

namespace mesh { class LocalIdentity; }

namespace observer {

/// Copied RF frame and completed radio profile with a monotonic receive time in milliseconds.
struct Capture {
  uint64_t receivedAt;
  float snr;
  float rssi;
  float score;
  uint8_t length;
  bool transmitted;
  uint8_t bytes[MAX_TRANS_UNIT];
  LoRaProfile profile;
};

/// Snapshot values for one online status record. Time and counters use seconds.
struct NodeStatus {
  uint32_t uptime;
  uint32_t received;
  uint32_t sent;
  uint32_t errors;
  uint32_t txAirSecs;
  uint32_t rxAirSecs;
  uint32_t receiveErrors;
  int noiseFloor;
  uint32_t battery;
  uint32_t heap;
  uint32_t minHeap;
  uint32_t largest;
  uint32_t queued;
  uint32_t slotsUp;
  uint32_t slotsTotal;
  uint32_t failures;
  int32_t outageSecs;
  const char* resetReason;
};

constexpr size_t NeighborLimit = 20;

/// Verified passive repeater advert with monotonic last-heard time in milliseconds.
struct Neighbor {
  uint64_t heardAt;
  uint8_t key[PUB_KEY_SIZE];
  float snr;
};

/// Bounded passive neighbor list and the local scope descriptions.
struct NeighborSnapshot {
  Neighbor entries[NeighborLimit];
  uint8_t count;
  bool truncated;
  char scopes[96];
  char defaultScope[31];
};

constexpr size_t PublicKeyTextSize = 65;
constexpr size_t UsernameSize = 68;
constexpr size_t TokenSize = 1024;
constexpr size_t NeighborJsonSize = 4096;
constexpr size_t StatusJsonSize = 1024;
constexpr size_t JsonSize = 1600;
inline constexpr char ClientVersion[] = "meshcore/" FIRMWARE_VERSION;

/** Use Unix seconds and a lifetime in seconds. Discard token on failure. */
bool authToken(const mesh::LocalIdentity& identity, const char* audience,
               const char* owner, const char* email, uint64_t issuedAt,
               uint32_t lifetime, char (&token)[TokenSize], const char* client = ClientVersion);

/** JSON writers take milliseconds and capacity including NUL. Returns bytes excluding NUL or zero on failure. */
int packetJson(const Capture& capture, const char* name, const char* key,
               uint64_t timestampMs, bool rawOnly, char* json, size_t capacity);

/// Serialize online or offline status with UTC milliseconds and a bounded output.
int statusJson(const char* name, const char* key,
               const char* radio, uint64_t timestampMs, bool online, bool repeating,
               const NodeStatus& status, char* json, size_t capacity);

/// Accept a verified, received repeater advert from another identity and fill neighbor.
bool readNeighbor(const Capture& capture, const uint8_t* localKey, Neighbor& neighbor);
/// Recognize an original local transmission without counting relayed adverts.
bool isSelfAdvert(const Capture& capture, const uint8_t* localKey);
/// Move a known neighbor to the front or insert it, marking overflow when full.
void recordNeighbor(NeighborSnapshot& snapshot, const Neighbor& neighbor);
/// Discard passive entries older than four days of uptime.
void expireNeighbors(NeighborSnapshot& snapshot, uint64_t now);
/** Use Unix milliseconds for the report and monotonic milliseconds for neighbor ages. */
int neighborsJson(const NeighborSnapshot& snapshot, const char* name, const char* key,
                  uint64_t timestampMs, uint64_t monotonicMs, char* json, size_t capacity);

}
