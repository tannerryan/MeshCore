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
