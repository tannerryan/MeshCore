#include <gtest/gtest.h>
#include <string>

#define ESP32
#define MAX_CONTACTS 350
#include "helpers/FileSnapshot.h"

// Use the in-memory filesystem above and the board's TX binding path below.
namespace m7 {
static uint8_t key[PUB_KEY_SIZE] = {42};
const uint8_t* verifiedKey() { return key; }
}
#define ARDUINO_ARCH_ESP32
#include "helpers/LoRaStorage.h"
#undef ARDUINO_ARCH_ESP32
#include "helpers/CompanionNodePrefs.h"
#include "../../examples/companion_radio/ContactJournal.cpp"
#undef ESP32

/// Initialize a synthetic public identity.
mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }

namespace {
constexpr char Path[] = "/prefs.json";

/// Write bytes to the simulated output stream.
void write(fs::FS& fs, const char* path, const std::string& contents) {
  fs.files[path] = {contents.begin(), contents.end()};
}
}

TEST(FileSnapshot, CommittedDeletionWinsEvenWhenBackupCannotOpen) {
  fs::FS fs;
  write(fs, Path, "");
  write(fs, "/prefs.json.bak", "old");
  write(fs, "/prefs.json.tmp", "pending");
  fs.unreadable = "/prefs.json.bak";
  bool found;
  size_t applied = SIZE_MAX;
  auto load = [&]() {
    return file_snapshot::load(&fs, Path, [](File& f) { return f.size() % 3 == 0; },
        [&](File& f) { applied = f.size(); return true; }, found);
  };
  ASSERT_TRUE(fs.exists(fs.unreadable.c_str()));
  ASSERT_TRUE(load());
  EXPECT_TRUE(found);
  EXPECT_EQ(applied, 0U);
  write(fs, Path, "x");
  EXPECT_FALSE(load());
  fs.unreadable.clear();
  EXPECT_TRUE(load());
  EXPECT_EQ(applied, 3U);
  fs.unreadable = Path;
  EXPECT_FALSE(load());
}

TEST(FileSnapshot, RetainsThePreviousFileAfterShortWrite) {
  std::vector<uint8_t> bytes;
  File file(bytes, 1);
  lora::Writer writer(file, 0);
  const uint8_t pair[] = {1, 2};
  ASSERT_EQ(writer.write(pair, 2), 1U);
  file = File(bytes, 3);
  EXPECT_EQ(writer.write(3), 0U);
  EXPECT_EQ(writer.write(pair, 2), 0U);
  EXPECT_EQ(bytes.size(), 1U);

  fs::FS fs;
  lora::State state;
  NodePrefs previous;
  strcpy(previous.node_name, "First");
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", previous, false));

  NodePrefs replacement;
  strcpy(replacement.node_name, "Replacement");
  fs.limit_write_to = "/prefs.json.tmp";
  fs.write_limit = 10;
  EXPECT_FALSE(lora::saveConfig(&fs, "companion", replacement, false));
  EXPECT_FALSE(fs.exists("/prefs.json.tmp"));

  NodePrefs loaded;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_STREQ(previous.node_name, loaded.node_name);

  fs.limit_write_to.clear();
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", replacement, false));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_STREQ(replacement.node_name, loaded.node_name);
}

TEST(FileSnapshot, ReadsTheBackupAfterAnInterruptedPromotion) {
  fs::FS fs;
  lora::State state;
  NodePrefs previous;
  strcpy(previous.node_name, "First");
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", previous, false));

  NodePrefs replacement;
  strcpy(replacement.node_name, "Replacement");
  fs.fail_rename_to = Path;
  EXPECT_FALSE(lora::saveConfig(&fs, "companion", replacement, false));
  EXPECT_FALSE(fs.exists(Path));

  NodePrefs loaded;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_STREQ(previous.node_name, loaded.node_name);

  fs.fail_rename_to.clear();
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", replacement, false));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_STREQ(replacement.node_name, loaded.node_name);
  EXPECT_FALSE(fs.exists("/prefs.json.bak"));
}

