#include <gtest/gtest.h>

#define ESP32
#include "../../src/helpers/IdentityStore.cpp"
namespace file_snapshot {
/// Abort the test if storage recovery fails.
[[noreturn]] void storageError() { std::abort(); }
}
#include "../../src/helpers/ClientACL.cpp"
#include "../../src/helpers/TransportKeyStore.cpp"
#include "../../src/helpers/RegionMap.cpp"
#include <helpers/CompanionNodePrefs.h>
#include <helpers/SerialCommandReader.h>
namespace m7 {
static const uint8_t* key;
const uint8_t* verifiedKey() { return key; }
}
#define ARDUINO_ARCH_ESP32
#include <helpers/IdentityBackup.h>
#undef ARDUINO_ARCH_ESP32
#undef ESP32

/// Mark rederived secrets so the fixture can distinguish them from stored bytes.
void mesh::LocalIdentity::calcSharedSecret(uint8_t* dest, const uint8_t* peer) const {
  memset(dest, peer[0], PUB_KEY_SIZE);
}

/// Initialize a synthetic public identity.
mesh::Identity::Identity() : pub_key{} {}
/// Initialize a synthetic key pair.
mesh::LocalIdentity::LocalIdentity() : prv_key{} {}
/// Validate the synthetic identity pair in this fixture.
bool mesh::LocalIdentity::validKeyPair() const { return pub_key[0] != 0 && pub_key[0] != 0xff; }

/// Model key derivation with disposable bytes only.
bool mesh::LocalIdentity::validatePrivateKey(const uint8_t* key) { return key[0] && key[0] != 0xff; }
void mesh::LocalIdentity::readFrom(const uint8_t* key, size_t length) {
  ASSERT_EQ(length, sizeof(prv_key));
  memcpy(prv_key, key, length);
  pub_key[0] = key[0];
}
size_t mesh::LocalIdentity::writeTo(uint8_t* key, size_t length) {
  if (length != sizeof(prv_key)) return 0;
  memcpy(key, prv_key, length);
  return length;
}

/// Read the synthetic identity from a fixture stream.
bool mesh::LocalIdentity::readFrom(Stream& stream) {
  return stream.readBytes(pub_key, PUB_KEY_SIZE) == PUB_KEY_SIZE &&
         stream.readBytes(prv_key, PRV_KEY_SIZE) == PRV_KEY_SIZE;
}

/// Write the synthetic identity to a fixture stream.
bool mesh::LocalIdentity::writeTo(Stream& stream) const {
  return stream.write(pub_key, PUB_KEY_SIZE) == PUB_KEY_SIZE &&
         stream.write(prv_key, PRV_KEY_SIZE) == PRV_KEY_SIZE;
}

namespace {
/// Simulate a booted node, its USB commands and the existing grant store.
class IdentityBackup : public testing::TestWithParam<const char*> {
protected:
  fs::FS fs;
  IdentityStore store{fs, GetParam()};
  const std::string path = std::string(GetParam()) + "/_main.id";
  mesh::LocalIdentity current;
  NodePrefs prefs;
  char reply[163]{};
  struct Driver {
    bool allowed = true;
    void disableTx() { allowed = false; }
    bool txAllowed() const { return allowed; }
    bool ready(const LoRaProfile&) const { return true; }
    bool authorize(const LoRaProfile&) { allowed = true; return true; }
    void formatReceiverHealth(char*, size_t) {}
  } driver;

  void SetUp() override {
    m7::key = current.pub_key;
    prefs.freq = 910.525f;
    prefs.bw = 62.5f;
    prefs.sf = 7;
    prefs.cr = 5;
    provision(42);
    ASSERT_TRUE(set("fixture"));
  }
  void TearDown() override { m7::key = nullptr; }

