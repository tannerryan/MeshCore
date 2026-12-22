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
/** True only for storage eligible for a new identity. */
bool canProvision();
bool identityReady(const uint8_t* key);
/** Borrow the verified public key, or nullptr until identityReady succeeds. */
const uint8_t* verifiedKey();
/** Clear SPIFFS and NVS. Failure can leave a partial erase requiring local recovery. */
bool eraseStorage(bool rebuild = false);
[[noreturn]] void recovery();
}
#endif

class IdentityStore {
  FILESYSTEM* _fs;
  const char* _dir;

  bool readIdentity(const char* path, mesh::LocalIdentity& id);
  bool mainMissing() const;

public:
  IdentityStore(FILESYSTEM& fs, const char* dir): _fs(&fs), _dir(dir) { }

  void begin() {
     if (_dir && _dir[0] == '/') { _fs->mkdir(_dir); } }
  /** Generate only when both committed copies are absent and provisioning is allowed. */
  bool loadOrCreateMain(mesh::LocalIdentity& id, mesh::LocalIdentity (*generate)());
  /** Read a verified key pair from the primary or its backup. Leave id unchanged on failure. */
  bool load(const char *name, mesh::LocalIdentity& id);
  bool save(const char *name, const mesh::LocalIdentity& id);
};