/// Binary commands can change preferences without marking them dirty.
TEST(FileSnapshot, ComparesCleanPreferencesBeforeWriting) {
  fs::FS fs;
  NodePrefs prefs;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, false));
  prefs.clearDirty();
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, false));
  EXPECT_EQ(fs.writeOpens, 1U);
  prefs.path_hash_mode = 0;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, false));
  EXPECT_EQ(fs.writeOpens, 2U);
}

/// Retry a verified stage or cleanup without rewriting the payload.
TEST(FileSnapshot, ResumesOnlyByteIdenticalStagesAndVerifiesCommittedBytes) {
  fs::FS fs;
  write(fs, Path, "old");
  auto save = [&] {
    return file_snapshot::saveIfChanged(&fs, Path,
        [](File& file) { return file.write(reinterpret_cast<const uint8_t*>("new"), 3) == 3; },
        [](File& file) { return file.size() == 3; },
        [](File& file) {
          uint8_t bytes[3];
          return file.read(bytes, sizeof(bytes)) == sizeof(bytes) && !memcmp(bytes, "new", sizeof(bytes));
        });
  };
  fs.fail_rename_to = Path;
  ASSERT_FALSE(save());
  ASSERT_EQ(fs.writeOpens, 1U);
  fs.fail_rename_to.clear();
  fs.fail_remove = "/prefs.json.bak";
  EXPECT_FALSE(save());
  EXPECT_EQ(fs.writeOpens, 1U);
  EXPECT_FALSE(save());
  EXPECT_EQ(fs.writeOpens, 1U);
  fs.fail_remove.clear();
  write(fs, "/prefs.json.tmp", "stale");
  EXPECT_TRUE(save());
  EXPECT_FALSE(fs.exists("/prefs.json.tmp"));
  EXPECT_EQ(fs.writeOpens, 1U);
  fs.files[Path][0] = 'x';
  EXPECT_TRUE(save());
  EXPECT_EQ(fs.writeOpens, 2U);
}

TEST(FileSnapshot, InterruptedRepairRetainsVerifiedBackup) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  lora::State state;
  strcpy(prefs.node_name, "Original");
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, false));
  fs.files["/prefs.json.bak"] = fs.files.at(Path);
  fs.files[Path][fs.files[Path].size() - 3] ^= 1;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Unknown);
  fs.fail_rename_to = Path;
  strcpy(loaded.node_name, "Other");
  EXPECT_FALSE(lora::saveConfig(&fs, "companion", loaded, false));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_STREQ(loaded.node_name, "Original");
}

TEST(FileSnapshot, PermissionRequiresAnIntactPrimaryForTheSameRoleAndProfile) {
  fs::FS fs;
  NodePrefs p, loaded;
  lora::State state;
  p.freq = 800.123f;
  p.bw = 125;
  p.sf = 9;
  p.cr = 6;
  p.tx_power_dbm = 3;
  p.path_hash_mode = 2;
  p.advert_loc_policy = ADVERT_LOC_SHARE;
  p.getRadioPrefs()->setAirtimeFactor(3);
  EXPECT_FALSE(lora::loadConfig(&fs, "companion", loaded, state));
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", p, true));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::On);
  EXPECT_FLOAT_EQ(loaded.freq, p.freq);
  EXPECT_FLOAT_EQ(loaded.bw, p.bw);
  EXPECT_EQ(loaded.sf, p.sf);
  EXPECT_EQ(loaded.cr, p.cr);
  EXPECT_EQ(loaded.tx_power_dbm, p.tx_power_dbm);
  EXPECT_EQ(loaded.path_hash_mode, 2);
  EXPECT_EQ(loaded.advert_loc_policy, ADVERT_LOC_SHARE);
  const auto writes = fs.writeOpens;
  p.getRadioPrefs()->setAirtimeFactor(3);
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", p, true));
  EXPECT_EQ(fs.writeOpens, writes);
  m7::key[PUB_KEY_SIZE - 1] ^= 1;
  EXPECT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Unbound);
  m7::key[PUB_KEY_SIZE - 1] ^= 1;
  ASSERT_TRUE(lora::loadConfig(&fs, "repeater", loaded, state));
  EXPECT_EQ(state, lora::State::Unknown);
  fs.corrupt_read_from = Path;
  fs.corrupt_offset = 2;
  EXPECT_FALSE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Fault);
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", p, true));
  fs.fail_rename_to = Path;
  p.sf++;
  EXPECT_FALSE(lora::saveConfig(&fs, "companion", p, false));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(loaded.sf, 9);
  EXPECT_EQ(state, lora::State::Unknown);
}