  void provision(uint8_t first) {
    fs.files.clear();
    uint8_t key[PRV_KEY_SIZE]{first};
    key[PRV_KEY_SIZE - 1] = first + 1;
    current.readFrom(key, sizeof(key));
    ASSERT_TRUE(store.save("_main", current));
    prefs.password[0] = 0;
    ASSERT_TRUE(identity_backup::initializeAdmin(&fs));
    bool enrolled = false;
    ASSERT_TRUE(identity_backup::loadAdmin(&fs, prefs.password, prefs.meshLogin, &enrolled));
    ASSERT_TRUE(enrolled);
  }
  bool set(const char* args, bool usb = true, bool repeater = false) {
    identity_backup::setPassword(usb, args, prefs.password, reply, &fs, repeater, prefs.meshLogin,
                                 "network", "guest", "readonly");
    return !strcmp(reply, "OK");
  }
  bool runCommand(const std::string& text, bool usb = true) {
    return identity_backup::command(text.c_str(), reply, usb, prefs.password, current, &fs, driver,
        [&](const mesh::LocalIdentity& replacement) { return store.save("_main", replacement, &current); });
  }
  void reboot() {
    ASSERT_TRUE(store.loadOrCreateMain(current, [] {
      ADD_FAILURE() << "Unexpected provisioning";
      return mesh::LocalIdentity();
    }, identity_backup::initializeAdmin));
    prefs.password[0] = 0;
    ASSERT_TRUE(identity_backup::loadAdmin(&fs, prefs.password, prefs.meshLogin));
  }
};

INSTANTIATE_TEST_SUITE_P(Storage, IdentityBackup, testing::Values("", "/identity"));

TEST_P(IdentityBackup, FirstSetupResumesWithTheVerifiedStagedKey) {
  using namespace identity_backup;
  for (const auto& destination : {std::string(AdminPath), path}) {
    fs = {};
    fs.fail_rename_to = destination;
    ASSERT_FALSE(store.loadOrCreateMain(current, [] {
      mesh::LocalIdentity id;
      id.pub_key[0] = 71;
      return id;
    }, initializeAdmin));
    const auto first = current;
    ASSERT_TRUE(fs.exists((path + ".tmp").c_str()));
    EXPECT_FALSE(fs.exists(path.c_str()));
    fs.fail_rename_to.clear();
    current = {};
    reboot();
    EXPECT_TRUE(current.matchesKeyPair(first));
    EXPECT_TRUE(set("first"));
    reboot();
    EXPECT_STREQ(prefs.password, "first");
  }
}

TEST_P(IdentityBackup, ChangingFromARoleWithoutEnrollmentCannotInitializeAdmin) {
  fs = {};
  ASSERT_TRUE(store.loadOrCreateMain(current, [] {
    mesh::LocalIdentity id;
    id.pub_key[0] = 72;
    return id;
  }));
  const auto before = fs.files;
  reboot();
  EXPECT_FALSE(set("first"));
  EXPECT_EQ(fs.files, before);
}

TEST_P(IdentityBackup, PasswordSetupIsLocalPersistentAndExcludedFromExports) {
  provision(42);
  reboot();
  const auto writes = fs.writeOpens;
  EXPECT_FALSE(set("fixture", false));
  for (auto invalid : {"", " ", "password", "123456", "abc\t", "0123456789abcdef"}) EXPECT_FALSE(set(invalid));
  EXPECT_EQ(fs.writeOpens, writes);
  ASSERT_TRUE(set("fixture"));
  EXPECT_FALSE(prefs.meshLogin);
  EXPECT_FALSE(set("changed"));
  EXPECT_FALSE(set("changed wrong"));
  EXPECT_FALSE(set("fixture wrong"));
  EXPECT_FALSE(set("changed fixture", false, true));
  ASSERT_TRUE(set("fixture fixture", true, true));
  EXPECT_FALSE(prefs.meshLogin);
  EXPECT_EQ(fs.writeOpens, writes + 1);
  for (auto conflict : {"guest fixture", "readonly fixture", "network fixture"}) EXPECT_FALSE(set(conflict, true, true));
  ASSERT_TRUE(set("changed fixture", true, true));
  reboot();
  EXPECT_TRUE(prefs.meshLogin);
  EXPECT_STREQ(prefs.password, "changed");
  ASSERT_TRUE(set("changed changed", true, true));
  EXPECT_EQ(fs.writeOpens, writes + 2);
  std::vector<uint8_t> bytes;
  File output(bytes, SIZE_MAX);
  ASSERT_TRUE(prefs.saveSerial(output));
  EXPECT_EQ(std::string(bytes.begin(), bytes.end()).find("changed"), std::string::npos);
  EXPECT_FALSE(runCommand("identity export fixture"));
  EXPECT_EQ(strncmp(reply, "Error", 5), 0);
}

TEST_P(IdentityBackup, EnrollmentSurvivesSettingsLossAndRoleChanges) {
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, false));
  ASSERT_TRUE(set("rotated fixture", true, true));
  fs.files["/prefs.json.bak"] = fs.files["/prefs.json"];
  fs.files["/prefs.json"].clear();
  NodePrefs recovered;
  lora::State state;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", recovered, state));
  ASSERT_TRUE(identity_backup::loadAdmin(&fs, recovered.password, recovered.meshLogin));
  EXPECT_STREQ(recovered.password, "rotated");
  EXPECT_TRUE(recovered.meshLogin);
  fs.files.erase("/prefs.json");
  fs.files.erase("/prefs.json.bak");
  reboot();
  EXPECT_FALSE(set("new", true, true));
  EXPECT_TRUE(set("local rotated"));
  reboot();
  EXPECT_FALSE(prefs.meshLogin);
  EXPECT_STREQ(prefs.password, "local");
  fs.files[identity_backup::AdminPath].clear();
  EXPECT_FALSE(identity_backup::loadAdmin(&fs, recovered.password, recovered.meshLogin));
}

