#pragma once

#include <helpers/ConfigSerializer.h>
#include <helpers/IdentityStore.h>
#include <stdio.h>
#if defined(NRF52_PLATFORM)
#include "nrf52/MountFilesystem.h"
#elif defined(ARDUINO_ARCH_ESP32)
#include <errno.h>
#include <sys/stat.h>
#endif

namespace file_snapshot {

#if defined(NRF52_PLATFORM)
using m1::storageError;
#elif defined(ARDUINO_ARCH_ESP32)
[[noreturn]] inline void storageError() {
  Serial.println("Storage fault. TX off. Back up flash before recovery.");
  m7::recovery();
}
#endif

inline bool suffixPath(char (&dest)[64], const char* path, const char* suffix) {
  const int length = snprintf(dest, sizeof(dest), "%s%s", path, suffix);
  return length >= 0 && static_cast<size_t>(length) < sizeof(dest);
}

// Only a definite absence permits first-boot provisioning.
inline bool missing(FILESYSTEM* fs, const char* path) {
#if defined(NRF52_PLATFORM)
  lfs_info info;
  fs->_lockFS();
  const int status = lfs_stat(fs->_getFS(), path, &info);
  fs->_unlockFS();
  return status == LFS_ERR_NOENT;
#elif defined(ARDUINO_ARCH_ESP32)
  char full[80];
  const int n = snprintf(full, sizeof(full), "/spiffs%s", path);
  struct stat info;
  errno = 0;
  return n > 0 && n < int(sizeof(full)) && stat(full, &info) < 0 && errno == ENOENT;
#else
  return !fs->exists(path);
#endif
}

inline bool removeIfPresent(FILESYSTEM* fs, const char* path) {
  return !fs->exists(path) || fs->remove(path);
}

inline File openExisting(FILESYSTEM* fs, const char* path) {
  if (path && fs->exists(path)) return fs->open(path);
#if defined(NRF52_PLATFORM)
  return File(*fs);
#else
  return File();
#endif
}

inline File openBackup(FILESYSTEM* fs, const char* path) {
  char backup[64];
  return openExisting(fs, suffixPath(backup, path, ".bak") ? backup : nullptr);
}

inline File open(FILESYSTEM* fs, const char* path) {
  File primary = openExisting(fs, path);
  if (primary) return primary;
  return openBackup(fs, path);
}

/** Apply the first validated commit, primary before backup. Never read pending data.
 * Both absent succeeds with found=false. An open or apply error fails closed.
 */
template<class Validate, class Apply>
bool load(FILESYSTEM* fs, const char* path, Validate valid, Apply apply, bool& found) {
  char backup[64];
  found = false;
  if (!suffixPath(backup, path, ".bak")) return false;
  const char* selected = nullptr;
  const char* names[] = {path, backup};
  for (const char* name : names) {
    if (missing(fs, name)) continue;
    found = true;
    File file = fs->open(name);
    if (!file) return false;
    if (valid(file)) selected = name;
    file.close();
    if (selected) break;
  }
  if (!selected) return !found;
  File file = fs->open(selected);
  const bool ok = file && apply(file);
  if (file) file.close();
  return ok;
}

inline bool remove(FILESYSTEM* fs, const char* path) {
  char backup[64];
  return suffixPath(backup, path, ".bak") && removeIfPresent(fs, backup) &&
         removeIfPresent(fs, path);
}

inline bool acceptContents(File&) { return true; }

/** True only after validation, promotion and backup cleanup. Cleanup can fail after commit. */
template <typename Writer, typename Validator = bool (*)(File&)>
bool save(FILESYSTEM* fs, const char* path, Writer write, Validator validate = acceptContents) {
  char backup[64], pending[64];
  if (!suffixPath(backup, path, ".bak") || !suffixPath(pending, path, ".tmp") ||
      !removeIfPresent(fs, pending)) return false;

#if defined(NRF52_PLATFORM)
  File output = fs->open(pending, FILE_O_WRITE);
#else
  File output = fs->open(pending, "w", true);
#endif
  if (!output) return false;
  const bool written = write(output);
  const size_t size = output.position();
  output.flush();
  output.close();

  File check = fs->open(pending);
  const bool complete = written && check && check.size() == size && validate(check);
  if (check) check.close();
  if (!complete) {
    fs->remove(pending);
    return false;
  }

  // The backup stays readable across a failed promotion and across resets.
  if (fs->exists(path)) {
    File previous = fs->open(path);
    if (!previous) return false;
    const bool valid = !fs->exists(backup) || validate(previous);
    previous.close();
    if (valid) {
      if (!removeIfPresent(fs, backup) || !fs->rename(path, backup)) return false;
    } else if (!fs->remove(path)) {
      return false;
    }
  }
  if (!fs->rename(pending, path)) return false;
  return removeIfPresent(fs, backup);
}

} // namespace file_snapshot