TEST(FileSnapshot, CompanionRetainsExplicitZeroAndSelectiveContactSettings) {
  fs::FS fs;
  NodePrefs prefs;
  EXPECT_EQ(prefs.manual_add_contacts, 0);
  EXPECT_EQ(prefs.autoadd_config, 0);
  EXPECT_EQ(prefs.autoadd_max_hops, 0);
  for (int choice : {-1, 0, 2, 4, 8, 16, 31}) {
    const int mask = choice < 0 ? 0 : choice;
    prefs.manual_add_contacts = choice < 0 ? 0 : 1;
    prefs.autoadd_config = mask;
    prefs.autoadd_max_hops = mask ? 3 : 0;
    ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, false));
    NodePrefs loaded, updated;
    lora::State state;
    ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
    strcpy(loaded.node_name, "Updated");
    ASSERT_TRUE(lora::saveConfig(&fs, "companion", loaded, false));
    ASSERT_TRUE(lora::loadConfig(&fs, "companion", updated, state));
    EXPECT_EQ(state, lora::State::Off);
    EXPECT_STREQ(updated.node_name, "Updated");
    EXPECT_EQ(updated.manual_add_contacts, prefs.manual_add_contacts);
    EXPECT_EQ(updated.autoadd_config, mask);
    EXPECT_EQ(updated.autoadd_max_hops, prefs.autoadd_max_hops);
  }
}

TEST(FileSnapshot, MissingGrantOrCorruptDataCannotApplyPreferences) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.manual_add_contacts = 1;
  lora::State state;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, false));
  auto original = fs.files.at(Path);
  write(fs, Path, "{comp:{man_add:0}}");
  EXPECT_FALSE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Fault);
  EXPECT_EQ(loaded.manual_add_contacts, 0);
  fs.files["/prefs.json.bak"] = original;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Unknown);
  EXPECT_EQ(loaded.manual_add_contacts, 1);
}

TEST(FileSnapshot, RevocationSurvivesRestartWithoutRepeatedWrites) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  const auto profile = LoRaProfile::from(prefs);
  lora::State state;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  ASSERT_EQ(state, lora::State::On);

  auto saveOff = [&]() { return lora::saveConfig(&fs, "companion", prefs, false); };
  EXPECT_EQ(lora::revoke(&fs, Path, "companion", profile, saveOff), lora::Revocation::Saved);
  EXPECT_FALSE(lora::revoked(&fs, Path));
  const unsigned writes = fs.writeOpens;
  EXPECT_EQ(lora::revoke(&fs, Path, "companion", profile, saveOff), lora::Revocation::Saved);
  EXPECT_EQ(fs.writeOpens, writes);
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);

  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  ASSERT_TRUE(lora::clearRevocation(&fs, Path));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::On);
  fs.files.clear();
  EXPECT_FALSE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Unknown);
}

TEST(FileSnapshot, FailedSettingsSaveCanPersistRevocationWithoutRestoringOldGrant) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  const auto profile = LoRaProfile::from(prefs);
  lora::State state;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  const auto oldGrant = fs.files.at(Path);
  fs.limit_write_to = "/prefs.json.tmp";
  fs.write_limit = 10;
  auto saveOff = [&]() { return lora::saveConfig(&fs, "companion", prefs, false); };
  EXPECT_EQ(lora::revoke(&fs, Path, "companion", profile, saveOff), lora::Revocation::Fallback);
  EXPECT_TRUE(lora::validRevocation(&fs, Path));
  const unsigned writes = fs.writeOpens;
  EXPECT_EQ(lora::revoke(&fs, Path, "companion", profile, saveOff), lora::Revocation::Saved);
  EXPECT_EQ(fs.writeOpens, writes);
  EXPECT_EQ(fs.files.at(Path), oldGrant);
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
  fs.files[lora::RevokedBackup] = fs.files.at(lora::RevokedPath);
  fs.files.erase(lora::RevokedPath);
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
  fs.files[lora::RevokedPath] = fs.files.at(lora::RevokedBackup);
  fs.files.erase(lora::RevokedBackup);
  fs.files["/prefs.json.bak"] = oldGrant;
  fs.files[Path][2] ^= 1;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_NE(state, lora::State::On);
  fs.files[Path] = oldGrant;
  fs.unreadable = lora::RevokedPath;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
}