TEST_P(IdentityBackup, MissingEnrollmentDoesNotUnlockAnExistingKey) {
  fs.files.erase(identity_backup::AdminPath);
  reboot();
  const auto writes = fs.writeOpens;
  EXPECT_FALSE(set("new"));
  EXPECT_EQ(fs.writeOpens, writes);
  const std::string legacy = R"({pass:"legacy"})";
  std::vector<uint8_t> bytes(legacy.begin(), legacy.end());
  File settings(bytes, 0);
  ASSERT_TRUE(prefs.loadSerial(settings));
  EXPECT_STREQ(prefs.password, "");
  bool enrolled = true;
  ASSERT_TRUE(identity_backup::loadAdmin(&fs, prefs.password, prefs.meshLogin, &enrolled));
  EXPECT_FALSE(enrolled);
  reboot();
  EXPECT_FALSE(set("new", true, true));
  EXPECT_FALSE(set("new legacy", true, true));
  EXPECT_EQ(fs.writeOpens, writes);
}

TEST_P(IdentityBackup, InterruptedCredentialSaveUsesOnePasswordBeforeAndAfterBoot) {
  using namespace identity_backup;
  const auto original = fs;
  for (int fault = 0; fault < 5; ++fault) {
    SCOPED_TRACE(fault);
    fs = original;
    switch (fault) {
      case 0: fs.limit_write_to = AdminPending; break;
      case 1: fs.fail_rename_to = AdminBackup; break;
      case 2: fs.fail_rename_to = AdminPath; break;
      case 3: fs.fail_remove = AdminBackup; break;
      case 4:
        ASSERT_TRUE(fs.rename(AdminPath, AdminBackup));
        fs.corrupt_read_from = AdminPath;
        break;
    }
    EXPECT_FALSE(set("changed fixture"));
    EXPECT_STREQ(prefs.password, "fixture");
    if (fault == 3) {
      fs.unreadable = AdminBackup;
      EXPECT_FALSE(loadAdmin(&fs, prefs.password, prefs.meshLogin));
      fs.unreadable.clear();
    }
    reboot();
    EXPECT_STREQ(prefs.password, "fixture");
  }
  fs.fail_remove.clear();
  ASSERT_TRUE(set("changed fixture"));
  reboot();
  EXPECT_STREQ(prefs.password, "changed");
}

