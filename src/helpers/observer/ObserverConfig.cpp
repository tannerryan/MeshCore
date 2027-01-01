#include "ObserverConfig.h"
#include "../SettingsValidation.h"
#include "../UTF8Helpers.h"

#include <Arduino.h>
#include <Preferences.h>
#include <ctype.h>
#include <string.h>

namespace observer {
namespace {

constexpr uint32_t ConfigVersion = 1;
constexpr char ConfigNamespace[] = "mqtt-observer";

/// TLS broker preset with signed-login and publication policy.
struct Preset {
  const char* name;
  const char* uri;
  const char* audience;
  uint32_t lifetime;
  bool retain;
  bool meshRank;
};

// TLS presets. Plaintext endpoints require a separate explicit selection.
constexpr Preset Presets[] = {
  {"analyzer-us", "wss://mqtt-us-v1.letsmesh.net:443/mqtt", "mqtt-us-v1.letsmesh.net", 86400, true, false},
  {"analyzer-eu", "wss://mqtt-eu-v1.letsmesh.net:443/mqtt", "mqtt-eu-v1.letsmesh.net", 86400, true, false},
  {"meshtexas", "wss://mqtt.meshtexas.org:443/mqtt", "mqtt.meshtexas.org", 86400, true, false},
  {"meshmapper", "wss://mqtt.meshmapper.net:443/mqtt", "mqtt.meshmapper.net", 86400, true, false},
  {"meshrank", "mqtts://meshrank.net:8883", "", 0, false, true},
  {"waev", "wss://mqtt.waev.app:443/mqtt", "mqtt.waev.app", 3300, false, false},
  {"nz-analyzer", "wss://meshcore-mqtt-1.baird.io:443", "meshcore-mqtt-1.baird.io", 86400, true, false},
  {"meshomatic", "wss://us-east.meshomatic.net:443/mqtt", "us-east.meshomatic.net", 86400, true, false},
  {"cascadiamesh", "wss://mqtt-v1.cascadiamesh.org:443/mqtt", "mqtt-v1.cascadiamesh.org", 86400, true, false},
  {"chimesh", "wss://mqtt.chimesh.org:443", "mqtt.chimesh.org", 86400, true, false},
  {"meshat.se", "wss://meshcore-mqtt.meshat.se:443", "meshcore-mqtt.meshat.se", 86400, true, false},
  {"coloradomesh", "wss://mqtt.meshcore.coloradomesh.org:443", "mqtt.meshcore.coloradomesh.org", 86400, true, false},
  {"dutchmeshcore-1", "wss://collector1.dutchmeshcore.nl:443/mqtt", "collector1.dutchmeshcore.nl", 86400, true, false},
  {"dutchmeshcore-2", "wss://collector2.dutchmeshcore.nl:443/mqtt", "collector2.dutchmeshcore.nl", 86400, true, false},
  {"meshcore-ca-1", "wss://mqtt1.meshcore.ca:443/mqtt", "mqtt1.meshcore.ca", 86400, true, false},
  {"meshcore-ca-2", "wss://mqtt2.meshcore.ca:443/mqtt", "mqtt2.meshcore.ca", 86400, true, false},
  {"meshcore-fi", "wss://mc-mqtt.meshcore.fi:443/", "mc-mqtt.meshcore.fi", 86400, true, false},
  {"okimesh-1", "wss://mqtt1.okimesh.org:9002/mqtt", "mqtt1.okimesh.org", 86400, true, false},
  {"okimesh-2", "wss://mqtt2.okimesh.org:9002/mqtt", "mqtt2.okimesh.org", 86400, true, false},
  {"inwmesh", "mqtts://scope.inwmesh.org:8883", "", 86400, true, false},
  {"bostonmesh", "wss://mqttmc01.bostonme.sh:443/mqtt", "mqttmc01.bostonme.sh", 86400, true, false},
  {"rflab", "wss://mqtt.rflab.io:443", "mqtt.rflab.io", 86400, true, false},
  {"ipnt.uk", "wss://mqtt.ipnt.uk:443", "mqtt.ipnt.uk", 86400, true, false},
  {"flmesh", "wss://mcmqtt.jntconnections.com:443", "mcmqtt.jntconnections.com", 86400, true, false},
  {"corecomms", "wss://mqtt.corecomms.net:443/mqtt", "mqtt.corecomms.net", 86400, true, false},
  {"wcmesh", "wss://mqtt.wcmesh.com:443", "mqtt.wcmesh.com", 86400, true, false},
  {"atvirastinklas", "wss://mqtt-mc.atvirastinklas.lt:443", "mqtt-mc.atvirastinklas.lt", 86400, true, false},
  {"gomesh", "wss://mqtt.gomesh.dev:443", "mqtt.gomesh.dev", 86400, true, false},
  {"idahomesh", "wss://mqtt.idahomesh.org:443/mqtt", "mqtt.idahomesh.org", 86400, true, false},
  {"ntxmesh", "wss://ntxmesh.dhovin.me:8883", "ntxmesh.dhovin.me", 86400, true, false},
  {"bsmesh", "wss://mqtt.bsmesh.de:8885", "mqtt.bsmesh.de", 86400, true, false},
  {"marwoj", "mqtts://mqtt.marwoj.net:8883", "mqtt.marwoj.net", 86400, true, false},
  {"sacmesh", "wss://mqtt.sacmesh.org:443/", "mqtt.sacmesh.org", 86400, true, false},
  {"upstatemesh", "wss://mqtt.upst8me.sh:443/mqtt", "mqtt.upst8me.sh", 86400, true, false},
  {"comchan", "wss://obs.comchan.net:443/", "obs.comchan.net", 86400, true, false},
  {"virginiamesh", "wss://mqtt.virginiamesh.com:8883", "", 86400, true, false},
  {"meshcore-analyzer-eu", "wss://mqtt.meshcore-analyzer.eu:443", "mqtt.meshcore-analyzer.eu", 86400, true, false},
  {"nodakmesh", "wss://mqtt.nodakmesh.org:443", "mqtt.nodakmesh.org", 86400, true, false},
  {"westmichmesh", "wss://mqtt.westmichmesh.org:443", "mqtt.westmichmesh.org", 86400, true, false},
  {"meshsonar", "wss://mqtt.meshsonar.com:443/mqtt", "mqtt.meshsonar.com", 86400, true, false},
};

/// Explicit plaintext broker preset and its authentication policy.
struct PlaintextPreset {
  const char* name;
  const char* uri;
  bool passwordAuth;
  bool publicKeyUsername;
  uint16_t keepAlive;
};

constexpr PlaintextPreset PlaintextPresets[] = {
  {"tennmesh", "mqtt://mqtt.tennmesh.com:1883", true, false, 55},
  {"nashmesh", "mqtt://mqtt.nashme.sh:1883", true, false, 55},
  {"ctmesh", "mqtt://mqtt.ctmesh.org:1883", true, false, 60},
  {"eastidahomesh", "mqtt://live.eastidahomesh.com:1883", false, false, 55},
  {"mesh-chaun14", "mqtt://mqtt.mesh.chaun14.fr:1884", true, true, 60},
};

/// Find a TLS preset by exact name.
const Preset* findPreset(const char* name) {
  for (const Preset& preset : Presets) {
    if (strcmp(name, preset.name) == 0) return &preset;
  }
  return nullptr;
}

/// Find an explicitly plaintext preset by exact name.
const PlaintextPreset* findPlaintextPreset(const char* name) {
  for (const auto& preset : PlaintextPresets) {
    if (strcmp(name, preset.name) == 0) return &preset;
  }
  return nullptr;
}

/// Region identifiers allow letters, digits, underscores and hyphens.
bool regionCode(const char* text) {
  for (; *text; ++text) {
    const unsigned char c = *text;
    if (!isalnum(c) && c != '_' && c != '-') return false;
  }
  return true;
}

/// MQTT publish topics and tokens may contain punctuation but no wildcards.
bool topicText(const char* text) {
  const size_t length = strlen(text);
  return !strpbrk(text, "+#") && mesh::validUtf8PrefixLength(text, length) == length;
}

/// Recognize MQTT or WebSocket URIs without TLS.
bool isPlaintext(const char* uri) {
  return strncmp(uri, "mqtt://", 7) == 0 || strncmp(uri, "ws://", 5) == 0;
}

/// Reject malformed or credential-bearing broker URIs.
bool brokerUri(const char* uri) {
  const char* host;
  if (strncmp(uri, "wss://", 6) == 0) {
    host = uri + 6;
  } else if (strncmp(uri, "mqtts://", 8) == 0) {
    host = uri + 8;
  } else if (isPlaintext(uri)) {
    host = strstr(uri, "://") + 3;
  } else {
    return false;
  }
  const char* end = host + strcspn(host, "/?");
  if (host == end || *host == ':') return false;
  if (*host == '[') {
    const char* close = strchr(host, ']');
    if (!close || close == host + 1 || close >= end ||
        (close + 1 != end && close[1] != ':')) return false;
  }
  for (; *host; ++host) {
    if (*host <= 0x20 || *host == '@' || *host == '#' || *host == 92) return false;
  }
  return true;
}

template<size_t N>
/// Require a NUL byte within a fixed stored field.
bool terminated(const char (&text)[N]) {
  return memchr(text, 0, N) != nullptr;
}

template<size_t N>
/// Copy a bounded printable setting after clearing the destination.
bool assign(char (&dest)[N], const char* value) {
  const size_t len = strlen(value);
  if (len >= N) return false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value); *p; ++p) {
    if (*p < 0x20 || *p == 0x7f) return false;
  }
  memset(dest, 0, N);
  memcpy(dest, value, len);
  return true;
}

