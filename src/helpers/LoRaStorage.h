#pragma once

#include "FileSnapshot.h"
#include "AirtimePrefs.h"
#include "LoRaProfile.h"
#ifdef NRF52_PLATFORM
#include "nrf52/MountFilesystem.h"
#endif

namespace lora {

/** Classification of a settings snapshot for one role and radio profile.
 * Only a verified primary classified On can restore transmission.
 */
enum class State { Unknown, Off, On, Unbound, Fault };
/// Result reported after a local TX disable has already stopped new sends.
enum class Revocation { Saved, Fallback, Failed };

constexpr char RevokedPath[] = "/tx_revoked";
constexpr char RevokedBackup[] = "/tx_revoked.bak";
constexpr char RevokedValue[] = "off\n";

/// Name the fallback marker for one settings file.
inline bool scopedRevokedPath(char (&out)[64], const char* settings) {
  const char* marker = nullptr;
  if (settings && strcmp(settings, "/prefs.json") == 0) marker = "/tx_rev_p";
  else if (settings && strcmp(settings, "/kiss_radio") == 0) marker = "/tx_rev_k";
  else if (settings && strcmp(settings, "/node_prefs") == 0) marker = "/tx_rev_t";
  if (!marker) return false;
  strcpy(out, marker);
  return true;
}

/// Treat either marker copy as a veto, including a damaged copy.
inline bool markerPresent(FILESYSTEM* fs, const char* path) {
  char backup[64];
  return !file_snapshot::suffixPath(backup, path, ".bak") ||
         !file_snapshot::missing(fs, path) || !file_snapshot::missing(fs, backup);
}

/// Require the exact verified Off marker in the primary file.
inline bool validMarker(FILESYSTEM* fs, const char* path) {
  File file = fs->open(path);
  uint8_t value[sizeof(RevokedValue) - 1];
  const bool valid = file && file.size() == sizeof(value) &&
                     file.read(value, sizeof(value)) == sizeof(value) &&
                     memcmp(value, RevokedValue, sizeof(value)) == 0;
  if (file) file.close();
  return valid;
}

/// Apply the global veto and any role-specific veto during boot.
inline bool revoked(FILESYSTEM* fs, const char* settings) {
  if (markerPresent(fs, RevokedPath)) return true;
  char path[64];
  return !scopedRevokedPath(path, settings) || markerPresent(fs, path);
}

/// Check either durable marker for this settings file.
inline bool validRevocation(FILESYSTEM* fs, const char* settings) {
  if (validMarker(fs, RevokedPath)) return true;
  char path[64];
  return scopedRevokedPath(path, settings) && validMarker(fs, path);
}

/// Write and read back one fallback marker. Avoid a repeat write.
inline bool saveMarker(FILESYSTEM* fs, const char* path) {
  if (validMarker(fs, path)) return true;
  return file_snapshot::save(fs, path, [](File& file) {
    return file.write(reinterpret_cast<const uint8_t*>(RevokedValue),
                      sizeof(RevokedValue) - 1) == sizeof(RevokedValue) - 1;
  }, [](File& file) {
    uint8_t value[sizeof(RevokedValue) - 1];
    return file.size() == sizeof(value) && file.read(value, sizeof(value)) == sizeof(value) &&
           memcmp(value, RevokedValue, sizeof(value)) == 0;
  }) && validMarker(fs, path);
}

/// Remove both copies and verify their absence.
inline bool removeMarker(FILESYSTEM* fs, const char* path) {
  char backup[64];
  return file_snapshot::suffixPath(backup, path, ".bak") &&
         file_snapshot::remove(fs, path) && file_snapshot::missing(fs, path) &&
         file_snapshot::missing(fs, backup);
}

/// Clear this grant's veto after preserving the global veto on other grant files.
inline bool clearRevocation(FILESYSTEM* fs, const char* settings) {
  char current[64];
  if (!scopedRevokedPath(current, settings)) return false;
  if (markerPresent(fs, RevokedPath)) {
    const char* grantFiles[] = {"/prefs.json", "/kiss_radio", "/node_prefs"};
    for (const char* other : grantFiles) {
      if (strcmp(other, settings) == 0) continue;
      char backup[64];
      if (!file_snapshot::suffixPath(backup, other, ".bak")) return false;
      if (file_snapshot::missing(fs, other) && file_snapshot::missing(fs, backup)) continue;
      char path[64];
      if (!scopedRevokedPath(path, other) || !saveMarker(fs, path)) return false;
    }
    if (!removeMarker(fs, RevokedPath)) return false;
  }
  return !markerPresent(fs, current) || removeMarker(fs, current);
}

/// Extend the snapshot CRC with len bytes from data.
inline uint32_t checksum(uint32_t crc, const void* data, size_t len) {
  auto bytes = static_cast<const uint8_t*>(data);
  while (len--) {
    crc ^= *bytes++;
    for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0);
  }
  return crc;
}

