#pragma once

#if defined(ESP32)
  #include <FS.h>
  #define FILESYSTEM  fs::FS
#elif defined(NRF52_PLATFORM)
  #include <Adafruit_LittleFS.h>
  #define FILESYSTEM  Adafruit_LittleFS

  using namespace Adafruit_LittleFS_Namespace;
#endif
#include <Identity.h>

#if defined(ARDUINO_ARCH_ESP32)
namespace m7 {
/// Return true only after a verified blank setup or completed reset.
bool canProvision();
/// Bind the loaded key to this boot and commit the used-storage stage.
bool identityReady(const uint8_t* key);
/// Borrow the verified public key until the next reset, or return nullptr.
const uint8_t* verifiedKey();
/// Clear LittleFS and NVS. A partial failure requires local recovery.
bool eraseStorage(bool rebuild = false);
/// Keep TX disabled while accepting an explicit USB storage erase.
[[noreturn]] void recovery();
}
#endif

/// Store validated local identities on the caller-owned mounted filesystem.
class IdentityStore {
  FILESYSTEM* _fs;
  const char* _dir;

  /// Leave id unchanged unless a complete, valid keypair was read.
  bool readIdentity(const char* path, mesh::LocalIdentity& id);
  /// Require definite absence of both committed main identity copies.
  bool mainMissing() const;

public:
  /// Borrow fs and dir for the lifetime of this store.
  IdentityStore(FILESYSTEM& fs, const char* dir): _fs(&fs), _dir(dir) { }

  /// Request creation of the identity directory if the filesystem supports it.
  void begin() {
     if (_dir && _dir[0] == '/') { _fs->mkdir(_dir); } }
  /** Load a valid main key or generate one only on proven blank storage.
   * Return false on uncertain media without replacing recoverable data.
   */
  bool loadOrCreateMain(mesh::LocalIdentity& id, mesh::LocalIdentity (*generate)());
  /// Read a verified keypair from primary or backup. Leave id unchanged on failure.
  bool load(const char *name, mesh::LocalIdentity& id);
  /// Verify a pending keypair before promotion. A true result requires primary readback.
  bool save(const char *name, const mesh::LocalIdentity& id);
};