/// Validate and uppercase a bounded region identifier.
bool setRegion(char (&dest)[13], const char* value) {
  if (!regionCode(value) || !assign(dest, value)) return false;
  for (char* p = dest; *p; ++p) *p = toupper(static_cast<unsigned char>(*p));
  return true;
}

/// Parse an on/off setting without changing it on failure.
bool boolean(uint8_t& dest, const char* value) {
  if (strcmp(value, "on") == 0) dest = 1;
  else if (strcmp(value, "off") == 0) dest = 0;
  else return false;
  return true;
}

/// Parse auto/on/off neighbor selection.
bool neighborMode(uint8_t& dest, const char* value) {
  if (strcmp(value, "auto") == 0) dest = NeighborsAuto;
  else if (strcmp(value, "on") == 0) dest = NeighborsOn;
  else if (strcmp(value, "off") == 0) dest = NeighborsOff;
  else return false;
  return true;
}

/// Parse an unsigned decimal within inclusive limits, returning zero on failure.
unsigned parseInterval(const char* value, unsigned minimum, unsigned maximum) {
  if (!isdigit(static_cast<unsigned char>(*value))) return 0;
  char* end;
  const unsigned long interval = strtoul(value, &end, 10);
  return !*end && interval >= minimum && interval <= maximum ? interval : 0;
}

