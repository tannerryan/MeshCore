#pragma once

#include <MeshCore.h>
#include <stddef.h>
#include <stdint.h>

namespace observer {

constexpr size_t BrokerCount = 6;
constexpr size_t TopicSize = 256;
constexpr char DefaultNtpHost[] = "time.cloudflare.com";
constexpr char FallbackNtpHost[] = "time.google.com";

/// Publication policy for each broker slot.
enum TxMode : uint8_t { TxOff, TxOn, TxAdvert };

/// Selection policy for passive neighbor reports.
enum NeighborMode : uint8_t { NeighborsAuto, NeighborsOn, NeighborsOff };

/// Per-slot topic and report switches stored with the observer configuration.
struct BrokerOptions {
  char topic[96];
  uint8_t neighbors;
  uint8_t rxDisabled;
  uint8_t packetsDisabled;
};

/// Shared reporting options and per-slot overrides.
struct Options {
  BrokerOptions slots[BrokerCount];
  char origin[32];
  uint16_t neighborHours;
  uint8_t statusMinutes;
  uint8_t neighbors;
};

/// Stored broker endpoint, credentials and packet filters for one slot.
struct BrokerConfig {
  char preset[26];
  char uri[115];
  char audience[96];
  char username[68];
  char password[97];
  char token[97];
  char region[13];
  uint16_t filter;
  uint8_t raw;
  uint8_t tx;
};

/// Versioned NVS record for broker, network and reporting settings.
struct Config {
  uint32_t version;
  uint8_t identityKey[PUB_KEY_SIZE];
  char region[13];
  char wifiSsid[33];
  char wifiPassword[65];
  char owner[65];
  char email[65];
  char ntp[96];
  uint8_t statusDisabled;
  BrokerConfig brokers[BrokerCount];
  Options options;
};

/// Resolved connection settings for a selected preset or custom endpoint.
struct BrokerEndpoint {
  const char* uri;
  const char* audience;
  uint32_t lifetime;
  bool retain;
  bool meshRank;
  bool passwordAuth;
  bool plaintext;
  bool publicKeyUsername;
  uint16_t keepAlive;
};

/// Stagger signed-login lifetimes in seconds by slot. Returns zero for an invalid slot.
uint32_t tokenLifetime(uint32_t base, size_t slot);
/// Return the Unix second for proactive renewal, or zero when renewal is unnecessary.
uint64_t renewalTime(const char* preset, uint64_t issued, uint32_t lifetime);
/// Load settings for the current identity. Use disabled slots when missing or rejected.
bool load(Config& config, const uint8_t (&identityKey)[PUB_KEY_SIZE], TxMode defaultTx = TxOff);
/** Return true only for a valid configuration written in full to NVS. */
bool save(const Config& config);
/// Clear the observer namespace and verify the settings record is gone.
bool eraseSavedConfig();
/// Resolve a configured preset or URI. Returns false when it cannot be used.
bool endpoint(const BrokerConfig& config, BrokerEndpoint& result);
/// Resolve the region actually used in a slot's publication topics.
const char* effectiveRegion(const Config& config, size_t slot);
/// Validate and apply one local setting in memory. Accept a repeated value.
bool configure(Config& config, const char* setting, const char* value);
/// Return whether queued captures must be discarded for this slot.
bool invalidatesCaptures(const Config& current, const Config& next, size_t slot);
/// Stop the old outbox on status or neighbor opt-out while keeping permitted captures.
bool disablesReports(const Config& current, const Config& next, size_t slot);
/// Resolve node and slot neighbor switches against the selected preset.
bool wantsNeighbors(const BrokerConfig& broker, uint8_t nodeMode, uint8_t slotMode);
/** Expand supported markers into a bounded publish topic. Reject wildcards and overflow. */
bool expandTopic(const char* pattern, const char* region, const char* device, const char* token,
                 const char* type, char (&topic)[TopicSize]);
/// Print TLS and explicitly plaintext preset names on the local console.
void printPresets();

}