TEST_P(IdentityBackup, RequiresFreshUsbAdminPasswordAndExactValidKey) {
  const auto writes = fs.writeOpens;
  ASSERT_FALSE(runCommand("identity export fixture"));
  const std::string key = reply;
  ASSERT_EQ(key.size(), 136U);
  EXPECT_FALSE(runCommand("identity import fixture " + key));
  EXPECT_STREQ(reply, "OK - identity unchanged");
  for (auto password : {"", "   ", "password", "123456", "fixture"}) {
    strcpy(prefs.password, password);
    for (bool usb : {false, true}) {
      const std::string attempt = usb && !strcmp(password, "fixture") ? "wrong" : password;
      EXPECT_FALSE(runCommand("identity export " + attempt, usb));
      EXPECT_EQ(strncmp(reply, "Error", 5), 0);
      EXPECT_FALSE(runCommand("identity import " + attempt + " " + key, usb));
      EXPECT_EQ(strncmp(reply, "Error", 5), 0);
    }
  }
  EXPECT_FALSE(runCommand("identity export fixture extra"));
  EXPECT_EQ(strncmp(reply, "Error", 5), 0);
  EXPECT_FALSE(runCommand("identity export"));
  EXPECT_EQ(strncmp(reply, "Error", 5), 0);
  for (const auto& invalid : {key.substr(1), key + "0", "Z" + key.substr(1),
                              "3" + key.substr(1), std::string(136, '0')}) {
    EXPECT_FALSE(runCommand("identity import fixture " + invalid));
    EXPECT_STREQ(reply, "Error: invalid identity");
  }
  EXPECT_TRUE(driver.allowed);
  EXPECT_EQ(fs.writeOpens, writes);
}

TEST_P(IdentityBackup, RestoresExactIdentityAcrossResetAndRequiresNewUsbGrant) {
  const auto original = current;
  ASSERT_FALSE(runCommand("identity export fixture"));
  const std::string backup = reply;
  provision(57);
  ASSERT_TRUE(set("new-credentials"));
  auto grant = [&](bool on) { return lora::saveConfig(&fs, "companion", prefs, on); };
  ASSERT_TRUE(grant(true));
  const unsigned writes = fs.writeOpens;
  EXPECT_FALSE(runCommand("identity import fixture " + backup));
  const std::string line = "identity import new-credentials " + backup + "\r";
  std::vector<uint8_t> bytes(line.begin(), line.end());
  File port(bytes, 0);
  SerialCommandReader reader;
  char command[176];
  ASSERT_FALSE(reader.read(port, command));
  ASSERT_FALSE(reader.read(port, command));
  ASSERT_TRUE(reader.read(port, command));
  ASSERT_TRUE(runCommand(command));
  EXPECT_FALSE(driver.allowed);
  EXPECT_EQ(fs.writeOpens - writes, 2U);  // TX marker and staged identity.
  reboot();
  EXPECT_TRUE(current.matchesKeyPair(original));
  NodePrefs loaded;
  lora::State state;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
  EXPECT_EQ(fs.writeOpens - writes, 2U);
  for (bool usb : {false, true}) {
    ASSERT_TRUE(lora::command(driver, &fs, "/prefs.json", "companion", LoRaProfile::from(prefs),
                              "lora tx confirm", reply, usb, grant));
    EXPECT_EQ(driver.allowed, usb);
    ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
    EXPECT_EQ(state, usb ? lora::State::On : lora::State::Off);
  }
}