TEST(FileSnapshot, LocalOffCommandReportsFallbackStorageFailure) {
  /// Synthetic driver used by the file snapshot test.
  struct Driver {
    bool allowed = true;
    /// Return the configured radio transmit permission.
    bool txAllowed() const { return allowed; }
    /// Report whether the fixture radio profile is ready.
    bool ready(const LoRaProfile&) const { return true; }
    /// Record immediate TX revocation in the fixture driver.
    void disableTx() { allowed = false; }
    /// Apply an explicit TX grant to the fixture driver.
    bool authorize(const LoRaProfile&) { allowed = true; return true; }
    /// Format synthetic receiver health for command replies.
    void formatReceiverHealth(char* reply, size_t) const { strcpy(reply, "> rx:0"); }
  } driver;
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  const auto profile = LoRaProfile::from(prefs);
  lora::State state;
  char reply[80];
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  fs.limit_write_to = "/prefs.json.tmp";
  fs.write_limit = 10;
  ASSERT_TRUE(lora::command(driver, &fs, Path, "companion", profile, "lora tx off", reply, true,
                            [&](bool enable) { return lora::saveConfig(&fs, "companion", prefs, enable); }));
  EXPECT_FALSE(driver.allowed);
  EXPECT_STREQ(reply, "TX off persisted (settings save failed)");
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
}

TEST(FileSnapshot, CompleteWriteFailureLeavesTxOffLocallyButOldGrantMayReturn) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  const auto profile = LoRaProfile::from(prefs);
  lora::State state;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  fs.allow_rename = false;
  EXPECT_EQ(lora::revoke(&fs, Path, "companion", profile,
      [&]() { return lora::saveConfig(&fs, "companion", prefs, false); }), lora::Revocation::Failed);
  EXPECT_FALSE(lora::revoked(&fs, Path));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::On);
}

/// Verify a new grant cannot unmask another settings file's revoked grant.
TEST(FileSnapshot, ScopedRevocationSurvivesAnotherRoleGrant) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  const auto profile = LoRaProfile::from(prefs);
  lora::State state;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  fs.limit_write_to = "/prefs.json.tmp";
  fs.write_limit = 10;
  ASSERT_EQ(lora::revoke(&fs, Path, "companion", profile,
      [&]() { return lora::saveConfig(&fs, "companion", prefs, false); }), lora::Revocation::Fallback);
  fs.limit_write_to.clear();
  ASSERT_TRUE(lora::save(&fs, "/kiss_radio", "kiss", profile, true,
      [](Stream& out) { return out.write(uint8_t(1)) == 1; }));
  ASSERT_TRUE(lora::clearRevocation(&fs, "/kiss_radio"));
  EXPECT_FALSE(lora::revoked(&fs, "/kiss_radio"));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  ASSERT_TRUE(lora::clearRevocation(&fs, Path));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::On);
}

/// Verify a saved Off setting also revokes old grants in every other role.
TEST(FileSnapshot, SavedOffRevokesAnotherRolesOldGrant) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  const auto profile = LoRaProfile::from(prefs);
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  ASSERT_TRUE(lora::save(&fs, "/kiss_radio", "kiss", profile, true,
      [](Stream& out) { return out.write(uint8_t(1)) == 1; }));
  ASSERT_EQ(lora::revoke(&fs, Path, "companion", profile,
      [&]() { return lora::saveConfig(&fs, "companion", prefs, false); }), lora::Revocation::Saved);
  EXPECT_TRUE(lora::revoked(&fs, "/kiss_radio"));
  EXPECT_TRUE(lora::revoked(&fs, "/node_prefs"));
  lora::State state;
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);

  ASSERT_TRUE(lora::save(&fs, "/kiss_radio", "kiss", profile, true,
      [](Stream& out) { return out.write(uint8_t(1)) == 1; }));
  ASSERT_TRUE(lora::clearRevocation(&fs, "/kiss_radio"));
  EXPECT_FALSE(lora::revoked(&fs, "/kiss_radio"));
  EXPECT_TRUE(lora::revoked(&fs, Path));
  EXPECT_FALSE(lora::revoked(&fs, "/node_prefs"));
}

