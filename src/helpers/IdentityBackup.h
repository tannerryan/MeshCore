#pragma once

#include "LoRaStorage.h"
#include "TxtDataHelpers.h"

namespace identity_backup {

/// Reject blank passwords, "password" and "123456".
inline bool configured(const char* password) {
  return !StrHelper::isBlank(password) && strcmp(password, "password") && strcmp(password, "123456");
}

/// The shared USB credential survives preference recovery.
constexpr char AdminPath[] = "/_main.id.admin";
constexpr char AdminBackup[] = "/_main.id.admin.bak";
constexpr char AdminPending[] = "/_main.id.admin.tmp";

struct Admin {
  char password[16];
  uint8_t meshLogin;
  uint8_t check[4];

  void checksum(uint8_t* out) const {
    mesh::Utils::sha256(out, sizeof(check), reinterpret_cast<const uint8_t*>(this), offsetof(Admin, check));
  }
  bool read(File& file) {
    uint8_t digest[sizeof(check)];
    if (!file || file.size() != sizeof(*this) ||
        file.read(reinterpret_cast<uint8_t*>(this), sizeof(*this)) != sizeof(*this)) return false;
    checksum(digest);
    return !memcmp(digest, check, sizeof(check)) && !password[15] && meshLogin <= 1;
  }
  ~Admin() { IdentityStore::clearBytes(this, sizeof(*this)); }
};

inline bool readAdmin(FILESYSTEM* fs, const char* path, Admin& value) {
  File file = fs->open(path);
  const bool ok = value.read(file);
  if (file) file.close();
  return ok;
}

/// Only provisioning, credential changes and a rebuild write this record.
inline bool saveAdmin(FILESYSTEM* fs, const char* password, bool meshLogin, const char* current = nullptr) {
  Admin next{};
  strcpy(next.password, password);
  next.meshLogin = meshLogin;
  next.checksum(next.check);
  Admin check{};
  if (!file_snapshot::writePending(fs, AdminPending, [&](File& file) {
    return file.write(reinterpret_cast<const uint8_t*>(&next), sizeof(next)) == sizeof(next);
  }, [&](File& file) { return check.read(file) && !memcmp(&check, &next, sizeof(next)); })) return false;
  const bool saved = file_snapshot::replaceVerified(fs, AdminPath, AdminBackup, AdminPending,
      !current, [&](const char* path, bool promoted) {
        if (!readAdmin(fs, path, check)) return false;
        return promoted ? !memcmp(&check, &next, sizeof(next)) : current && !strcmp(check.password, current);
      });
  if (!saved) fs->remove(AdminPending);
  return saved;
}

/// Initialize enrollment alongside a verified first key, before its promotion.
inline bool initializeAdmin(FILESYSTEM* fs) {
  if (!file_snapshot::missing(fs, AdminBackup)) return false;
  if (file_snapshot::missing(fs, AdminPath)) return saveAdmin(fs, "", false);
  Admin saved{};
  return readAdmin(fs, AdminPath, saved) && !saved.password[0] && !saved.meshLogin;
}

/// A missing record leaves an existing identity usable with enrollment locked.
inline bool loadAdmin(FILESYSTEM* fs, char (&password)[16], bool& meshLogin, bool* enrolled = nullptr) {
  if (enrolled) *enrolled = false;
  IdentityStore::clearBytes(password, sizeof(password));
  meshLogin = false;
  const bool backup = !file_snapshot::missing(fs, AdminBackup);
  if (!backup && file_snapshot::missing(fs, AdminPath)) return true;
  Admin saved{};
  if (!readAdmin(fs, backup ? AdminBackup : AdminPath, saved)) return false;
  memcpy(password, saved.password, sizeof(password));
  meshLogin = saved.meshLogin;
  if (enrolled) *enrolled = true;
  return true;
}

inline void setPassword(bool usb, const char* args, char (&password)[16], char* reply,
                        FILESYSTEM* fs, bool repeater, bool& meshLogin,
                        const char* ethernet = "", const char* guest = "", const char* readOnly = "") {
  const char* separator = strchr(args, ' ');
  if (!usb || (*password && (!separator || strcmp(separator + 1, password)))) {
    strcpy(reply, "Error: USB and current password required");
    return;
  }
  const size_t length = separator ? separator - args : strlen(args);
  strcpy(reply, "Error: invalid password");
  if (!length || length >= sizeof(password) || (separator && !*password)) return;
  for (size_t i = 0; i < length; ++i) if (uint8_t(args[i]) < 0x21 || args[i] == 0x7f) return;
  Admin next{};
  memcpy(next.password, args, length);
  if (!strcmp(next.password, password)) {
    strcpy(reply, "OK");
    return;
  }
  if (!configured(next.password)) return;
  if (!strcmp(next.password, ethernet) || !strcmp(next.password, guest) || !strcmp(next.password, readOnly)) {
    strcpy(reply, "Error: passwords must differ");
    return;
  }
  if (!*password && file_snapshot::missing(fs, AdminPath) && file_snapshot::missing(fs, AdminBackup)) {
    strcpy(reply, "Error: enrollment requires a fresh identity");
    return;
  }
  if (!saveAdmin(fs, next.password, repeater, password)) {
    strcpy(reply, "Error: password save failed, check after reboot");
    return;
  }
  memcpy(password, next.password, sizeof(password));
  meshLogin = repeater;
  strcpy(reply, "OK");
}

/** Handle one identity command. The caller must restart after a true result.
 * The checksum covers all 64 bytes, including the private signing prefix.
 */
template<class Driver, class Save>
bool command(const char* text, char* reply, bool usb, const char* password,
             mesh::LocalIdentity& current, FILESYSTEM* fs, Driver& driver, Save save) {
  constexpr size_t CheckSize = 4;
  uint8_t bytes[PRV_KEY_SIZE + CheckSize];
  constexpr size_t HexSize = 2 * sizeof(bytes);
  strcpy(reply, "Error: USB and admin password required");
  const bool restore = !strncmp(text, "identity import ", 16);
  if (!usb || !configured(password) || (!restore && strncmp(text, "identity export ", 16))) return false;
  const char* args = text + 16;
  const size_t length = strlen(password);
  if (strncmp(args, password, length) || args[length] != (restore ? ' ' : 0)) return false;
  const uint8_t* verified = lora::verifiedKey();
  strcpy(reply, "Error: identity unavailable");
  if (!verified || !current.matches(verified)) return false;
  if (!restore) {
    if (current.writeTo(bytes, PRV_KEY_SIZE) != PRV_KEY_SIZE) return false;
    mesh::Utils::sha256(bytes + PRV_KEY_SIZE, CheckSize, bytes, PRV_KEY_SIZE);
    mesh::Utils::toHex(reply, bytes, sizeof(bytes));
    IdentityStore::clearBytes(bytes, sizeof(bytes));
    return false;
  }

  strcpy(reply, "Error: invalid identity");
  const char* hex = args + length + 1;
  if (strlen(hex) != HexSize) return false;
  for (size_t i = 0; i < HexSize; ++i) if (!mesh::Utils::isHexChar(hex[i])) return false;
  if (!mesh::Utils::fromHex(bytes, sizeof(bytes), hex)) return false;
  uint8_t check[CheckSize];
  mesh::Utils::sha256(check, sizeof(check), bytes, PRV_KEY_SIZE);
  mesh::LocalIdentity candidate;
  const bool valid = !memcmp(check, bytes + PRV_KEY_SIZE, CheckSize) &&
                     mesh::LocalIdentity::validatePrivateKey(bytes);
  if (valid) candidate.readFrom(bytes, PRV_KEY_SIZE);
  IdentityStore::clearBytes(bytes, sizeof(bytes));
  if (!valid) return false;

  bool restored = false;
  if (candidate.matchesKeyPair(current)) {
    strcpy(reply, "OK - identity unchanged");
  } else {
    driver.disableTx();
    restored = lora::saveMarker(fs, lora::RevokedPath) && save(candidate);
    strcpy(reply, restored ? "OK - TX off, restarting" : "Error: check identity and TX after reboot");
  }
  IdentityStore::clearBytes(&candidate, sizeof(candidate));
  return restored;
}

} // namespace identity_backup