TEST_P(IdentityBackup, FailedReplacementKeepsRunningAndBootIdentity) {
  ASSERT_FALSE(runCommand("identity export fixture"));
  const std::string request = std::string("identity import fixture ") + reply;
  for (int fault = 0; fault < 7; ++fault) {
    SCOPED_TRACE(fault);
    fs = {};
    provision(57);
    ASSERT_TRUE(set("fixture"));
    const auto before = current;
    const auto backup = path + ".bak";
    switch (fault) {
      case 0: fs.limit_write_to = "/tx_revoked.tmp"; break;
      case 1: fs.limit_write_to = path + ".tmp"; break;
      case 2: fs.fail_rename_to = backup; break;
      case 3: fs.fail_rename_to = path; break;
      case 4: fs.fail_remove = backup; break;
      case 5:
      case 6:
        ASSERT_TRUE(fs.rename(path.c_str(), backup.c_str()));
        if (fault == 5) {
          fs.corrupt_read_from = path;
          fs.corrupt_offset = PUB_KEY_SIZE + PRV_KEY_SIZE - 1;
        } else {
          fs.unreadable = path;
          fs.fail_remove = path;
          fs.fail_rename_to = path + ".tmp";
        }
        break;
    }
    EXPECT_FALSE(runCommand(request));
    EXPECT_EQ(strncmp(reply, "Error", 5), 0);
    EXPECT_TRUE(current.matchesKeyPair(before));
    EXPECT_FALSE(fs.exists((path + ".tmp").c_str()));
    EXPECT_FALSE(driver.allowed);
    fs.unreadable.clear();
    if (fault == 4 || fault == 6) {
      ASSERT_TRUE(fs.exists(path.c_str()));
      ASSERT_TRUE(fs.exists(backup.c_str()));
      EXPECT_TRUE(lora::revoked(&fs, "/prefs.json"));
      fs.unreadable = backup;
      EXPECT_FALSE(store.load("_main", current));
      fs.unreadable.clear();
    }
    reboot();
    EXPECT_TRUE(current.matchesKeyPair(before));
    fs.limit_write_to.clear();
    fs.fail_remove.clear();
    fs.fail_rename_to.clear();
    ASSERT_TRUE(runCommand(request));
    reboot();
    EXPECT_EQ(current.pub_key[0], 42);
  }
}
}

TEST(IdentityStore, PreservesPrimaryWhenStagedWriteIsShort) {
  fs::FS fs;
  IdentityStore storage(fs, "");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  fs.limit_write_to = "/_main.id.tmp";
  fs.write_limit = PUB_KEY_SIZE + PRV_KEY_SIZE - 1;
  EXPECT_FALSE(storage.save("_main", replacement));
  EXPECT_FALSE(fs.exists("/_main.id.tmp"));

  mesh::LocalIdentity loaded;
  EXPECT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matches(loaded));
}

/// A failed move to the rollback name must leave the original in place.
TEST(IdentityStore, PreservesPrimaryWhenBackupRenameFails) {
  fs::FS fs;
  IdentityStore storage(fs, "");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  fs.fail_rename_to = "/_main.id.bak";
  EXPECT_FALSE(storage.save("_main", replacement));

  mesh::LocalIdentity loaded;
  EXPECT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matches(loaded));
}

TEST(IdentityStore, RecoversBackupWhenPromotionFails) {
  fs::FS fs;
  IdentityStore storage(fs, "/identity");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  fs.fail_rename_to = "/identity/_main.id";
  EXPECT_FALSE(storage.save("_main", replacement));
  EXPECT_FALSE(fs.exists("/identity/_main.id"));

  mesh::LocalIdentity loaded;
  EXPECT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matches(loaded));

  fs.fail_rename_to.clear();
  EXPECT_TRUE(storage.save("_main", replacement));
  EXPECT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(replacement.matches(loaded));
  EXPECT_FALSE(fs.exists("/identity/_main.id.bak"));
}

TEST(IdentityStore, PreservesPrimaryWhenPrivateKeyReadbackDiffers) {
  fs::FS fs;
  IdentityStore storage(fs, "");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  fs.corrupt_read_from = "/_main.id.tmp";
  fs.corrupt_offset = PUB_KEY_SIZE;
  EXPECT_FALSE(storage.save("_main", replacement));

  mesh::LocalIdentity loaded;
  ASSERT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matchesKeyPair(loaded));
}

/// A different on-disk key cannot be overwritten as the running identity.
TEST(IdentityStore, RefusesMismatchedRunningIdentity) {
  fs::FS fs;
  IdentityStore storage(fs, "");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  EXPECT_FALSE(storage.save("_main", replacement, &replacement));

  mesh::LocalIdentity loaded;
  ASSERT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matchesKeyPair(loaded));
}

