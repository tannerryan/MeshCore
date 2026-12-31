#pragma once
#include <helpers/FileSnapshot.h>

#if defined(NRF52_PLATFORM)
#include <helpers/nrf52/MountFilesystem.h>

namespace contact_snapshot {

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

/// A companion backup is authoritative only between renames. Terminal lists
/// have no journal and can still recover from a damaged primary.
template <typename ValidateContents>
File open(FILESYSTEM* fs, const char* path, ValidateContents contents, bool* usedBackup = nullptr) {
  const bool terminal = !strcmp(path, "/contacts");
  char backup[64];
  if (!file_snapshot::suffixPath(backup, path, ".bak")) m1::storageError();
  if (usedBackup) *usedBackup = false;
  bool found = false;
  const char* candidates[] = {path, backup};
  for (const char* candidate : candidates) {
    if (file_snapshot::missing(fs, candidate)) continue;
    found = true;
    File file = fs->open(candidate);
    if (!file || !m1::healthy()) m1::storageError();
    const bool valid = complete(file, terminal) && contents(file) && file.seek(4);
    if (!m1::healthy()) m1::storageError();
    if (valid) {
      if (usedBackup) *usedBackup = candidate == backup;
      return file;
    }
    file.close();
    if (!terminal) break;  // A previous generation can resurrect deleted contacts.
  }
  if (found || m1::hasList(terminal) || !m1::healthy()) m1::storageError();
  return File(*fs);
}

inline File open(FILESYSTEM* fs, const char* path, bool* usedBackup = nullptr) {
  return open(fs, path, file_snapshot::acceptContents, usedBackup);
}

template <typename Writer, typename Validator = bool (*)(File&),
          typename ValidateContents = bool (*)(File&), typename Prepare = bool (*)()>
/// Saves a verified contact snapshot and updates its committed list marker.
bool save(FILESYSTEM* fs, const char* path, Writer write,
          Validator validate = file_snapshot::acceptContents,
          ValidateContents contents = file_snapshot::acceptContents, bool* committed = nullptr,
          Prepare prepare = [] { return true; }) {
  if (committed) *committed = false;
  const bool terminal = !strcmp(path, "/contacts");
  bool usedBackup = false;
  File old = open(fs, path, contents, &usedBackup);
  if (old) {
    old.close();
    // Keep a recovered backup until the new snapshot is committed.
    char backup[64];
    if (!file_snapshot::suffixPath(backup, path, ".bak") ||
        (usedBackup && fs->exists(path) && !fs->remove(path)) ||
        (!usedBackup && fs->exists(path) && !file_snapshot::removeIfPresent(fs, backup))) return false;
  }
  if (!prepare()) return false;
  bool promoted;
  const bool cleaned = file_snapshot::save(fs, path, [&](File& file) {
    if (file.write((const uint8_t*)&Magic, 4) != 4 || !write(file)) return false;
    uint32_t length = file.position() + 4;
    return file.write((const uint8_t*)&length, 4) == 4;
  }, [&](File& file) {
    return complete(file, terminal) && contents(file) && file.seek(4) && validate(file);
  }, &promoted);
  if (!promoted || !m1::healthy() || !m1::markList(terminal) || !m1::healthy()) return false;
  if (committed) *committed = true;
  return cleaned;
}
} // namespace contact_snapshot
#else
namespace contact_snapshot = file_snapshot;
#endif
