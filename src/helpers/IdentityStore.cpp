#include "IdentityStore.h"
#include "FileSnapshot.h"
#if defined(NRF52_PLATFORM)
#include "nrf52/MountFilesystem.h"
#endif

#include <stdio.h>

void IdentityStore::clearBytes(void* bytes, size_t size) {
  volatile uint8_t* clear = static_cast<uint8_t*>(bytes);
  for (size_t i = 0; i < size; ++i) clear[i] = 0;
}

namespace {
constexpr size_t IDENTITY_BYTES = PUB_KEY_SIZE + PRV_KEY_SIZE;

/// Build an identity path. Use the result only on success.
bool makePath(char* path, size_t capacity, const char* directory, const char* name, const char* suffix) {
  if (!name || !name[0]) return false;
  int length = snprintf(path, capacity, "%s/%s.id%s", directory ? directory : "", name, suffix);
  return length >= 0 && static_cast<size_t>(length) < capacity;
}

/// Check the complete staged keypair before changing either committed name.
bool writeIdentity(FILESYSTEM* fs, const char* path, const mesh::LocalIdentity& id) {
  return file_snapshot::writePending(fs, path, [&](File& file) { return id.writeTo(file); },
      [&](File& file) {
        mesh::LocalIdentity check;
        const bool ok = file.size() == IDENTITY_BYTES && check.readFrom(file) && check.matchesKeyPair(id);
        IdentityStore::clearBytes(&check, sizeof(check));
        return ok;
      });
}
}

bool IdentityStore::readIdentity(const char* path, mesh::LocalIdentity& id, bool* partial) {
  if (partial) *partial = false;
  if (!_fs->exists(path)) return false;
  File file = _fs->open(path);
  if (!file) return false;

  const size_t size = file.size();
  mesh::LocalIdentity candidate;
  const bool success = size == IDENTITY_BYTES && candidate.readFrom(file) && candidate.validKeyPair();
  if (partial && size < IDENTITY_BYTES) {
    uint8_t bytes[IDENTITY_BYTES];
    *partial = file.read(bytes, size) == size;
    clearBytes(bytes, sizeof(bytes));
  }
  file.close();
  if (success) id = candidate;
  clearBytes(&candidate, sizeof(candidate));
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

bool IdentityStore::loadOrCreateMain(mesh::LocalIdentity& id, mesh::LocalIdentity (*generate)(),
                                     bool (*initialize)(FILESYSTEM*)) {
  if (!load("_main", id) && !provision(id, generate, initialize)) return false;
#if defined(NRF52_PLATFORM)
  return m1::identityReady(id.pub_key);
#elif defined(ARDUINO_ARCH_ESP32)
  return m7::identityReady(id.pub_key);
#else
  return true;
#endif
}

bool IdentityStore::provision(mesh::LocalIdentity& id, mesh::LocalIdentity (*generate)(),
                              bool (*initialize)(FILESYSTEM*)) {
  char path[64], pending[64];
  if (!mainMissing() || !makePath(path, sizeof(path), _dir, "_main", "") ||
      !file_snapshot::suffixPath(pending, path, ".tmp")) return false;
  const bool staged = !file_snapshot::missing(_fs, pending);
#if defined(NRF52_PLATFORM)
  if (!m1::canProvision()) return false;
#elif defined(ARDUINO_ARCH_ESP32)
  if (!m7::canProvision(staged)) return false;
#endif

  bool partial;
  if (!staged || !readIdentity(pending, id, &partial)) {
    if (staged && !partial) return false;
    for (int attempt = 0; attempt <= 10; ++attempt) {
      id = generate();
      if (id.pub_key[0] != 0 && id.pub_key[0] != 0xff) break;
    }
    if (!id.validKeyPair() || !writeIdentity(_fs, pending, id)) return false;
  }
  if ((initialize && !initialize(_fs)) || !_fs->rename(pending, path)) return false;
  mesh::LocalIdentity check;
  const bool ok = readIdentity(path, check) && check.matchesKeyPair(id);
  clearBytes(&check, sizeof(check));
  return ok;
}

bool IdentityStore::load(const char* name, mesh::LocalIdentity& id) {
  char path[64];
  if (!makePath(path, sizeof(path), _dir, name, ".bak")) return false;
  if (!file_snapshot::missing(_fs, path)) return readIdentity(path, id);
  return makePath(path, sizeof(path), _dir, name, "") && readIdentity(path, id);
}

bool IdentityStore::save(const char* name, const mesh::LocalIdentity& id, const mesh::LocalIdentity* current) {
  if (!id.validKeyPair()) return false;
  char path[64], backup[64], pending[64];
  if (!makePath(path, sizeof(path), _dir, name, "") ||
      !makePath(backup, sizeof(backup), _dir, name, ".bak") ||
      !makePath(pending, sizeof(pending), _dir, name, ".tmp") ||
      !writeIdentity(_fs, pending, id)) return false;

  if (!file_snapshot::replaceVerified(_fs, path, backup, pending, !current,
      [&](const char* file, bool promoted) {
        mesh::LocalIdentity check;
        const auto* expected = promoted ? &id : current;
        const bool ok = readIdentity(file, check) && (!expected || check.matchesKeyPair(*expected));
        clearBytes(&check, sizeof(check));
        return ok;
      })) {
    _fs->remove(pending);
    return false;
  }
  if (current) return true;  // Only bind a replacement on reboot.
#if defined(NRF52_PLATFORM)
  if (!strcmp(name, "_main")) return m1::identityReady(id.pub_key);
#elif defined(ARDUINO_ARCH_ESP32)
  if (!strcmp(name, "_main")) return m7::identityReady(id.pub_key);
#endif
  return true;
}