/// Verify confirmation preserves a global fallback veto for other firmware roles.
TEST(FileSnapshot, GlobalFallbackStillVetoesOtherRolesAfterConfirmation) {
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  lora::State state;
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  const auto marker = std::vector<uint8_t>{'o', 'f', 'f', '\n'};
  fs.files[lora::RevokedBackup] = marker;
  ASSERT_TRUE(lora::save(&fs, "/kiss_radio", "kiss", LoRaProfile::from(prefs), true,
      [](Stream& out) { return out.write(uint8_t(1)) == 1; }));
  fs.limit_write_to = "/tx_rev_p.tmp";
  fs.write_limit = 2;
  EXPECT_FALSE(lora::clearRevocation(&fs, "/kiss_radio"));
  EXPECT_TRUE(lora::revoked(&fs, "/kiss_radio"));
  EXPECT_TRUE(lora::revoked(&fs, Path));
  fs.limit_write_to.clear();
  ASSERT_TRUE(lora::clearRevocation(&fs, "/kiss_radio"));
  EXPECT_FALSE(lora::revoked(&fs, "/kiss_radio"));
  EXPECT_TRUE(lora::revoked(&fs, Path));
  EXPECT_FALSE(lora::revoked(&fs, "/node_prefs"));
  EXPECT_FALSE(fs.exists(lora::RevokedPath));
  EXPECT_FALSE(fs.exists(lora::RevokedBackup));
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
}

/// Require the exact verified identity on the permission record.
TEST(FileSnapshot, PermissionBindingRequiresTheVerifiedIdentity) {
  fs::FS fs;
  uint8_t key[PUB_KEY_SIZE] = {0x71, 0xa2};
  char encoded[lora::BindingSize + 1];
  ASSERT_TRUE(lora::binding(encoded, key));
  write(fs, Path, std::string("settings") + encoded + std::string(lora::TailSize, 'x'));
  File file = fs.open(Path);
  ASSERT_TRUE(lora::matchesBinding(file, key));
  EXPECT_FALSE(lora::matchesBinding(file, nullptr));
  key[1] ^= 0x80;
  EXPECT_FALSE(lora::matchesBinding(file, key));
}

TEST(FileSnapshot, LocalOffCommandDistinguishesPersistentAndTemporaryRevocation) {
  /// Synthetic driver used by the file snapshot test.
  struct Driver {
    bool allowed = true, pending = true;
    /// Return the configured radio transmit permission.
    bool txAllowed() const { return allowed; }
    /// Report whether the fixture radio profile is ready.
    bool ready(const LoRaProfile&) const { return true; }
    /// Record immediate TX revocation in the fixture driver.
    void disableTx() { allowed = pending = false; }
    /// Apply an explicit TX grant to the fixture driver.
    bool authorize(const LoRaProfile&) { allowed = true; return true; }
    /// Format synthetic receiver health for command replies.
    void formatReceiverHealth(char* reply, size_t) const { strcpy(reply, "> rx:0"); }
  } driver;
  fs::FS fs;
  NodePrefs prefs, loaded;
  prefs.freq = 800.125f;
  prefs.bw = 125;
  prefs.sf = 9;
  prefs.cr = 6;
  prefs.tx_power_dbm = 3;
  const auto profile = LoRaProfile::from(prefs);
  lora::State state;
  char reply[80];
  ASSERT_TRUE(lora::saveConfig(&fs, "companion", prefs, true));
  auto command = [&](const char* text) {
    return lora::command(driver, &fs, Path, "companion", profile, text, reply, true,
                         [&](bool enable) { return lora::saveConfig(&fs, "companion", prefs, enable); });
  };
  ASSERT_TRUE(command("get radio.health"));
  EXPECT_STREQ(reply, "> rx:0");
  fs.allow_rename = false;
  ASSERT_TRUE(command("lora tx off"));
  EXPECT_FALSE(driver.allowed);
  EXPECT_FALSE(driver.pending);
  EXPECT_STREQ(reply, "Error: TX off locally, save failed. Check after reboot");
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::On);

  fs.allow_rename = true;
  ASSERT_TRUE(command("lora tx off"));
  EXPECT_STREQ(reply, "OK - LoRa TX off");
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::Off);
  ASSERT_TRUE(command("lora tx confirm"));
  EXPECT_TRUE(driver.allowed);
  ASSERT_TRUE(lora::loadConfig(&fs, "companion", loaded, state));
  EXPECT_EQ(state, lora::State::On);
}