TEST(IdentityStore, BootCreatesOnlyOnEmptyStorageAndReusesTheSavedIdentity) {
  fs::FS fs;
  IdentityStore store(fs, "/identity");
  mesh::LocalIdentity id;
  auto generate = [] {
    mesh::LocalIdentity fresh;
    fresh.pub_key[0] = 42;
    return fresh;
  };
  ASSERT_TRUE(store.loadOrCreateMain(id, generate));
  const auto committed = fs.files;
  auto unexpected = [] {
    ADD_FAILURE() << "Existing identity must not be regenerated";
    return mesh::LocalIdentity();
  };
  ASSERT_TRUE(store.loadOrCreateMain(id, unexpected));
  EXPECT_EQ(fs.files, committed);
  fs.files["/identity/_main.id"].push_back(1);
  EXPECT_FALSE(store.loadOrCreateMain(id, unexpected));
  fs.files["/identity/_main.id"].resize(12);
  const auto corrupt = fs.files;
  EXPECT_FALSE(store.loadOrCreateMain(id, unexpected));
  EXPECT_EQ(fs.files, corrupt);
  fs.files["/identity/_main.id.bak"] = committed.at("/identity/_main.id");
  ASSERT_TRUE(store.loadOrCreateMain(id, unexpected));
  EXPECT_EQ(id.pub_key[0], 42);
  fs.files.erase("/identity/_main.id");
  fs.files["/identity/_main.id.bak"].clear();
  EXPECT_FALSE(store.loadOrCreateMain(id, unexpected));
}

TEST(IdentityStore, FailedFirstSaveCannotStartWithATemporaryIdentity) {
  fs::FS fs;
  IdentityStore store(fs, "");
  fs.allow_rename = false;
  mesh::LocalIdentity id;
  EXPECT_FALSE(store.loadOrCreateMain(id, [] {
    mesh::LocalIdentity fresh;
    fresh.pub_key[0] = 42;
    return fresh;
  }));
  EXPECT_FALSE(store.load("_main", id));
}

/// Renewal retains the last queued reading only for the same live subscription.
TEST(ClientACL, TelemetryExpiresAndResetsOnLayoutChange) {
  ClientInfo client{};
  uint8_t fields[] = {1, LPP_TEMPERATURE, 0, 1};
  const uint8_t data[] = {1, LPP_TEMPERATURE, 0, 42};
  client.subscribe(fields, sizeof(fields), 100, 5);
  client.recordTelemetry(data, sizeof(data));
  client.subscribe(fields, sizeof(fields), 104, 5);
  EXPECT_EQ(client.extra.sensor.prev_telem[3], 42);
  fields[0] = 2;
  client.subscribe(fields, sizeof(fields), 105, 5);
  EXPECT_EQ(client.extra.sensor.prev_telem[3], 0);
  EXPECT_TRUE(client.subscribed(109));
  EXPECT_FALSE(client.subscribed(110));
  EXPECT_FALSE(client.subscribed(100));
}

