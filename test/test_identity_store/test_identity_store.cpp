#include <gtest/gtest.h>

#define ESP32
#include "../../src/helpers/IdentityStore.cpp"
#undef ESP32

// Only identity serialization is required to exercise filesystem faults here.
/// Initialize a synthetic public identity.
mesh::Identity::Identity() : pub_key{} {}
/// Initialize a synthetic key pair.
mesh::LocalIdentity::LocalIdentity() : prv_key{} {}
/// Validate the synthetic identity pair in this fixture.
bool mesh::LocalIdentity::validKeyPair() const { return pub_key[0] != 0 && pub_key[0] != 0xff; }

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

/// Verify identity store preserves primary when staged write is short.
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

/// Verify identity store preserves primary when backup write is short.
TEST(IdentityStore, PreservesPrimaryWhenBackupWriteIsShort) {
  fs::FS fs;
  IdentityStore storage(fs, "");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  fs.limit_write_to = "/_main.id.bak";
  fs.write_limit = PUB_KEY_SIZE - 1;
  EXPECT_FALSE(storage.save("_main", replacement));

  mesh::LocalIdentity loaded;
  EXPECT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matches(loaded));
}

/// Verify identity store recovers backup when promotion fails.
TEST(IdentityStore, RecoversBackupWhenPromotionFails) {
  fs::FS fs;
  IdentityStore storage(fs, "/identity");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  fs.allow_rename = false;
  EXPECT_FALSE(storage.save("_main", replacement));
  EXPECT_FALSE(fs.exists("/identity/_main.id"));

  mesh::LocalIdentity loaded;
  EXPECT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matches(loaded));

  fs.allow_rename = true;
  EXPECT_TRUE(storage.save("_main", replacement));
  EXPECT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(replacement.matches(loaded));
  EXPECT_FALSE(fs.exists("/identity/_main.id.bak"));
}

/// Verify identity store preserves primary when private key readback differs.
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

/// Verify identity store preserves primary when backup readback differs.
TEST(IdentityStore, PreservesPrimaryWhenBackupReadbackDiffers) {
  fs::FS fs;
  IdentityStore storage(fs, "");
  mesh::LocalIdentity original;
  mesh::LocalIdentity replacement;
  original.pub_key[0] = 42;
  replacement.pub_key[0] = 57;
  ASSERT_TRUE(storage.save("_main", original));

  fs.corrupt_read_from = "/_main.id.bak";
  fs.corrupt_offset = PUB_KEY_SIZE + PRV_KEY_SIZE - 1;
  EXPECT_FALSE(storage.save("_main", replacement));

  mesh::LocalIdentity loaded;
  ASSERT_TRUE(storage.load("_main", loaded));
  EXPECT_TRUE(original.matchesKeyPair(loaded));
}

/// Verify identity store boot creates only on empty storage and reuses the saved identity.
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

/// Verify identity store failed first save cannot start with a temporary identity.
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

/// Run this host test suite and return its result.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
