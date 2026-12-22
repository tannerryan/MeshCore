#include <gtest/gtest.h>
#include <cstring>

#include "Dispatcher.cpp"
#include "Mesh.cpp"
#include "helpers/BaseChatMesh.cpp"

namespace mesh {

Identity::Identity() {
  memset(pub_key, 0, sizeof(pub_key));
}

bool Identity::verify(const uint8_t*, const uint8_t*, int) const {
  ADD_FAILURE() << "Contact lookup must not verify a signature";
  return false;
}

LocalIdentity::LocalIdentity() : Identity() {
  memset(prv_key, 0, sizeof(prv_key));
}

void LocalIdentity::sign(uint8_t* sig, const uint8_t*, int) const {
  ADD_FAILURE() << "Contact lookup must not sign data";
  memset(sig, 0, SIGNATURE_SIZE);
}

void LocalIdentity::calcSharedSecret(uint8_t* secret, const uint8_t*) const {
  ADD_FAILURE() << "Contact lookup must not perform a key exchange";
  memset(secret, 0, PUB_KEY_SIZE);
}

}  // namespace mesh

namespace {

class DummyRadio : public mesh::Radio {
public:
  int recvRaw(uint8_t*, int) override { return 0; }
  uint32_t getEstAirtimeFor(int) override { return 10; }
  float packetScore(float, int) override { return 1.0f; }
  bool startSendRaw(const uint8_t*, int) override { return true; }
  bool isSendComplete() override { return true; }
  void onSendFinished() override {}
  bool isInRecvMode() const override { return true; }
};

class DummyMillisecondClock : public mesh::MillisecondClock {
public:
  unsigned long getMillis() override { return 1000; }
};

class DummyRNG : public mesh::RNG {
public:
  void random(uint8_t* dest, size_t len) override { memset(dest, 0x42, len); }
};

class DummyRTCClock : public mesh::RTCClock {
  uint32_t _now = 1700000000;
public:
  uint32_t getCurrentTime() override { return _now; }
  void setCurrentTime(uint32_t time) override { _now = time; }
};

class DummyPacketManager : public mesh::PacketManager {
public:
  mesh::Packet* allocNew() override { return nullptr; }
  void free(mesh::Packet*) override {}
  void queueOutbound(mesh::Packet*, uint8_t, uint32_t) override {}
  mesh::Packet* getNextOutbound(uint32_t) override { return nullptr; }
  int getOutboundCount(uint32_t) const override { return 0; }
  int getOutboundTotal() const override { return 0; }
  int getFreeCount() const override { return 16; }
  mesh::Packet* getOutboundByIdx(int) override { return nullptr; }
  mesh::Packet* removeOutboundByIdx(int) override { return nullptr; }
  void inhibitDelayedReplies() override {}
  void queueInbound(mesh::Packet*, uint32_t) override {}
  mesh::Packet* getNextInbound(uint32_t) override { return nullptr; }
};

class DummyMeshTables : public mesh::MeshTables {
public:
  bool wasSeen(const mesh::Packet*) override { return false; }
  void markSeen(const mesh::Packet*) override {}
  void clear(const mesh::Packet*) override {}
};

class TestChatMesh : public BaseChatMesh {
public:
  TestChatMesh(mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng,
               mesh::RTCClock& rtc, mesh::PacketManager& mgr, mesh::MeshTables& tables)
      : BaseChatMesh(radio, ms, rng, rtc, mgr, tables) {}

