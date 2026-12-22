#pragma once
#include "FileSnapshot.h"

class LocalListener {
  const char* path;
  const char* target;

public:
  LocalListener(const char* path, const char* target) : path(path), target(target) {}

  /** Require a matching target and no pending or backup file. Uncertain state disables listening. */
  bool enabled(FILESYSTEM* fs) const {
    char tmp[64], bak[64], value[32];
    if (!file_snapshot::suffixPath(tmp, path, ".tmp") || !file_snapshot::missing(fs, tmp) ||
        !file_snapshot::suffixPath(bak, path, ".bak") || !file_snapshot::missing(fs, bak)) return false;
    auto file = file_snapshot::openExisting(fs, path);
    const size_t n = strlen(target) + 1;
    const bool ok = file && n <= sizeof(value) && file.size() == n &&
                    file.read(reinterpret_cast<uint8_t*>(value), n) == n && !memcmp(value, target, n);
    if (file) file.close();
    return ok;
  }

  /** On failure keep the listener closed and recheck durable state before enabling it. */
  bool set(FILESYSTEM* fs, bool on) const {
    char tmp[64];
    if (!file_snapshot::suffixPath(tmp, path, ".tmp") || !file_snapshot::remove(fs, path) ||
        !file_snapshot::missing(fs, path) || !file_snapshot::removeIfPresent(fs, tmp)) return false;
    if (!on) return true;
    return file_snapshot::save(fs, path, [&](File& file) {
      size_t n = strlen(target) + 1;
      return file.write(reinterpret_cast<const uint8_t*>(target), n) == n;
    }) && enabled(fs);
  }
};
