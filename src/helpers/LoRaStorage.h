#pragma once

#include "FileSnapshot.h"
#include "LoRaProfile.h"

namespace lora {

// The permission and the settings share one snapshot. Only a verified primary
// can authorize transmission. Backups and role changes can recover settings.
enum class State { Unknown, Off, On, Fault };
enum class Revocation { Saved, Fallback, Failed };

constexpr char RevokedPath[] = "/tx_revoked";
constexpr char RevokedBackup[] = "/tx_revoked.bak";
constexpr char RevokedValue[] = "off\n";

inline bool revoked(FILESYSTEM* fs) {
  return !file_snapshot::missing(fs, RevokedPath) || !file_snapshot::missing(fs, RevokedBackup);
}

inline bool validRevocation(FILESYSTEM* fs) {
  File file = fs->open(RevokedPath);
  uint8_t value[sizeof(RevokedValue) - 1];
  const bool valid = file && file.size() == sizeof(value) &&
                     file.read(value, sizeof(value)) == sizeof(value) &&
                     memcmp(value, RevokedValue, sizeof(value)) == 0;
  if (file) file.close();
  return valid;
}

inline bool saveRevocation(FILESYSTEM* fs) {
  if (validRevocation(fs)) return true;
  return file_snapshot::save(fs, RevokedPath, [](File& file) {
    return file.write(reinterpret_cast<const uint8_t*>(RevokedValue),
                      sizeof(RevokedValue) - 1) == sizeof(RevokedValue) - 1;
  }, [](File& file) {
    uint8_t value[sizeof(RevokedValue) - 1];
    return file.size() == sizeof(value) && file.read(value, sizeof(value)) == sizeof(value) &&
           memcmp(value, RevokedValue, sizeof(value)) == 0;
  }) && validRevocation(fs);
}

inline bool clearRevocation(FILESYSTEM* fs) {
  return (!revoked(fs) || file_snapshot::remove(fs, RevokedPath)) &&
         file_snapshot::missing(fs, RevokedPath) && file_snapshot::missing(fs, RevokedBackup);
}

inline uint32_t checksum(uint32_t crc, const void* data, size_t len) {
  auto bytes = static_cast<const uint8_t*>(data);
  while (len--) {
    crc ^= *bytes++;
    for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0);
  }
  return crc;
}

inline uint32_t seed(const char* role, const LoRaProfile& p) {
  uint32_t crc = checksum(~0U, role, strlen(role));
  crc = checksum(crc, &p.freq, sizeof(p.freq));
  crc = checksum(crc, &p.bw, sizeof(p.bw));
  const uint8_t fields[] = {p.sf, p.cr, static_cast<uint8_t>(p.power)};
  return checksum(crc, fields, sizeof(fields));
}

class Writer : public Stream {
  File& file;
public:
  uint32_t crc;
  bool good = true;

  Writer(File& f, uint32_t start) : file(f), crc(start) {}
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override { file.flush(); }
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* bytes, size_t count) override {
    crc = checksum(crc, bytes, count);
    size_t written = file.write(bytes, count);
    if (written != count) good = false;
    return written;
  }
};

constexpr size_t TailSize = sizeof(",txgrant:\"000000000\"}") - 1;

inline void tail(char* out, uint32_t crc, bool enabled) {
  const uint8_t flag = enabled ? 1 : 0;
  snprintf(out, TailSize + 1, ",txgrant:\"%u%08lx\"}", unsigned(flag),
           (unsigned long)~checksum(crc, &flag, 1));
}

#if defined(ARDUINO_ARCH_ESP32)
constexpr size_t BindingSize = sizeof(",txid:\"\"") - 1 + PUB_KEY_SIZE * 2;
inline bool binding(char (&out)[BindingSize + 1]) {
  const auto* key = m7::verifiedKey();
  if (!key) return false;
  strcpy(out, ",txid:\"");
  for (unsigned i = 0; i < PUB_KEY_SIZE; ++i) sprintf(out + 7 + 2 * i, "%02x", key[i]);
  strcpy(out + BindingSize - 1, "\"");
  return true;
}
#endif

inline State verify(File& file, uint32_t start) {
  if (!file || file.size() <= TailSize || !file.seek(0)) return State::Unknown;
  size_t remaining = file.size() - TailSize;
  uint8_t buf[64];
  while (remaining) {
    const size_t count = remaining < sizeof(buf) ? remaining : sizeof(buf);
    if (file.read(buf, count) != count) return State::Unknown;
    start = checksum(start, buf, count);
    remaining -= count;
  }
  if (file.read(buf, TailSize) != TailSize) return State::Unknown;
  char expected[TailSize + 1];
  tail(expected, start, true);
  if (memcmp(buf, expected, TailSize) == 0) {
#if defined(ARDUINO_ARCH_ESP32)
    char id[BindingSize + 1];
    uint8_t stored[BindingSize];
    if (!binding(id) || file.size() < BindingSize + TailSize ||
        !file.seek(file.size() - BindingSize - TailSize) ||
        file.read(stored, BindingSize) != BindingSize || memcmp(stored, id, BindingSize)) return State::Off;
#endif
    return State::On;
  }
  tail(expected, start, false);
  return memcmp(buf, expected, TailSize) == 0 ? State::Off : State::Unknown;
}

inline bool committedOff(FILESYSTEM* fs, const char* path, const char* role, const LoRaProfile& p) {
  File file = fs->open(path);
  const bool off = file && verify(file, seed(role, p)) == State::Off;
  if (file) file.close();
  char backup[64];
  return off && file_snapshot::suffixPath(backup, path, ".bak") &&
         file_snapshot::missing(fs, backup);
}

