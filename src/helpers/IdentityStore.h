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
/// Require a fresh volume, empty except for any pending first setup.
bool canProvision(bool pending);
/// Bind the loaded key to this boot and commit the used-storage stage.
bool identityReady(const uint8_t* key);
/// Borrow the verified public key until erase or reset, or return nullptr.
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

  /// Leave id unchanged on failure. Only report a short file if every byte was readable.
  bool readIdentity(const char* path, mesh::LocalIdentity& id, bool* partial = nullptr);
  /// Require definite absence of both committed main identity copies.
  bool mainMissing() const;
  /// Keep the verified first key staged until any required enrollment record is durable.
  bool provision(mesh::LocalIdentity& id, mesh::LocalIdentity (*generate)(), bool (*initialize)(FILESYSTEM*));

public:
  /// Clear sensitive bytes before releasing the buffer.
  static void clearBytes(void* bytes, size_t size);

  /// Borrow fs and dir for the lifetime of this store.
  IdentityStore(FILESYSTEM& fs, const char* dir): _fs(&fs), _dir(dir) { }

  /// Request creation of the identity directory if the filesystem supports it.
  void begin() {
     if (_dir && _dir[0] == '/') { _fs->mkdir(_dir); } }
  /** Load the main key or finish first setup on proven fresh storage.
   * Only roles supporting enrollment supply initialize. An existing main
   * key never invokes it, even after a role change or loss of settings.
   */
  bool loadOrCreateMain(mesh::LocalIdentity& id, mesh::LocalIdentity (*generate)(),
                        bool (*initialize)(FILESYSTEM*) = nullptr);
  /// An existing backup owns the identity until its removal commits a replacement.
  bool load(const char *name, mesh::LocalIdentity& id);
  /// When replacing a live identity, require its exact backup until primary readback succeeds.
  bool save(const char *name, const mesh::LocalIdentity& id, const mesh::LocalIdentity* current = nullptr);
};
