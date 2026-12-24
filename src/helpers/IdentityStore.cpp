#include "IdentityStore.h"
#include "FileSnapshot.h"
#if defined(NRF52_PLATFORM)
#include "nrf52/MountFilesystem.h"
#endif

#include <stdio.h>

namespace {
constexpr size_t IDENTITY_BYTES = PUB_KEY_SIZE + PRV_KEY_SIZE;

/// Build a bounded identity path, leaving no usable path on overflow.
bool makePath(char* path, size_t capacity, const char* directory, const char* name, const char* suffix) {
  if (!name || !name[0]) return false;
  int length = snprintf(path, capacity, "%s/%s.id%s", directory ? directory : "", name, suffix);
  return length >= 0 && static_cast<size_t>(length) < capacity;
}

/// Open a new candidate file with the board's truncating write mode.
File openWrite(FILESYSTEM* fs, const char* path) {
#if defined(NRF52_PLATFORM)
  return fs->open(path, FILE_O_WRITE);
#else
  return fs->open(path, "w", true);
#endif
}

/// Leave a missing path alone and report failed deletion of an existing one.
bool removeIfPresent(FILESYSTEM* fs, const char* path) {
  return !fs->exists(path) || fs->remove(path);
}

/// Clear temporary key bytes through volatile writes before returning.
void clearBytes(uint8_t* bytes, size_t size) {
  volatile uint8_t* clear = bytes;
  for (size_t i = 0; i < size; ++i) clear[i] = 0;
}

/// Copy and verify the previous keypair before replacing its primary.
bool copyBackup(FILESYSTEM* fs, const char* path, const char* backup) {
  File source = fs->open(path);
  if (!source) return false;

  const size_t size = source.size();
  uint8_t bytes[IDENTITY_BYTES];
  const bool read = size == sizeof(bytes) && source.read(bytes, size) == size;
  source.close();
  bool written = false;
  if (read && removeIfPresent(fs, backup)) {
    File destination = openWrite(fs, backup);
    if (destination) {
      written = destination.write(bytes, size) == size;
      destination.close();
    }
  }
  if (written) {
    File check = fs->open(backup);
    uint8_t saved[sizeof(bytes)];
    written = check && check.size() == size && check.read(saved, size) == size &&
              memcmp(bytes, saved, size) == 0;
    check.close();
    clearBytes(saved, sizeof(saved));
  }
  clearBytes(bytes, sizeof(bytes));
  return written;
}
}

bool IdentityStore::readIdentity(const char* path, mesh::LocalIdentity& id) {
  if (!_fs->exists(path)) return false;
  File file = _fs->open(path);
  if (!file) return false;

  const size_t size = file.size();
  mesh::LocalIdentity candidate;
  const bool success = size == IDENTITY_BYTES && candidate.readFrom(file) && candidate.validKeyPair();
  file.close();
  if (success) id = candidate;
  return success;
}

bool IdentityStore::mainMissing() const {
  char path[64];
  const char* suffixes[] = {"", ".bak"};
  for (const char* suffix : suffixes) {
    if (!makePath(path, sizeof(path), _dir, "_main", suffix)) return false;
    if (!file_snapshot::missing(_fs, path)) return false;
  }
  return true;
}

bool IdentityStore::loadOrCreateMain(mesh::LocalIdentity& id, mesh::LocalIdentity (*generate)()) {
  if (load("_main", id)) {
#if defined(NRF52_PLATFORM)
    return m1::identityReady(id.pub_key);
#elif defined(ARDUINO_ARCH_ESP32)
    return m7::identityReady(id.pub_key);
#else
    return true;
#endif
  }
#if defined(NRF52_PLATFORM)
  if (!m1::canProvision()) return false;
#elif defined(ARDUINO_ARCH_ESP32)
  if (!m7::canProvision() || !file_snapshot::missing(_fs, "/identity/_main.id.tmp")) return false;
#endif

  // A failed read of either committed copy is not a first boot.
  if (!mainMissing()) return false;

  for (int attempt = 0; attempt <= 10; ++attempt) {
    id = generate();
    if (id.pub_key[0] != 0 && id.pub_key[0] != 0xff) return save("_main", id);
  }
  return false;
}

bool IdentityStore::load(const char* name, mesh::LocalIdentity& id) {
  char path[64];
  return (makePath(path, sizeof(path), _dir, name, "") &&
          readIdentity(path, id)) ||
         (makePath(path, sizeof(path), _dir, name, ".bak") &&
          readIdentity(path, id));
}

bool IdentityStore::save(const char* name, const mesh::LocalIdentity& id) {
  if (!id.validKeyPair()) return false;
  char path[64], backup[64], pending[64];
  if (!makePath(path, sizeof(path), _dir, name, "") ||
      !makePath(backup, sizeof(backup), _dir, name, ".bak") ||
      !makePath(pending, sizeof(pending), _dir, name, ".tmp") ||
      !removeIfPresent(_fs, pending)) return false;

  File file = openWrite(_fs, pending);
  if (!file) return false;
  bool success = id.writeTo(file);
  file.close();

  if (success) {
    File written = _fs->open(pending);
    mesh::LocalIdentity candidate;
    success = written && written.size() == IDENTITY_BYTES &&
              candidate.readFrom(written) && candidate.matchesKeyPair(id);
    written.close();
  }
  if (!success) {
    _fs->remove(pending);
    return false;
  }

  // The primary stays readable until a separate backup is on disk.
  mesh::LocalIdentity previous;
  if (_fs->exists(path)) {
    if (readIdentity(path, previous)) {
      if (!copyBackup(_fs, path, backup)) return false;
    } else if (!readIdentity(backup, previous)) {
      return false;
    }
  }
  if (!removeIfPresent(_fs, path)) return false;
  if (!_fs->rename(pending, path)) return false;

  mesh::LocalIdentity committed;
  if (!readIdentity(path, committed) || !committed.matchesKeyPair(id)) return false;
  _fs->remove(backup);
#if defined(NRF52_PLATFORM)
  if (!strcmp(name, "_main")) return m1::identityReady(id.pub_key);
#elif defined(ARDUINO_ARCH_ESP32)
  if (!strcmp(name, "_main")) return m7::identityReady(id.pub_key);
#endif
  return true;
}