/// Bind a permission checksum to role and all five requested radio values.
inline uint32_t seed(const char* role, const LoRaProfile& p) {
  uint32_t crc = checksum(~0U, role, strlen(role));
  crc = checksum(crc, &p.freq, sizeof(p.freq));
  crc = checksum(crc, &p.bw, sizeof(p.bw));
  const uint8_t fields[] = {p.sf, p.cr, static_cast<uint8_t>(p.power)};
  return checksum(crc, fields, sizeof(fields));
}

/// Write or compare a snapshot while accumulating the permission CRC.
class Writer : public Stream {
  File& file;
  const bool compare;
public:
  uint32_t crc;
  bool good = true;

  /// Borrow f until serialization completes.
  Writer(File& f, uint32_t start, bool match = false) : file(f), compare(match), crc(start) {}
  /// Serialization is write-only.
  int available() override { return 0; }
  /// Serialization has no input bytes.
  int read() override { return -1; }
  /// Serialization has no input bytes to inspect.
  int peek() override { return -1; }
  /// Flush the file. Callers still verify the committed bytes.
  void flush() override { if (!compare) file.flush(); }
  /// Append one byte and track a short underlying write.
  size_t write(uint8_t b) override { return write(&b, 1); }
  /// Stop forwarding bytes after the first short write.
  size_t write(const uint8_t* bytes, size_t count) override {
    if (!good) return 0;
    crc = checksum(crc, bytes, count);
    if (compare) {
      uint8_t saved[32];
      for (size_t i = 0; i < count; i += sizeof(saved)) {
        const size_t n = count - i < sizeof(saved) ? count - i : sizeof(saved);
        if (file.read(saved, n) != n || memcmp(saved, bytes + i, n)) {
          good = false;
          return i;
        }
      }
      return count;
    }
    size_t written = file.write(bytes, count);
    if (written != count) good = false;
    return written;
  }
};

constexpr size_t TailSize = sizeof(",txgrant:\"000000000\"}") - 1;

/// Format the fixed-size permission trailer and its CRC.
inline void tail(char* out, uint32_t crc, bool enabled) {
  const uint8_t flag = enabled ? 1 : 0;
  snprintf(out, TailSize + 1, ",txgrant:\"%u%08lx\"}", unsigned(flag),
           (unsigned long)~checksum(crc, &flag, 1));
}

constexpr size_t BindingSize = sizeof(",txid:\"\"") - 1 + PUB_KEY_SIZE * 2;
/// Encode the supplied verified public key in the permission record format.
inline bool binding(char (&out)[BindingSize + 1], const uint8_t* key) {
  if (!key) return false;
  strcpy(out, ",txid:\"");
  for (unsigned i = 0; i < PUB_KEY_SIZE; ++i) sprintf(out + 7 + 2 * i, "%02x", key[i]);
  strcpy(out + BindingSize - 1, "\"");
  return true;
}

/// Verify that the identity immediately before the permission trailer is the supplied key.
inline bool matchesBinding(File& file, const uint8_t* key) {
  char id[BindingSize + 1];
  uint8_t stored[BindingSize];
  return binding(id, key) && file.size() >= BindingSize + TailSize &&
      file.seek(file.size() - BindingSize - TailSize) &&
      file.read(stored, BindingSize) == BindingSize && memcmp(stored, id, BindingSize) == 0;
}

#if defined(ARDUINO_ARCH_ESP32) || defined(NRF52_PLATFORM)
/// Borrow this board's currently verified main identity.
inline const uint8_t* verifiedKey() {
#if defined(NRF52_PLATFORM)
  return m1::verifiedKey();
#else
  return m7::verifiedKey();
#endif
}
#endif

/** Classify a complete snapshot without changing it.
 * An On record on either board must match the current identity.
 */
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
#if defined(ARDUINO_ARCH_ESP32) || defined(NRF52_PLATFORM)
    if (!matchesBinding(file, verifiedKey())) return State::Unbound;
#endif
    return State::On;
  }
  tail(expected, start, false);
  return memcmp(buf, expected, TailSize) == 0 ? State::Off : State::Unknown;
}

/// Check the primary's Off classification and absence of its backup.
inline bool committedOff(FILESYSTEM* fs, const char* path, const char* role, const LoRaProfile& p) {
  File file = fs->open(path);
  const bool off = file && verify(file, seed(role, p)) == State::Off;
  if (file) file.close();
  char backup[64];
  return off && file_snapshot::suffixPath(backup, path, ".bak") &&
         file_snapshot::missing(fs, backup);
}

