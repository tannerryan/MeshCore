#pragma once
#include <helpers/FileSnapshot.h>

#if defined(NRF52_PLATFORM)
#include <helpers/nrf52/MountFilesystem.h>

namespace contact_snapshot {

/// Returns the process-owned spare filesystem used for contact recovery.
inline Adafruit_LittleFS& recovery() {
  static Adafruit_LittleFS fs;
  return fs;
}

constexpr uint32_t Magic = 0x3154434d;

/// Checks record boundaries, capacity and the trailing length after a write.
inline bool complete(File& file, bool terminal) {
  const size_t record = terminal ? 140 : 152;
  const size_t limit = terminal ? 100 : 350;
  uint32_t first, length;
  size_t n = file.size();
  if (!file.seek(0) || file.read((uint8_t*)&first, 4) != 4) return false;
  return first == Magic && n >= 8 && (n - 8) % record == 0 && n - 8 <= record * limit &&
         file.seek(n - 4) && file.read((uint8_t*)&length, 4) == 4 && length == n && file.seek(4);
}

/// Opens the current snapshot or backup and reports storage errors.
inline File checkedOpen(FILESYSTEM* fs, const char* path) {
  char backup[64];
  if (!file_snapshot::suffixPath(backup, path, ".bak")) m1::storageError();
  if (file_snapshot::missing(fs, path)) path = backup;
  if (file_snapshot::missing(fs, path)) return File(*fs);
  File file = fs->open(path);
  if (!file) m1::storageError();
  return file;
}

/// Opens a validated contact snapshot, including spare recovery when needed.
inline File open(FILESYSTEM* fs, const char* path) {
  const bool terminal = !strcmp(path, "/contacts");
  File file = checkedOpen(fs, path);
  if (!file && terminal && m1::useBackup()) {
    if (m1::mountSpare(recovery(), false)) file = checkedOpen(&recovery(), path);
    else if (!m1::spareEmpty()) m1::storageError();
  }
  if (!m1::healthy() || (file ? !complete(file, terminal) : m1::hasList(terminal))) m1::storageError();
  return file;
}

/// Copies and verifies a snapshot in spare storage before replacement.
inline bool preserve(File& old, const char* path) {
  auto* spare = &recovery();
  if (!m1::mountSpare(*spare, true) || !file_snapshot::remove(spare, path)) return false;
  return file_snapshot::save(spare, path, [&](File& output) {
    uint8_t buffer[128];
    for (size_t remaining = old.size(); remaining;) {
      size_t n = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
      if (old.read(buffer, n) != n || output.write(buffer, n) != n) return false;
      remaining -= n;
    }
    return true;
  }, [&](File& check) {
    if (check.size() != old.size() || !old.seek(0)) return false;
    uint8_t a[64], b[64];
    for (size_t remaining = old.size(); remaining;) {
      size_t n = remaining < sizeof(a) ? remaining : sizeof(a);
      if (old.read(a, n) != n || check.read(b, n) != n || memcmp(a, b, n)) return false;
      remaining -= n;
    }
    return true;
  });
}

template <typename Writer, typename Validator = bool (*)(File&)>
/// Saves a verified contact snapshot and updates its committed list marker.
bool save(FILESYSTEM* fs, const char* path, Writer write, Validator validate = file_snapshot::acceptContents) {
  const bool terminal = !strcmp(path, "/contacts");
  File old = file_snapshot::open(fs, path);
  bool clearSpare = !old;
  if (old) {
    bool valid = complete(old, terminal) && old.seek(0);
    const bool spill = terminal && old.size() > 8192;
    if (valid && spill) valid = preserve(old, path);
    old.close();
    if (!valid) return false;
    if (spill) {
      clearSpare = true;
      if (!m1::enableBackup() || !file_snapshot::remove(fs, path)) return false;
    } else {
      // A cut after promotion can leave two complete generations.
      char backup[64];
      if (!file_snapshot::suffixPath(backup, path, ".bak") ||
          (fs->exists(path) && !file_snapshot::removeIfPresent(fs, backup))) return false;
    }
  }
  if (!file_snapshot::save(fs, path, [&](File& file) {
    if (file.write((const uint8_t*)&Magic, 4) != 4 || !write(file)) return false;
    uint32_t length = file.position() + 4;
    return file.write((const uint8_t*)&length, 4) == 4;
  }, [&](File& file) {
    return complete(file, terminal) && validate(file);
  }) || !m1::markList(terminal)) return false;
  if (terminal && clearSpare && m1::useBackup() && m1::mountSpare(recovery(), false)) {
    file_snapshot::remove(&recovery(), path);
  }
  return m1::healthy();
}
} // namespace contact_snapshot
#else
namespace contact_snapshot = file_snapshot;
#endif
