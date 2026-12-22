#pragma once

#include <stddef.h>
#include <stdint.h>

namespace observer {

constexpr size_t BrokerCount = 6;
constexpr size_t TopicSize = 256;

enum NeighborMode : uint8_t { NeighborsAuto, NeighborsOn, NeighborsOff };

struct BrokerOptions {
  char topic[96];
  uint8_t neighbors;
  uint8_t rxDisabled;
  uint8_t packetsDisabled;
};

struct Options {
  BrokerOptions slots[BrokerCount];
  char origin[32];
  uint16_t neighborHours;
  uint8_t statusMinutes;
  uint8_t neighbors;
};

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

struct Config {
  uint32_t version;
  char region[13];
  char wifiSsid[33];
  char wifiPassword[65];
  char owner[65];
  char email[65];
  char ntp[96];
  BrokerConfig brokers[BrokerCount];
  Options options;
};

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

uint32_t tokenLifetime(uint32_t base, size_t slot);
uint64_t renewalTime(const char* preset, uint64_t issued, uint32_t lifetime);
/** Default to disabled slots when absent. A malformed stored record also returns false. */
bool load(Config& config);
/** Return true only for a valid configuration written in full to NVS. */
bool save(const Config& config);
bool endpoint(const BrokerConfig& config, BrokerEndpoint& result);
bool configure(Config& config, const char* setting, const char* value);
/** Discard queued frames for this slot when their destination or reporting context changes. */
bool invalidatesCaptures(const Config& current, const Config& next, size_t slot);
bool wantsNeighbors(const BrokerConfig& broker, uint8_t nodeMode, uint8_t slotMode);
/** Expand supported markers into a bounded publish topic. Reject wildcards and overflow. */
bool expandTopic(const char* pattern, const char* region, const char* device, const char* token,
                 const char* type, char (&topic)[TopicSize]);
void printPresets();

}