/// Parse a comma-separated packet type mask or all/none.
bool setFilter(uint16_t& dest, const char* value) {
  if (strcmp(value, "all") == 0 || !*value) {
    dest = 0xffff;
    return true;
  }
  if (strcmp(value, "none") == 0) {
    dest = 0;
    return true;
  }
  uint16_t filter = 0;
  for (const char* p = value; *p;) {
    static constexpr const char* names[16] = {
      "req", "response", "txt_msg", "ack", "advert", "grp_txt", "grp_data", "anon_req",
      "path", "trace", "multipart", "control", "12", "13", "14", "raw_custom"
    };
    const char* end = strchr(p, ',');
    if (!end) end = p + strlen(p);
    const size_t length = end - p;
    if (!length) return false;
    unsigned type = 16;
    if (length <= 2 && isdigit(static_cast<unsigned char>(p[0])) &&
        (length == 1 || isdigit(static_cast<unsigned char>(p[1])))) {
      type = length == 1 ? p[0] - '0' : (p[0] - '0') * 10 + (p[1] - '0');
    } else {
      for (unsigned i = 0; i < 16; ++i) {
        if (strlen(names[i]) == length && memcmp(names[i], p, length) == 0) {
          type = i;
          break;
        }
      }
    }
    if (type >= 16) return false;
    filter |= 1U << type;
    if (!*end) break;
    if (*end != ',' || !end[1]) return false;
    p = end + 1;
  }
  dest = filter;
  return true;
}

}

uint32_t tokenLifetime(uint32_t base, size_t slot) {
  const uint32_t step = base / 20 < 300 ? base / 20 : 300;
  return slot < BrokerCount ? base - slot * step : 0;
}

uint64_t renewalTime(const char* preset, uint64_t issued, uint32_t lifetime) {
  // Waev checks expiry only on connection. Each reconnect obtains a new token.
  if (!lifetime || strcmp(preset, "waev") == 0) return 0;
  uint32_t margin = lifetime / 10;
  if (margin < 60) margin = 60;
  if (margin > 300) margin = 300;
  return issued + (lifetime > margin ? lifetime - margin : 0);
}