  void onDiscoveredContact(ContactInfo&, bool, uint8_t, const uint8_t*) override {}
  ContactInfo* processAck(const uint8_t*) override { return nullptr; }
  void onContactPathUpdated(const ContactInfo&) override {}
  void onMessageRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*) override {}
  void onCommandDataRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*) override {}
  void onCLICommandRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*, char*) override {}
  void onSignedMessageRecv(const ContactInfo&, mesh::Packet*, uint32_t, const uint8_t*, const char*) override {}
  void onChannelMessageRecv(const mesh::GroupChannel&, mesh::Packet*, uint32_t, const char*) override {}
  uint8_t onContactRequest(const ContactInfo&, uint32_t, const uint8_t*, uint8_t, uint8_t*) override { return 0; }
  void onContactResponse(const ContactInfo&, const uint8_t*, uint8_t) override {}
  uint32_t calcFloodTimeoutMillisFor(uint32_t) const override { return 1000; }
  uint32_t calcDirectTimeoutMillisFor(uint32_t, uint8_t) const override { return 1000; }
  void onSendTimeout() override {}

  int heard = 0, advanced = 0;
  void onContactHeard(const ContactInfo&, bool syncChanged) override {
    ++heard;
    if (syncChanged) ++advanced;
  }
  using BaseChatMesh::onPeerDataRecv;
  using BaseChatMesh::resetContacts;
  using BaseChatMesh::searchPeersByHash;
};

struct MeshFixture {
  DummyRadio radio;
  DummyMillisecondClock ms;
  DummyRNG rng;
  DummyRTCClock rtc;
  DummyPacketManager mgr;
  DummyMeshTables tables;
  TestChatMesh chat{radio, ms, rng, rtc, mgr, tables};
};

}  // namespace

TEST(ContactSync, OnlyNewRoomPostsAdvanceTheCursor) {
  MeshFixture fx;
  ContactInfo room{};
  room.type = ADV_TYPE_ROOM;
  room.id.pub_key[0] = 7;
  ASSERT_TRUE(fx.chat.addContact(room));
  ASSERT_EQ(1, fx.chat.searchPeersByHash(room.id.pub_key));
  mesh::Packet packet{};
  packet.header = ROUTE_TYPE_DIRECT;
  uint8_t data[12] = {12, 0, 0, 0, TXT_TYPE_SIGNED_PLAIN << 2, 1, 2, 3, 4, 'a'};
  for (int i = 0; i < 3; ++i) {
    fx.rtc.setCurrentTime(100 + i);
    if (i == 2) {
      data[4] = TXT_TYPE_PLAIN << 2;
      memset(data + 5, 'b', 5);
    }
    fx.chat.onPeerDataRecv(&packet, PAYLOAD_TYPE_TXT_MSG, 0, nullptr, data, 10);
    auto saved = fx.chat.lookupContactByPubKey(room.id.pub_key, PUB_KEY_SIZE);
    ASSERT_NE(nullptr, saved);
    EXPECT_EQ(12U, saved->sync_since);
    EXPECT_EQ(100U + i, saved->lastmod);
    EXPECT_EQ(1, fx.chat.advanced);
    EXPECT_EQ(i + 1, fx.chat.heard);
  }
}

TEST(EmptyContactSlots, UnconfiguredSlotsDoNotMatchLookups) {
  MeshFixture fx;
  const uint8_t unconfigured_key[PUB_KEY_SIZE] = {};
  EXPECT_EQ(0, fx.chat.searchPeersByHash(unconfigured_key));
  EXPECT_EQ(nullptr, fx.chat.lookupContactByPubKey(unconfigured_key, PUB_KEY_SIZE));
  EXPECT_EQ(nullptr, fx.chat.searchContactsByPrefix(""));
}

TEST(EmptyContactSlots, SearchPeersByHashSkipsEmptyAnonSlotsAndFindsRealZeroPrefixPeer) {
  MeshFixture fx;
  const uint8_t zero_hash = 0x00;

  // Freshly reset contacts has MAX_ANON_CONTACTS (8) zeroed transient slots.
  EXPECT_EQ(0, fx.chat.searchPeersByHash(&zero_hash));

  // Add a legitimate permanent contact whose public key starts with 0x00.
  ContactInfo peer{};
  peer.type = ADV_TYPE_CHAT;
  peer.lastmod = 1700000100;
  strcpy(peer.name, "Alice");
  peer.id.pub_key[0] = 0x00;
  for (int i = 1; i < PUB_KEY_SIZE; i++) {
    peer.id.pub_key[i] = static_cast<uint8_t>(i);
  }
  ASSERT_TRUE(fx.chat.addContact(peer));

  // Only the populated contact at index MAX_ANON_CONTACTS should match.
  EXPECT_EQ(1, fx.chat.searchPeersByHash(&zero_hash));

  // Lookup by pubkey and name prefix must also skip the empty transient slots.
  uint8_t zero_prefix[6] = { 0 };
  EXPECT_EQ(nullptr, fx.chat.lookupContactByPubKey(zero_prefix, sizeof(zero_prefix)));

  ContactInfo* found = fx.chat.lookupContactByPubKey(peer.id.pub_key, 6);
  ASSERT_NE(nullptr, found);
  EXPECT_STREQ("Alice", found->name);

  ContactInfo* by_name = fx.chat.searchContactsByPrefix("");
  ASSERT_NE(nullptr, by_name);
  EXPECT_STREQ("Alice", by_name->name);
}