namespace {
/// Synthetic contacts used by the file snapshot test.
struct Contacts : DataStoreHost {
  std::vector<ContactInfo> list;
  ContactJournal* interrupt = nullptr;

  /// Insert a restored contact at its saved slot.
  bool onContactLoaded(const ContactInfo& c, uint16_t slot) override {
    if (slot > list.size()) return false;
    list.insert(list.begin() + slot, c);
    return true;
  }

  /// Remove a saved contact by full public key.
  void onContactRemoved(const uint8_t* key) override {
    for (auto it = list.begin(); it != list.end(); ++it) {
      if (!memcmp(it->id.pub_key, key, PUB_KEY_SIZE)) {
        list.erase(it);
        return;
      }
    }
  }

  /// Copy a saved contact by index and optionally inject an edit.
  bool getContactForSave(uint32_t i, ContactInfo& c) override {
    if (i >= list.size()) return false;
    c = list[i];
    if (interrupt) {
      list[i].sync_since++;
      interrupt->mark(list[i].id.pub_key);
      interrupt = nullptr;
    }
    return true;
  }

  /// Reject channel loading in this contact-only fixture.
  bool onChannelLoaded(uint8_t, const ChannelDetails&) override { return false; }
  /// Return no channel in this contact-only fixture.
  bool getChannelForSave(uint8_t, ChannelDetails&) override { return false; }

  /// Add a synthetic contact to the fixture.
  void add(uint8_t id) {
    ContactInfo c{};
    c.type = 1;
    memset(c.id.pub_key, 1, PUB_KEY_SIZE);
    c.id.pub_key[PUB_KEY_SIZE - 1] = id;
    list.push_back(c);
  }
};
}

TEST(ContactJournal, CoalescesFullKeysAndRestoresOrderAfterDeleteAndReAdd) {
  fs::FS fs;
  ContactJournal journal;
  Contacts host, restored;
  for (int id : {1, 2, 3}) host.add(id);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  const auto checkpoint = fs.files.at("/contacts3");

  for (int i = 0; i < 50; ++i) {
    host.list[0].sync_since++;
    journal.mark(host.list[0].id.pub_key);
  }
  journal.mark(host.list[1].id.pub_key);
  host.list.erase(host.list.begin() + 1);
  host.add(2);
  journal.mark(host.list.back().id.pub_key);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  EXPECT_EQ(fs.files.at("/contacts3"), checkpoint);

  journal.mark(host.list[0].id.pub_key);
  host.list.erase(host.list.begin());
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  ASSERT_TRUE(ContactJournal().load(&fs, &restored));
  ASSERT_EQ(restored.list.size(), 2U);
  EXPECT_EQ(restored.list[0].id.pub_key[PUB_KEY_SIZE - 1], 3);
  EXPECT_EQ(restored.list[1].id.pub_key[PUB_KEY_SIZE - 1], 2);
}

TEST(ContactJournal, RecoversCommittedPrefixAndRetriesAnInterruptedCheckpoint) {
  fs::FS fs;
  ContactJournal journal;
  Contacts host, recovered, restored;
  host.add(1);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  host.list[0].sync_since = 7;
  journal.mark(host.list[0].id.pub_key);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));

  fs.limit_write_to = "/contacts3.j1";
  fs.write_limit = 31;
  host.list[0].sync_since = 8;
  journal.mark(host.list[0].id.pub_key);
  ASSERT_FALSE(journal.save(&fs, &host, nullptr));
  ContactJournal restart;
  ASSERT_TRUE(restart.load(&fs, &recovered));
  ASSERT_EQ(recovered.list.size(), 1U);
  EXPECT_EQ(recovered.list[0].sync_since, 7U);

  recovered.list[0].sync_since = 9;
  restart.mark(recovered.list[0].id.pub_key);
  fs.fail_rename_to = "/contacts3";
  ASSERT_FALSE(restart.save(&fs, &recovered, nullptr));
  Contacts backup;
  ASSERT_TRUE(ContactJournal().load(&fs, &backup));
  ASSERT_EQ(backup.list.size(), 1U);
  EXPECT_EQ(backup.list[0].sync_since, 7U);
  fs.fail_rename_to.clear();
  ASSERT_TRUE(restart.save(&fs, &recovered, nullptr));
  ASSERT_TRUE(ContactJournal().load(&fs, &restored));
  ASSERT_EQ(restored.list.size(), 1U);
  EXPECT_EQ(restored.list[0].sync_since, 9U);
}