/// Verify that reloading derives client secrets and removal clears the vacated slot.
TEST(ClientACL, ReloadDerivesSecretsAndCompactionClearsVacatedSlot) {
  fs::FS fs;
  ClientACL acl;
  mesh::LocalIdentity local;
  for (uint8_t i = 1; i <= MAX_CLIENTS; ++i) {
    mesh::Identity peer;
    peer.pub_key[0] = i;
    auto* c = acl.putClient(peer, i == 2 ? PERM_ACL_ADMIN : PERM_ACL_READ_ONLY);
    ASSERT_NE(c, nullptr);
    c->extra.room.sync_since = 100 + i;
  }
  ASSERT_TRUE(acl.save(&fs));
  EXPECT_EQ(fs.files.at("/s_contacts").size(), MAX_CLIENTS * 104U);
  ClientACL restored;
  restored.load(&fs, local);
  ASSERT_EQ(restored.getNumClients(), MAX_CLIENTS);
  auto* tail = restored.getClientByIdx(MAX_CLIENTS - 1);
  EXPECT_EQ(tail->shared_secret[0], MAX_CLIENTS);
  EXPECT_EQ(tail->extra.room.sync_since, 100 + MAX_CLIENTS);
  EXPECT_EQ(tail->extra.sensor.expires_at, 0U);
  const auto writes = fs.writeOpens;
  tail->extra.sensor.expires_at = 12345;
  ASSERT_TRUE(restored.save(&fs));
  EXPECT_EQ(fs.writeOpens, writes);
  restored.load(&fs, local);
  ASSERT_EQ(restored.getNumClients(), MAX_CLIENTS);
  EXPECT_EQ(tail->extra.room.sync_since, 100 + MAX_CLIENTS);
  EXPECT_EQ(tail->extra.sensor.expires_at, 0U);
  tail->last_activity = 1;
  uint8_t removed = 1;
  ASSERT_TRUE(restored.applyPermissions(local, &removed, 1, PERM_ACL_GUEST));
  EXPECT_EQ(restored.getClientByIdx(0)->id.pub_key[0], 2);
  EXPECT_EQ(restored.getNumClients(), MAX_CLIENTS - 1);
  EXPECT_EQ(tail->last_activity, 0U);
  EXPECT_EQ(tail->permissions, 0);

  mesh::Packet packet;
  packet.header = ROUTE_TYPE_DIRECT;
  uint8_t reply[MAX_PACKET_PAYLOAD] = {42};
  EXPECT_EQ(restored.writeAccessList(reply, packet, true), 11);
  EXPECT_EQ(reply[0], 42);
  EXPECT_EQ(reply[4], 2);
  EXPECT_EQ(reply[10], PERM_ACL_ADMIN);
  EXPECT_EQ(restored.writeAccessList(reply, packet, false), 4 + 22 * 7);
  packet.header = ROUTE_TYPE_TRANSPORT_FLOOD;
  for (uint8_t width = 1; width <= 3; ++width) {
    const uint8_t hops = width == 1 ? 63 : 64 / width;
    packet.setPathHashSizeAndCount(width, hops);
    EXPECT_EQ(restored.writeAccessList(reply, packet, false), 4 + 13 * 7);
  }
}

/// Reject empty names and a bare hash while accepting valid prefixes and the wildcard.
TEST(RegionMap, RejectsEmptyPrefixesAndNamesAfterOptionalHash) {
  TransportKeyStore keys;
  RegionMap regions(keys);
  auto* region = regions.putRegion("Alpha", 0);
  ASSERT_NE(region, nullptr);
  EXPECT_EQ(regions.findByNamePrefix("#Al"), region);
  EXPECT_EQ(regions.findByNamePrefix("*"), &regions.getWildcard());
  for (const char* empty : {"", "#"}) {
    EXPECT_EQ(regions.findByNamePrefix(empty), nullptr);
    EXPECT_EQ(regions.putRegion(empty, 0), nullptr);
  }
  EXPECT_EQ(regions.getCount(), 1);
}

/// Preserve the saved region hierarchy and timestamp when a save fails.
TEST(RegionMap, DiscoveryTimestampAndHierarchyCommitTogether) {
  fs::FS fs;
  TransportKeyStore keys;
  RegionMap regions(keys);
  auto* root = regions.putRegion("Alpha", 0);
  ASSERT_NE(root, nullptr);
  auto* child = regions.putRegion("Bravo", root->id);
  ASSERT_NE(child, nullptr);
  regions.setHomeRegion(child);
  ASSERT_TRUE(regions.save(&fs, 100));
  EXPECT_EQ(fs.files.at("/regions2").size(), 11 + 2 * 36U);
  fs.fail_rename_to = "/regions2";
  regions.clear();
  EXPECT_FALSE(regions.save(&fs, 200));
  EXPECT_EQ(regions.lastModified(), 100U);
  RegionMap restored(keys);
  ASSERT_TRUE(restored.load(&fs));
  EXPECT_EQ(restored.lastModified(), 100U);
  EXPECT_EQ(restored.getCount(), 2);
  ASSERT_NE(restored.getHomeRegion(), nullptr);
  EXPECT_STREQ(restored.getHomeRegion()->name, "Bravo");
  EXPECT_EQ(restored.getHomeRegion()->parent, root->id);
}

/// Run identity persistence and recovery checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