bool endpoint(const BrokerConfig& config, BrokerEndpoint& result) {
  if (strcmp(config.preset, "custom") == 0 && brokerUri(config.uri)) {
    const bool plaintext = isPlaintext(config.uri);
    if (plaintext && config.audience[0]) return false;
    result = {config.uri, config.audience, 86400, false, false,
              !config.audience[0] && (config.username[0] || config.password[0]), plaintext, false, 45};
    return true;
  }
  if (const Preset* preset = findPreset(config.preset)) {
    const bool passwordAuth = strcmp(preset->name, "inwmesh") == 0;
    result = {preset->uri, preset->audience, preset->lifetime, preset->retain, preset->meshRank,
              passwordAuth, false, false, static_cast<uint16_t>(preset->meshRank ? 45 : 55)};
    return true;
  }
  if (const auto* preset = findPlaintextPreset(config.preset)) {
    result = {preset->uri, "", 0, true, false, preset->passwordAuth, true,
              preset->publicKeyUsername, preset->keepAlive};
    return true;
  }
  return false;
}

static bool standardRegion(const char* code) {
  if (strlen(code) != 3 || strcmp(code, "XXX") == 0) return false;
  for (; *code; ++code) {
    if (!((*code >= 'A' && *code <= 'Z') || (*code >= '0' && *code <= '9'))) return false;
  }
  return true;
}

const char* effectiveRegion(const Config& config, size_t slot) {
  const auto& broker = config.brokers[slot];
  const char* pattern = config.options.slots[slot].topic;
  if (pattern[0]) {
    if (!strstr(pattern, "{iata}")) return "";
    return standardRegion(broker.region) ? broker.region : config.region;
  }
  if (!strcmp(broker.preset, "meshrank")) return "";
  if (standardRegion(broker.region)) return broker.region;
  return standardRegion(config.region) ? config.region : "";
}

bool invalidatesCaptures(const Config& current, const Config& next, size_t slot) {
  const auto& a = current.options.slots[slot];
  const auto& b = next.options.slots[slot];
  const auto& oldSlot = current.brokers[slot];
  const auto& newSlot = next.brokers[slot];
  return memcmp(&oldSlot, &newSlot, offsetof(BrokerConfig, region)) ||
         oldSlot.filter != newSlot.filter || oldSlot.raw != newSlot.raw || oldSlot.tx != newSlot.tx ||
         strcmp(a.topic, b.topic) || a.rxDisabled != b.rxDisabled || a.packetsDisabled != b.packetsDisabled ||
         strcmp(effectiveRegion(current, slot), effectiveRegion(next, slot)) ||
         strcmp(current.owner, next.owner) || strcmp(current.email, next.email) ||
         strcmp(current.options.origin, next.options.origin);
}

bool disablesReports(const Config& current, const Config& next, size_t slot) {
  return (!current.statusDisabled && next.statusDisabled) ||
         (wantsNeighbors(current.brokers[slot], current.options.neighbors, current.options.slots[slot].neighbors) &&
          !wantsNeighbors(next.brokers[slot], next.options.neighbors, next.options.slots[slot].neighbors));
}

bool wantsNeighbors(const BrokerConfig& broker, uint8_t nodeMode, uint8_t slotMode) {
  if (nodeMode == NeighborsOff || slotMode == NeighborsOff) return false;
  if (nodeMode == NeighborsOn || slotMode == NeighborsOn) return true;
  static constexpr const char* presets[] = {
    "cascadiamesh", "chimesh", "comchan", "meshat.se", "meshmapper", "rflab", "virginiamesh"
  };
  for (const char* preset : presets) {
    if (strcmp(broker.preset, preset) == 0) return true;
  }
  return false;
}

bool expandTopic(const char* pattern, const char* region, const char* device, const char* token,
                 const char* type, char (&topic)[TopicSize]) {
  const char* const markers[] = {"{iata}", "{device}", "{token}", "{type}"};
  const char* const values[] = {region, device, token, type};
  size_t used = 0;
  topic[0] = 0;
  for (const char* p = pattern; *p;) {
    const char* value = p;
    size_t length = 1;
    size_t consumed = 1;  // Unrecognized markers are literal text.
    if (*p == '{') {
      for (size_t i = 0; i < sizeof(markers) / sizeof(*markers); ++i) {
        const size_t width = strlen(markers[i]);
        if (strncmp(p, markers[i], width) == 0) {
          value = values[i];
          length = strlen(value);
          consumed = width;
          break;
        }
      }
    }
    p += consumed;
    if (length >= sizeof(topic) - used) {
      topic[0] = 0;
      return false;
    }
    memcpy(topic + used, value, length);
    used += length;
  }
  topic[used] = 0;
  if (!topicText(topic)) topic[0] = 0;
  return topic[0] != 0;
}