TEST(EmptyContactSlots, PopulatedTransientAnonSlotStillMatchesEvenWhenLastmodIsZero) {
  MeshFixture fx;
  const uint8_t zero_hash = 0x00;

  ContactInfo anon{};
  anon.type = ADV_TYPE_NONE;
  anon.lastmod = 0;  // e.g. RTC not yet initialised on nRF52
  anon.id.pub_key[0] = 0x00;
  anon.id.pub_key[1] = 0x7F;
  ASSERT_TRUE(fx.chat.addContact(anon));

  EXPECT_FALSE(anon.isEmptySlot());
  EXPECT_EQ(1, fx.chat.searchPeersByHash(&zero_hash));
  EXPECT_NE(nullptr, fx.chat.lookupContactByPubKey(anon.id.pub_key, PUB_KEY_SIZE));
}

TEST(EmptyContactSlots, ResetRemovesPopulatedTransientAndPermanentContacts) {
  MeshFixture fx;
  ContactInfo transient{};
  transient.type = ADV_TYPE_NONE;
  transient.id.pub_key[1] = 41;
  ASSERT_TRUE(fx.chat.addContact(transient));

  ContactInfo permanent{};
  permanent.type = ADV_TYPE_CHAT;
  permanent.id.pub_key[1] = 64;
  strcpy(permanent.name, "Alice");
  ASSERT_TRUE(fx.chat.addContact(permanent));
  ASSERT_EQ(2, fx.chat.searchPeersByHash(permanent.id.pub_key));

  fx.chat.resetContacts();
  EXPECT_EQ(0, fx.chat.searchPeersByHash(permanent.id.pub_key));
  EXPECT_EQ(nullptr, fx.chat.lookupContactByPubKey(transient.id.pub_key, PUB_KEY_SIZE));
  EXPECT_EQ(nullptr, fx.chat.lookupContactByPubKey(permanent.id.pub_key, PUB_KEY_SIZE));
  EXPECT_EQ(nullptr, fx.chat.searchContactsByPrefix("Ali"));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

TEST(EmptyContactSlots, DeletionPreservesNextUnsentContact) {
  MeshFixture fx;
  for (uint8_t id = 1; id <= 5; ++id) {
    ContactInfo peer{};
    peer.type = ADV_TYPE_CHAT;
    peer.id.pub_key[0] = id;
    peer.lastmod = id;
    ASSERT_TRUE(fx.chat.addContact(peer));
  }
  auto iter = fx.chat.startContactsIterator();
  ContactInfo peer;
  ASSERT_TRUE(iter.hasNext(&fx.chat, peer));
  ASSERT_EQ(peer.id.pub_key[0], 1);
  ASSERT_TRUE(fx.chat.removeContact(peer, &iter));
  for (uint8_t id : {5, 2}) {
    auto* remove = fx.chat.lookupContactByPubKey(&id, 1);
    ASSERT_NE(remove, nullptr);
    ASSERT_TRUE(fx.chat.removeContact(*remove, &iter));
  }
  for (uint8_t id : {3, 4}) {
    ASSERT_TRUE(iter.hasNext(&fx.chat, peer));
    ASSERT_EQ(peer.id.pub_key[0], id);
  }
  EXPECT_FALSE(iter.hasNext(&fx.chat, peer));
}