/// Treat another role's existing or uncertain settings copy as a possible grant.
inline bool otherGrantMayExist(FILESYSTEM* fs, const char* current) {
  const char* grantFiles[] = {"/prefs.json", "/kiss_radio", "/node_prefs"};
  for (const char* path : grantFiles) {
    if (strcmp(path, current) == 0) continue;
    char backup[64];
    if (!file_snapshot::suffixPath(backup, path, ".bak") ||
        !file_snapshot::missing(fs, path) || !file_snapshot::missing(fs, backup)) return true;
  }
  return false;
}

/** Save Off settings and veto any other role grant after the driver stops TX.
 * Failed means the current session is off but an older grant can return on reboot.
 */
template<class Save>
Revocation revoke(FILESYSTEM* fs, const char* path, const char* role,
                  const LoRaProfile& p, Save save) {
  if (validMarker(fs, RevokedPath)) return Revocation::Saved;
  const bool otherGrant = otherGrantMayExist(fs, path);
  if (otherGrant && !saveMarker(fs, RevokedPath)) return Revocation::Failed;
  const bool settingsOff = committedOff(fs, path, role, p) ||
                           (save() && committedOff(fs, path, role, p));
  if (settingsOff) return Revocation::Saved;
  return saveMarker(fs, RevokedPath) ? Revocation::Fallback : Revocation::Failed;
}

/** Commit a role-bound settings snapshot and verify the promoted primary.
 * A false result can leave a previous grant or a partially promoted new file.
 */
template<typename Serialize>
bool save(FILESYSTEM* fs, const char* path, const char* role, const LoRaProfile& p,
          bool enabled, Serialize serialize, ConfigSerializer* config = nullptr,
          State (*checkPrevious)(File&, const char*) = nullptr) {
  if (enabled && !p.valid()) return false;
  const uint32_t start = seed(role, p);
  const State expected = enabled ? State::On : State::Off;
  auto emit = [&](File& file, bool compare) {
    Writer writer(file, start, compare);
    if (!serialize(writer) || !writer.good) return false;
#if defined(ARDUINO_ARCH_ESP32) || defined(NRF52_PLATFORM)
    if (enabled) {
      char id[BindingSize + 1];
      if (!binding(id, verifiedKey()) || writer.write(reinterpret_cast<uint8_t*>(id), BindingSize) != BindingSize) return false;
    }
#endif
    char suffix[TailSize + 1];
    tail(suffix, writer.crc, enabled);
    return writer.write(reinterpret_cast<uint8_t*>(suffix), TailSize) == TailSize;
  };
  // RAM equality cannot prove that a previous edit reached the primary.
  char backup[64];
  if (config && file_snapshot::suffixPath(backup, path, ".bak") &&
      file_snapshot::missing(fs, backup)) {
    File primary = file_snapshot::openExisting(fs, path);
    if (primary) {
      const bool same = emit(primary, true) && primary.position() == primary.size() &&
                        primary.seek(0) && config->loadSerial(primary, false);
      primary.close();
      if (same) {
        char staged[64];
        return file_snapshot::suffixPath(staged, path, ".tmp") && file_snapshot::removeIfPresent(fs, staged);
      }
    }
  }
  bool pending = true;
  const bool saved = file_snapshot::save(fs, path, [&](File& file) { return emit(file, false); }, [&](File& file) {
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

/// Validate settings and classify a grant for this or another known role.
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

/// Serialize preferences with the current role and profile permission tail.
template<class Prefs>
bool saveConfig(FILESYSTEM* fs, const char* role, Prefs& prefs, bool enabled) {
  return save(fs, "/prefs.json", role, LoRaProfile::from(prefs), enabled,
              [&](Stream& s) { return prefs.saveSerial(s, false, true); }, &prefs, checkConfig<Prefs>);
}

/** Load primary settings first, then a recoverable backup.
 * A backup can restore settings but never authorizes TX.
 */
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
      state = path == paths[0] ? (revoked(fs, path) ? State::Off : grant) : State::Unknown;
      if (!airtime::validFactor(prefs.airtime_factor)) {
        prefs.airtime_factor = airtime::MaxFactor;
        state = State::Off;
      }
      return true;
    }
    if (grant != State::Fault) break;
  }
  return false;
}

/** Handle local TX and receiver-health commands and write the operator reply.
 * Nonlocal enable and disable requests are refused. Disable gates new sends
 * before persistence and reports whether Off was saved, marked or session-only.
 */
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
    } else if (!save(true) || !clearRevocation(fs, path)) {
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
