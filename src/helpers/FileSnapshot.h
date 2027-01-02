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
/// Keep TX off and enter local USB recovery after an unrecoverable store fault.
[[noreturn]] inline void storageError() {
  Serial.println("Storage fault. TX off. Back up flash before recovery.");
  m7::recovery();
}
#endif

/// Build a bounded sibling path. Returns false if it does not fit.
inline bool suffixPath(char (&dest)[64], const char* path, const char* suffix) {
  const int length = snprintf(dest, sizeof(dest), "%s%s", path, suffix);
  return length >= 0 && static_cast<size_t>(length) < sizeof(dest);
}

/** Return true only for a definite missing path, never for an I/O error.
 * This distinction controls first-boot provisioning.
 */
inline bool missing(FILESYSTEM* fs, const char* path) {
#if defined(NRF52_PLATFORM)
  lfs_info info;
  fs->_lockFS();
  const int status = lfs_stat(fs->_getFS(), path, &info);
  fs->_unlockFS();
  return status == LFS_ERR_NOENT;
#elif defined(ARDUINO_ARCH_ESP32)
  const char* mountpoint = fs->mountpoint();
  if (!mountpoint) return false;
  char full[80];
  const int n = snprintf(full, sizeof(full), "%s%s", mountpoint, path);
  struct stat info;
  errno = 0;
  return n > 0 && n < int(sizeof(full)) && stat(full, &info) < 0 && errno == ENOENT;
#else
  return !fs->exists(path);
#endif
}

/// Remove an existing path and report a failed deletion.
inline bool removeIfPresent(FILESYSTEM* fs, const char* path) {
  return missing(fs, path) || fs->remove(path);
}

/// Return a caller-owned handle only when the named file already exists.
inline File openExisting(FILESYSTEM* fs, const char* path) {
  if (path && fs->exists(path)) return fs->open(path);
#if defined(NRF52_PLATFORM)
  return File(*fs);
#else
  return File();
#endif
}

/// Open the committed .bak sibling without creating a file.
inline File openBackup(FILESYSTEM* fs, const char* path) {
  char backup[64];
  return openExisting(fs, suffixPath(backup, path, ".bak") ? backup : nullptr);
}

/// Open the primary, then its backup. The caller closes the returned handle.
inline File open(FILESYSTEM* fs, const char* path) {
  File primary = openExisting(fs, path);
  if (primary) return primary;
  return openBackup(fs, path);
}

/** Apply the first validated commit, primary before backup.
 * Pending data is ignored. Both absent succeeds with found=false. A failed open
 * or apply returns false, and found distinguishes absence from damaged data.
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

/// Delete both committed copies. Returns false if either deletion fails.
inline bool remove(FILESYSTEM* fs, const char* path) {
  char backup[64];
  return suffixPath(backup, path, ".bak") && removeIfPresent(fs, backup) &&
         removeIfPresent(fs, path);
}

/// Default validation for records without a content schema.
inline bool acceptContents(File&) { return true; }

/// Close and re-read staged data before any committed name is changed.
template<typename Writer, typename Validator>
bool writePending(FILESYSTEM* fs, const char* pending, Writer write, Validator validate) {
  if (!removeIfPresent(fs, pending)) return false;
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

  return true;
}

/** Replace a protected record. Its .bak name owns the old value until
 * deletion commits the verified replacement. A retry can start from .bak
 * alone or from both names, without any rollback writes.
 */
template<class Validate>
bool replaceVerified(FILESYSTEM* fs, const char* path, const char* backup,
                     const char* pending, bool allowCreate, Validate valid) {
  bool replacing = !missing(fs, backup);
  if (replacing) {
    if (!valid(backup, false) || (!missing(fs, path) && !fs->remove(path))) return false;
  } else if (!missing(fs, path)) {
    if (!valid(path, false) || !fs->rename(path, backup)) return false;
    replacing = true;
  } else if (!allowCreate) {
    return false;
  }
  if (!fs->rename(pending, path) || !valid(path, true)) return false;
  if (!replacing || fs->remove(backup) || missing(fs, backup)) return true;
#if defined(NRF52_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
  // A failed deletion with no readable old record leaves the commit uncertain.
  if (!valid(backup, false)) storageError();
#endif
  return false;
}

/// Promote an already verified pending snapshot.
template <typename Validator>
bool promote(FILESYSTEM* fs, const char* path, const char* backup, const char* pending,
             Validator validate, bool* promoted = nullptr) {
  // The backup stays readable across a failed promotion and across resets.
  if (!missing(fs, path)) {
    File previous = fs->open(path);
    if (!previous) return false;
    const bool valid = missing(fs, backup) || validate(previous);
    previous.close();
    if (valid) {
      if (!removeIfPresent(fs, backup) || !fs->rename(path, backup)) return false;
    } else if (!fs->remove(path)) {
      return false;
    }
  }
  if (!fs->rename(pending, path)) return false;
  if (promoted) *promoted = true;
  return removeIfPresent(fs, backup);
}

/** Write and verify a pending snapshot, then promote it with backup recovery.
 * A failed backup cleanup can follow successful promotion.
 */
template <typename Writer, typename Validator = bool (*)(File&)>
bool save(FILESYSTEM* fs, const char* path, Writer write, Validator validate = acceptContents,
          bool* promoted = nullptr) {
  if (promoted) *promoted = false;
  char backup[64], pending[64];
  return suffixPath(backup, path, ".bak") && suffixPath(pending, path, ".tmp") &&
         writePending(fs, pending, write, validate) &&
         promote(fs, path, backup, pending, validate, promoted);
}

/// Skip a proven identical primary or resume promotion of identical staged bytes.
template <typename Writer, typename Validator, typename Match>
bool saveIfChanged(FILESYSTEM* fs, const char* path, Writer write, Validator validate, Match matches) {
  char backup[64], pending[64];
  if (!suffixPath(backup, path, ".bak") || !suffixPath(pending, path, ".tmp")) return false;
  File primary = openExisting(fs, path);
  if (primary) {
    const bool same = validate(primary) && primary.seek(0) && matches(primary);
    primary.close();
    if (same) return removeIfPresent(fs, pending) && removeIfPresent(fs, backup);
  } else if (!missing(fs, path)) {
    return false;
  }
  File staged = openExisting(fs, pending);
  auto verifyStaged = [&](File& file) { return validate(file) && file.seek(0) && matches(file); };
  bool same = false;
  if (staged) {
    same = verifyStaged(staged);
    staged.close();
  }
  return (same || writePending(fs, pending, write, verifyStaged)) &&
         promote(fs, path, backup, pending, validate);
}

} // namespace file_snapshot