/// Validate every stored field and selected broker before using the NVS record.
static bool valid(const Config& config) {
  if (config.version != ConfigVersion || !terminated(config.region) ||
      !terminated(config.wifiSsid) || !terminated(config.wifiPassword) ||
      !settings::validWifiPassword(config.wifiPassword) ||
      !terminated(config.owner) || !terminated(config.email) || !terminated(config.ntp) ||
      !regionCode(config.region) || !config.ntp[0] || !terminated(config.options.origin) ||
      config.options.neighbors > NeighborsOff || config.options.statusMinutes > 60 || config.statusDisabled > 1 ||
      (config.options.neighborHours && (config.options.neighborHours < 12 || config.options.neighborHours > 336))) return false;
  for (size_t i = 0; i < BrokerCount; ++i) {
    const auto& broker = config.brokers[i];
    const auto& options = config.options.slots[i];
    if (!terminated(broker.preset) || !terminated(broker.uri) || !terminated(broker.audience) ||
        !terminated(broker.username) || !terminated(broker.password) || !terminated(broker.token) ||
        !terminated(broker.region) || broker.raw > 1 || broker.tx > TxAdvert ||
        !regionCode(broker.region) || !topicText(broker.token) || !terminated(options.topic) ||
        options.neighbors > NeighborsOff || options.rxDisabled > 1 || options.packetsDisabled > 1) return false;
    if (!broker.preset[0] || strcmp(broker.preset, "none") == 0) continue;
    BrokerEndpoint target;
    if (!endpoint(broker, target)) return false;
    if (target.passwordAuth && ((!target.publicKeyUsername && !broker.username[0]) ||
                                (strcmp(broker.preset, "custom") != 0 && !broker.password[0]))) return false;
    if (target.meshRank) {
      if (!broker.token[0] || broker.raw) return false;
    } else if (!options.topic[0] && !effectiveRegion(config, i)[0]) {
      return false;
    }
    if (options.topic[0]) {
      constexpr char key[] = "0000000000000000000000000000000000000000000000000000000000000000";
      char topic[TopicSize];
      const char* region = effectiveRegion(config, i);
      if (strcmp(broker.preset, "custom") != 0 ||
          !expandTopic(options.topic, region, key, broker.token, "neighbors", topic)) return false;
    }
  }
  return true;
}

bool load(Config& config, const uint8_t (&identityKey)[PUB_KEY_SIZE], TxMode defaultTx) {
  Preferences prefs;
  const size_t size = prefs.begin(ConfigNamespace, true) ? prefs.getBytesLength("config") : 0;
  if (size == sizeof(config) &&
      prefs.getBytes("config", &config, sizeof(config)) == sizeof(config) &&
      memcmp(config.identityKey, identityKey, sizeof(identityKey)) == 0 && valid(config)) return true;
  memset(&config, 0, sizeof(config));
  config.version = ConfigVersion;
  memcpy(config.identityKey, identityKey, sizeof(identityKey));
  assign(config.ntp, DefaultNtpHost);
  for (auto& broker : config.brokers) {
    broker.filter = 0xffff;
    broker.tx = defaultTx;
  }
  return size == 0;
}

bool save(const Config& config) {
  Preferences prefs;
  return valid(config) && prefs.begin(ConfigNamespace) &&
         prefs.putBytes("config", &config, sizeof(config)) == sizeof(config);
}

bool eraseSavedConfig() {
  Preferences prefs;
  return prefs.begin(ConfigNamespace) && prefs.clear() && !prefs.isKey("config");
}