TEST(ContactJournal, ASecondInterruptedPromotionRetainsTheLatestCheckpoint) {
  fs::FS fs;
  ContactJournal journal;
  Contacts host, restored;
  host.add(1);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  const auto first = fs.files.at("/contacts3");
  host.list[0].sync_since = 11;
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  fs.files["/contacts3.bak"] = first;
  host.list[0].sync_since = 12;
  fs.fail_rename_to = "/contacts3";
  EXPECT_FALSE(journal.save(&fs, &host, nullptr));
  ASSERT_TRUE(ContactJournal().load(&fs, &restored));
  ASSERT_EQ(restored.list.size(), 1U);
  EXPECT_EQ(restored.list[0].sync_since, 11U);
}

/// An unreadable primary cannot authorize recovery from a stale generation.
TEST(ContactJournal, UnreadablePrimaryCannotDiscardVerifiedCursor) {
  fs::FS fs;
  ContactJournal journal;
  Contacts host;
  host.add(1);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  host.list[0].sync_since = 1;
  fs.fail_remove = "/contacts3.bak";
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  ASSERT_TRUE(fs.exists("/contacts3.bak"));
  host.list[0].sync_since = 2;
  journal.mark(host.list[0].id.pub_key);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));

  const auto committed = fs.files;
  const auto writes = fs.writeOpens;
  fs.unreadable = "/contacts3";
  ContactJournal refused;
  Contacts after;
  ASSERT_FALSE(refused.load(&fs, &after));
  EXPECT_TRUE(after.list.empty());
  EXPECT_FALSE(journal.save(&fs, &host, nullptr));
  fs.unreadable.clear();
  EXPECT_FALSE(refused.save(&fs, &host, nullptr));
  EXPECT_EQ(fs.writeOpens, writes);
  EXPECT_EQ(fs.files, committed);
  ASSERT_TRUE(refused.load(&fs, &after));
  ASSERT_EQ(after.list.size(), 1U);
  EXPECT_EQ(after.list[0].sync_since, 2U);

  fs.fail_remove.clear();
  fs.fail_rename_to = "/contacts3";
  ASSERT_FALSE(refused.save(&fs, &after, nullptr));
  Contacts rebooted;
  ASSERT_TRUE(ContactJournal().load(&fs, &rebooted));
  ASSERT_EQ(rebooted.list.size(), 1U);
  EXPECT_EQ(rebooted.list[0].sync_since, 2U);
  fs.fail_rename_to.clear();
  ASSERT_TRUE(refused.save(&fs, &after, nullptr));
  rebooted.list.clear();
  ASSERT_TRUE(ContactJournal().load(&fs, &rebooted));
  ASSERT_EQ(rebooted.list.size(), 1U);
  EXPECT_EQ(rebooted.list[0].sync_since, 2U);
}

TEST(ContactJournal, PreservesANewerEditDuringSave) {
  fs::FS fs;
  ContactJournal journal;
  Contacts host, restored;
  host.add(1);
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  host.list[0].sync_since = 41;
  journal.mark(host.list[0].id.pub_key);
  host.interrupt = &journal;
  EXPECT_FALSE(journal.save(&fs, &host, nullptr));
  ASSERT_TRUE(journal.save(&fs, &host, nullptr));
  ASSERT_TRUE(ContactJournal().load(&fs, &restored));
  ASSERT_EQ(restored.list.size(), 1U);
  EXPECT_EQ(restored.list[0].sync_since, 42U);
}

/// Run interrupted storage and TX grant recovery checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