template<class Save>
Revocation revoke(FILESYSTEM* fs, const char* path, const char* role,
                  const LoRaProfile& p, Save save) {
  if (validRevocation(fs) || committedOff(fs, path, role, p)) return Revocation::Saved;
  if (save() && committedOff(fs, path, role, p)) return Revocation::Saved;
  return saveRevocation(fs) ? Revocation::Fallback : Revocation::Failed;
}

template<typename Serialize>
bool save(FILESYSTEM* fs, const char* path, const char* role, const LoRaProfile& p,
          bool enabled, Serialize serialize, ConfigSerializer* config = nullptr,
          State (*checkPrevious)(File&, const char*) = nullptr) {
  if (enabled && !p.valid()) return false;
  const uint32_t start = seed(role, p);
  const State expected = enabled ? State::On : State::Off;
  bool pending = true;
  const bool saved = file_snapshot::save(fs, path, [&](File& file) {
    Writer writer(file, start);
    if (!serialize(writer) || !writer.good) return false;
#if defined(ARDUINO_ARCH_ESP32)
    if (enabled) {
      char id[BindingSize + 1];
      if (!binding(id) || writer.write(reinterpret_cast<uint8_t*>(id), BindingSize) != BindingSize) return false;
    }
#endif
    char suffix[TailSize + 1];
    tail(suffix, writer.crc, enabled);
    return file.write(reinterpret_cast<uint8_t*>(suffix), TailSize) == TailSize;
  }, [&](File& file) {
    const bool checkingNew = pending;
    pending = false;
    if (!checkingNew) return !checkPrevious || checkPrevious(file, role) != State::Fault;
    return (!config || config->loadSerial(file, false)) && verify(file, start) == expected;
  });
  if (!saved) return false;
  File committed = fs->open(path);
  const bool ok = verify(committed, start) == expected;
  if (committed) committed.close();
  return ok;
}

template<class Prefs>
State checkConfig(File& file, const char* role) {
  Prefs check;
  if (!check.loadSerial(file)) return State::Fault;
  const auto profile = LoRaProfile::from(check);
  const auto grant = verify(file, seed(role, profile));
  if (grant != State::Unknown) return grant;

  // The primary volume is shared when switching roles.
  const char* roles[] = {"companion", "repeater", "room_server", "sensor", "observer"};
  for (const char* other : roles) {
    if (strcmp(role, other) && verify(file, seed(other, profile)) != State::Unknown) return State::Unknown;
  }
  return State::Fault;
}

template<class Prefs>
bool saveConfig(FILESYSTEM* fs, const char* role, Prefs& prefs, bool enabled) {
  return save(fs, "/prefs.json", role, LoRaProfile::from(prefs), enabled,
              [&](Stream& s) { return prefs.saveSerial(s, false); }, &prefs, checkConfig<Prefs>);
}

template<class Prefs>
bool loadConfig(FILESYSTEM* fs, const char* role, Prefs& prefs, State& state) {
  state = State::Unknown;
  const char* paths[] = {"/prefs.json", "/prefs.json.bak"};
  for (const char* path : paths) {
    if (file_snapshot::missing(fs, path)) continue;
    state = State::Fault;
    File file = fs->open(path);
    if (!file) continue;
    const auto grant = checkConfig<Prefs>(file, role);
    const bool loaded = grant != State::Fault && file.seek(0) && prefs.loadSerial(file);
    file.close();
    if (loaded) {
      state = path == paths[0] ? (revoked(fs) ? State::Off : grant) : State::Unknown;
      return true;
    }
    if (grant != State::Fault) break;
  }
  return false;
}

template<class Driver, class Save>
bool command(Driver& driver, FILESYSTEM* fs, const char* path, const char* role,
             const LoRaProfile& p, const char* text, char* reply, bool local, Save save) {
  if (local && strcmp(text, "get radio.health") == 0) {
    driver.formatReceiverHealth(reply, 80);
    return true;
  }
  if (strcmp(text, "get lora.tx") == 0) {
    strcpy(reply, driver.txAllowed() ? "> on" : "> off");
    return true;
  }
  const bool enable = strcmp(text, "lora tx confirm") == 0;
  if (!enable && strcmp(text, "lora tx off") != 0) return false;
#ifdef OBSERVER_ONLY
  strcpy(reply, "Error: receive-only observer");
#else
  if (!local) {
    strcpy(reply, "Error: local console required");
  } else if (enable && !driver.ready(p)) {
    strcpy(reply, "Error: check radio settings and reboot");
  } else {
    if (!enable) {
      driver.disableTx();
      switch (revoke(fs, path, role, p, [&]() { return save(false); })) {
        case Revocation::Saved: strcpy(reply, "OK - LoRa TX off"); break;
        case Revocation::Fallback: strcpy(reply, "TX off persisted (settings save failed)"); break;
        case Revocation::Failed: strcpy(reply, "Error: TX off locally, save failed. Check after reboot"); break;
      }
    } else if (!save(true) || !clearRevocation(fs)) {
      driver.disableTx();
      strcpy(reply, "Error: TX off locally, save failed. Check after reboot");
    } else if (!driver.authorize(p)) {
      strcpy(reply, "Error: TX unavailable");
    } else {
      strcpy(reply, "OK - LoRa TX on");
    }
  }
#endif
  return true;
}

}