bool configure(Config& config, const char* setting, const char* value) {
  if (strcmp(setting, "mqtt.iata") == 0) return setRegion(config.region, value);
  if (strcmp(setting, "mqtt.origin") == 0) return assign(config.options.origin, value);
  if (strcmp(setting, "mqtt.neighbors") == 0) return neighborMode(config.options.neighbors, value);
  if (strcmp(setting, "mqtt.status") == 0) {
    uint8_t enabled;
    if (!boolean(enabled, value)) return false;
    config.statusDisabled = !enabled;
    return true;
  }
  if (strcmp(setting, "mqtt.interval") == 0) {
    const unsigned interval = parseInterval(value, 1, 60);
    if (interval) config.options.statusMinutes = interval;
    return interval != 0;
  }
  if (strcmp(setting, "mqtt.neighbors.interval") == 0) {
    const unsigned interval = parseInterval(value, 12, 336);
    if (interval) config.options.neighborHours = interval;
    return interval != 0;
  }
  if (strcmp(setting, "mqtt.owner") == 0) {
    if (*value && strlen(value) != 64) return false;
    for (const char* p = value; *p; ++p) {
      if (!isxdigit(static_cast<unsigned char>(*p))) return false;
    }
    if (!assign(config.owner, value)) return false;
    for (char& c : config.owner) c = toupper(static_cast<unsigned char>(c));
    return true;
  }
  if (strcmp(setting, "mqtt.email") == 0) return assign(config.email, value);
  if (strcmp(setting, "mqtt.ntp") == 0) return *value && assign(config.ntp, value);
  if (strcmp(setting, "mqtt.wifi.ssid") == 0) {
    if (strcmp(config.wifiSsid, value) == 0) return true;
    if (!assign(config.wifiSsid, value)) return false;
    return assign(config.wifiPassword, "");
  }
  if (strcmp(setting, "mqtt.wifi.password") == 0) {
    return settings::validWifiPassword(value) && assign(config.wifiPassword, value);
  }
  if (strncmp(setting, "mqtt", 4) != 0 || setting[4] < '1' ||
      setting[4] > '0' + BrokerCount || setting[5] != '.') return false;
  const size_t index = setting[4] - '1';
  auto& broker = config.brokers[index];
  auto& options = config.options.slots[index];
  const char* field = setting + 6;
  if (strcmp(field, "preset") == 0) {
    if (strcmp(value, "none") != 0 && strcmp(value, "custom") != 0 &&
        !findPreset(value) && !findPlaintextPreset(value)) return false;
    if (strcmp(broker.preset, value) == 0) return true;
    if (!assign(broker.preset, value)) return false;
    assign(broker.uri, "");
    assign(broker.audience, "");
    assign(broker.username, "");
    assign(broker.password, "");
    assign(broker.token, "");
    assign(options.topic, "");
    return true;
  }
  if (strcmp(field, "server") == 0) {
    if (!brokerUri(value)) return false;
    if (strcmp(broker.uri, value) == 0) return true;
    if (!assign(broker.uri, value)) return false;
    assign(broker.audience, "");
    assign(broker.username, "");
    assign(broker.password, "");
    assign(broker.token, "");
    return true;
  }
  if (strcmp(field, "audience") == 0) {
    if (strcmp(broker.audience, value) == 0) return true;
    if (!assign(broker.audience, value)) return false;
    assign(broker.username, "");
    assign(broker.password, "");
    return true;
  }
  if (strcmp(field, "username") == 0) return assign(broker.username, value);
  if (strcmp(field, "password") == 0) return assign(broker.password, value);
  if (strcmp(field, "token") == 0) return topicText(value) && assign(broker.token, value);
  if (strcmp(field, "iata") == 0) return setRegion(broker.region, value);
  if (strcmp(field, "filter") == 0) return setFilter(broker.filter, value);
  if (strcmp(field, "topic") == 0) return strcmp(broker.preset, "custom") == 0 && assign(options.topic, value);
  if (strcmp(field, "neighbors") == 0) return neighborMode(options.neighbors, value);
  if (strcmp(field, "rx") == 0 || strcmp(field, "packets") == 0) {
    uint8_t enabled;
    if (!boolean(enabled, value)) return false;
    if (strcmp(field, "rx") == 0) options.rxDisabled = !enabled;
    else options.packetsDisabled = !enabled;
    return true;
  }
  if (strcmp(field, "raw") == 0) return boolean(broker.raw, value);
  if (strcmp(field, "tx") == 0) {
#ifdef OBSERVER_ONLY
    if (strcmp(value, "off") != 0) return false;
#endif
    if (!strcmp(value, "advert")) {
      broker.tx = TxAdvert;
      return true;
    }
    return boolean(broker.tx, value);
  }
  return false;
}

void printPresets() {
  Serial.print("none custom");
  for (const Preset& preset : Presets) {
    Serial.print(' ');
    Serial.print(preset.name);
  }
  Serial.print("\nPlaintext:");
  for (const auto& preset : PlaintextPresets) {
    Serial.print(' ');
    Serial.print(preset.name);
  }
  Serial.println();
}

}
