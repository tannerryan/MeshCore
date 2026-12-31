#include <gtest/gtest.h>
#include <cstring>

#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include "Dispatcher.cpp"
#include "Mesh.cpp"
#include "helpers/BaseChatMesh.cpp"

namespace mesh {

/// Initialize a synthetic public identity.
Identity::Identity() {
  memset(pub_key, 0, sizeof(pub_key));
}

/// Fail the test if contact lookup attempts signature verification.
bool Identity::verify(const uint8_t*, const uint8_t*, int) const {
  ADD_FAILURE() << "Contact lookup must not verify a signature";
  return false;
}

/// Initialize a synthetic key pair.
LocalIdentity::LocalIdentity() : Identity() {
  memset(prv_key, 0, sizeof(prv_key));
}

/// Fail the test if contact lookup attempts signing.
void LocalIdentity::sign(uint8_t* sig, const uint8_t*, int) const {
  ADD_FAILURE() << "Contact lookup must not sign data";
  memset(sig, 0, SIGNATURE_SIZE);
}

/// Fail the test if contact lookup attempts key exchange.
void LocalIdentity::calcSharedSecret(uint8_t* secret, const uint8_t*) const {
  ADD_FAILURE() << "Contact lookup must not perform a key exchange";
  memset(secret, 0, PUB_KEY_SIZE);
}

}  // namespace mesh

namespace {

/// Inert radio double for contact lookup tests.
class DummyRadio : public mesh::Radio {
public:
  using mesh::Radio::setTxAllowed;
  /// Report no inbound frame in this contact lookup fixture.
  int recvRaw(uint8_t*, int) override { return 0; }
  /// Return estimated airtime for the requested length.
  uint32_t getEstAirtimeFor(int) override { return 10; }
  /// Compute the fixture packet score.
  float packetScore(float, int) override { return 1.0f; }
  /// Accept sends without radio output in this inert fixture.
  bool startSendRaw(const uint8_t*, int) override { return true; }
  /// Report whether the simulated send completed.
  bool isSendComplete() override { return true; }
  /// Ignore send completion in this inert fixture.
  void onSendFinished() override {}
  /// Return the configured radio receive mode.
  bool isInRecvMode() const override { return true; }
};

/// Fixed millisecond clock for contact lookup tests.
class DummyMillisecondClock : public mesh::MillisecondClock {
public:
  /// Return the fixture monotonic clock in milliseconds.
  unsigned long getMillis() override { return 1000; }
};

/// Fixed-byte random source for contact lookup tests.
class DummyRNG : public mesh::RNG {
public:
  /// Fill the test buffer with deterministic random bytes.
  void random(uint8_t* dest, size_t len) override { memset(dest, 0x42, len); }
};

/// Mutable mesh clock for contact sync tests.
class DummyRTCClock : public mesh::RTCClock {
  uint32_t _now = 1700000000;
public:
  /// Return the synthetic mesh clock in seconds.
  uint32_t getCurrentTime() override { return _now; }
  /// Set the synthetic mesh clock in seconds.
  void setCurrentTime(uint32_t time) override { _now = time; }
};

/// Chat mesh double that counts heard contacts and sync advances.
class TestChatMesh : public BaseChatMesh {
public:
  /// Bind the test radio and clocks to the production packet pool and duplicate table.
  TestChatMesh(mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng,
               mesh::RTCClock& rtc, mesh::PacketManager& mgr, mesh::MeshTables& tables)
      : BaseChatMesh(radio, ms, rng, rtc, mgr, tables) {}

  /// Ignore discovery events in this contact lookup fixture.
  void onDiscoveredContact(ContactInfo&, bool, uint8_t, const uint8_t*) override {}
  PendingAck pending{};
  ContactInfo* repaired = nullptr;
  /// Match the pending ACK against the current contact table.
  bool processAck(const uint8_t* data, ContactInfo*& peer) override {
    return consumeAck(pending, data, peer);
  }
  /// Record which peer would receive the route repair.
  void handleReturnPathRetry(const ContactInfo& contact, const uint8_t*, uint8_t) override {
    repaired = lookupContactByPubKey(contact.id.pub_key, PUB_KEY_SIZE);
  }
  int paths = 0, edits = 0;
  /// Count all returned paths and those that require a save.
  void onContactPathUpdated(const ContactInfo&, bool changed) override {
    ++paths;
    if (changed) ++edits;
  }
  using BaseChatMesh::onContactPathRecv;
  uint8_t extras = 0;
  /// Select the number of optional ACKs.
  uint8_t getExtraAckTransmitCount() const override { return extras; }
  bool acceptMessages = true;
  /// Simulate a companion accepting or rejecting a direct message.
  bool onMessageRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*) override { return acceptMessages; }
  /// Ignore command data in this contact lookup fixture.
  void onCommandDataRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*) override {}
  /// Ignore remote CLI commands in this contact lookup fixture.
  void onCLICommandRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*, char*) override {}
  /// Apply the same queue limit to signed room posts.
  bool onSignedMessageRecv(const ContactInfo&, mesh::Packet*, uint32_t, const uint8_t*, const char*) override {
    return acceptMessages;
  }
  /// Ignore channel messages in this contact lookup fixture.
  void onChannelMessageRecv(const mesh::GroupChannel&, mesh::Packet*, uint32_t, const char*) override {}
  /// Return no reply for contact requests in this fixture.
  uint8_t onContactRequest(const ContactInfo&, uint32_t, const uint8_t*, uint8_t, uint8_t*) override { return 0; }
  /// Ignore contact responses in this fixture.
  void onContactResponse(const ContactInfo&, const uint8_t*, uint8_t) override {}
  uint32_t floodTimeout = 1000;
  uint32_t directTimeout = 1000;
  /// Return the fixed fixture flood timeout in milliseconds.
  uint32_t calcFloodTimeoutMillisFor(uint32_t) const override { return floodTimeout; }
  /// Return the fixed fixture direct timeout in milliseconds.
  uint32_t calcDirectTimeoutMillisFor(uint32_t, uint8_t) const override { return directTimeout; }
  /// Ignore send timeouts in this contact lookup fixture.
  void onSendTimeout() override {}

  int heard = 0, advanced = 0;
  /// Count heard contacts and sync advances in this fixture.
  void onContactHeard(const ContactInfo&, bool syncChanged) override {
    ++heard;
    if (syncChanged) ++advanced;
  }
  using BaseChatMesh::onAckRecv;
  using BaseChatMesh::prepareSavedContact;
  using BaseChatMesh::onPeerDataRecv;
  using BaseChatMesh::bootstrapRTCfromContacts;
  using BaseChatMesh::resetContacts;
  using BaseChatMesh::searchPeersByHash;
};

/// Exercise contact handling with the production packet pool and duplicate table.
struct MeshFixture {
  DummyRadio radio;
  DummyMillisecondClock ms;
  DummyRNG rng;
  DummyRTCClock rtc;
  StaticPoolPacketManager mgr{4};
  SimpleMeshTables tables;
  TestChatMesh chat{radio, ms, rng, rtc, mgr, tables};
};

}  // namespace

/// A repeater may reply by flood even when the login request follows a direct path.
TEST(ContactSync, RepeaterLoginAllowsTimeForAFloodReply) {
  struct LoginCase {
    uint8_t type;
    uint8_t path;
    uint32_t directTimeout;
    uint32_t expectedTimeout;
  };
  const LoginCase cases[] = {
    {ADV_TYPE_REPEATER, 0, 2000, 4500},
    {ADV_TYPE_REPEATER, 0, 5000, 5000},
    {ADV_TYPE_REPEATER, OUT_PATH_UNKNOWN, 5000, 4500},
    {ADV_TYPE_ROOM, 0, 2000, 2000},
  };
  for (const auto& login : cases) {
    MeshFixture fx;
    fx.chat.begin();
    fx.radio.setTxAllowed(true);
    fx.chat.directTimeout = login.directTimeout;
    fx.chat.floodTimeout = 4500;

    ContactInfo contact{};
    contact.id.pub_key[0] = 7;
    contact.type = login.type;
    contact.out_path_len = login.path;
    contact.shared_secret_valid = true;

    uint32_t timeout = 0;
    const bool flood = login.path == OUT_PATH_UNKNOWN;
    ASSERT_EQ(fx.chat.sendLogin(contact, "test", timeout), flood ? MSG_SEND_SENT_FLOOD : MSG_SEND_SENT_DIRECT);
    EXPECT_EQ(timeout, login.expectedTimeout);
    ASSERT_EQ(fx.mgr.getOutboundTotal(), 1);
    EXPECT_EQ(fx.mgr.getOutboundByIdx(0)->isRouteFlood(), flood);
  }
}

/// Apply contact timestamps as an advance-only clock floor and reject an overflowing value.
TEST(ContactSync, ClockRecoveryOnlyAdvances) {
  MeshFixture fx;
  ContactInfo contact{};
  contact.id.pub_key[0] = 1;
  contact.type = ADV_TYPE_CHAT;
  contact.lastmod = 1699990000;
  ASSERT_TRUE(fx.chat.addContact(contact));
  fx.chat.bootstrapRTCfromContacts();
  EXPECT_EQ(1700000000U, fx.rtc.getCurrentTime());
  auto* stored = fx.chat.lookupContactByPubKey(contact.id.pub_key, PUB_KEY_SIZE);
  ASSERT_NE(nullptr, stored);
  stored->lastmod = 1700000010;
  fx.chat.bootstrapRTCfromContacts();
  EXPECT_EQ(1700000011U, fx.rtc.getCurrentTime());
  stored->lastmod = UINT32_MAX;
  fx.chat.bootstrapRTCfromContacts();
  EXPECT_EQ(1700000011U, fx.rtc.getCurrentTime());
}

/// A repeated route can still carry an ACK and request a reciprocal reply.
TEST(ContactSync, RepeatedPathOnlyNotifies) {
  MeshFixture fx;
  fx.chat.begin();
  ContactInfo peer{};
  uint8_t path[] = {7, 9};
  uint8_t ack[4] = {};
  auto receive = [&](uint8_t len) {
    return fx.chat.onContactPathRecv(peer, nullptr, 0, path, len, PAYLOAD_TYPE_ACK, ack, sizeof(ack));
  };
  ASSERT_TRUE(receive(0x41));
  fx.chat.pending = {1, 0, {}, true};
  fx.rtc.setCurrentTime(peer.lastmod + 1);
  EXPECT_TRUE(receive(0x41));
  EXPECT_FALSE(fx.chat.pending.occupied);
  EXPECT_NE(peer.lastmod, fx.rtc.getCurrentTime());
  ++path[1];
  EXPECT_TRUE(receive(0x41));
  EXPECT_TRUE(receive(2));
  EXPECT_EQ(fx.chat.paths, 4);
  EXPECT_EQ(fx.chat.edits, 3);
}

/// Extended attempts must fit the receiver's padding rules.
TEST(ContactSync, PlainTextAttemptRange) {
  MeshFixture fx;
  fx.chat.begin();
  fx.radio.setTxAllowed(true);
  ContactInfo peer{};
  peer.shared_secret_valid = true;
  uint32_t ack, timeout;
  for (int attempt : {3, 4, 254, 255}) {
    const int result = fx.chat.sendMessage(peer, 1, attempt, "hello", ack, timeout);
    EXPECT_EQ(result == MSG_SEND_FAILED, attempt == 255);
  }
  EXPECT_EQ(fx.mgr.getOutboundTotal(), 3);
}

/// A full inbox must leave the same packet eligible for a later delivery.
TEST(ContactSync, RejectedMessagesCanBeRetriedWithoutAnEarlyAck) {
  for (bool signedPost : {false, true}) {
    MeshFixture fx;
    fx.chat.begin();
    fx.radio.setTxAllowed(true);
    ContactInfo peer{};
    peer.type = signedPost ? ADV_TYPE_ROOM : ADV_TYPE_CHAT;
    peer.id.pub_key[0] = 7;
    ASSERT_TRUE(fx.chat.addContact(peer));
    ASSERT_EQ(1, fx.chat.searchPeersByHash(peer.id.pub_key));
    auto* stored = fx.chat.lookupContactByPubKey(peer.id.pub_key, PUB_KEY_SIZE);
    ASSERT_NE(stored, nullptr);

    mesh::Packet packet;
    packet.header = (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | (signedPost ? ROUTE_TYPE_FLOOD : ROUTE_TYPE_DIRECT);
    uint8_t data[11] = {12, 0, 0, 0, 0, 'a', 'b', 'c', 'd', 'e'};
    if (signedPost) data[4] = TXT_TYPE_SIGNED_PLAIN << 2;
    uint8_t secret[PUB_KEY_SIZE] = {};
    fx.chat.acceptMessages = false;
    ASSERT_FALSE(fx.tables.checkAndMark(&packet));
    fx.chat.onPeerDataRecv(&packet, PAYLOAD_TYPE_TXT_MSG, 0, secret, data, 10);
    EXPECT_EQ(fx.mgr.getOutboundTotal(), 0);
    EXPECT_EQ(stored->sync_since, 0U);

    fx.chat.acceptMessages = true;
    if (!signedPost) {
      fx.chat.extras = 1;
      while (fx.mgr.getFreeCount() > 1) ASSERT_NE(fx.mgr.allocNew(), nullptr);
    }
    ASSERT_FALSE(fx.tables.checkAndMark(&packet));
    fx.chat.onPeerDataRecv(&packet, PAYLOAD_TYPE_TXT_MSG, 0, secret, data, 10);
    EXPECT_TRUE(fx.tables.wasSeen(&packet));
    ASSERT_EQ(fx.mgr.getOutboundTotal(), 1);
    EXPECT_EQ(fx.mgr.getOutboundByIdx(0)->getPayloadType(), signedPost ? PAYLOAD_TYPE_PATH : PAYLOAD_TYPE_ACK);
    EXPECT_EQ(stored->sync_since, signedPost ? 12U : 0U);
  }
}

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
  uint8_t unconfigured_key[PUB_KEY_SIZE] = {};
  EXPECT_TRUE(ContactInfo::isEmptyKey(unconfigured_key));
  EXPECT_EQ(0, fx.chat.searchPeersByHash(unconfigured_key));
  EXPECT_EQ(nullptr, fx.chat.lookupContactByPubKey(unconfigured_key, PUB_KEY_SIZE));
  EXPECT_EQ(nullptr, fx.chat.searchContactsByPrefix(""));
  unconfigured_key[PUB_KEY_SIZE - 1] = 1;
  EXPECT_FALSE(ContactInfo::isEmptyKey(unconfigured_key));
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

/// Match the longest stored name without reading past its terminating byte.
TEST(EmptyContactSlots, ContactPrefixRejectsOverlongInput) {
  MeshFixture fx;
  ContactInfo peer{};
  peer.type = ADV_TYPE_CHAT;
  peer.id.pub_key[0] = 42;
  memset(peer.name, 'N', sizeof(peer.name) - 1);
  peer.name[sizeof(peer.name) - 1] = 0;
  ASSERT_TRUE(fx.chat.addContact(peer));

  char prefix[sizeof(peer.name) + 1];
  memset(prefix, 'N', sizeof(prefix) - 1);
  prefix[sizeof(peer.name) - 1] = 0;
  ASSERT_NE(nullptr, fx.chat.searchContactsByPrefix(prefix));
  prefix[sizeof(peer.name) - 1] = 'N';
  prefix[sizeof(peer.name)] = 0;
  EXPECT_EQ(nullptr, fx.chat.searchContactsByPrefix(prefix));
}

/// Run empty-slot lookup and contact state checks.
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

/// Preserve saved contact capacity when deleting or promoting a temporary contact.
TEST(ContactSync, TemporaryDeletionAndPromotionPreserveSavedCapacity) {
  MeshFixture fx;
  ContactInfo temp{};
  temp.id.pub_key[0] = 1;
  temp.gps_lat = 17;
  ASSERT_TRUE(fx.chat.addContact(temp));
  ContactInfo peer{};
  peer.type = ADV_TYPE_CHAT;
  for (int i = 0; i < MAX_CONTACTS; ++i) {
    peer.id.pub_key[0] = 2;
    memcpy(peer.id.pub_key + 1, &i, sizeof(i));
    ASSERT_TRUE(fx.chat.addContact(peer));
  }
  auto* existing = fx.chat.lookupContactByPubKey(temp.id.pub_key, PUB_KEY_SIZE);
  ASSERT_NE(nullptr, existing);
  ASSERT_EQ(nullptr, fx.chat.prepareSavedContact(existing));
  ASSERT_TRUE(existing->id.matches(temp.id));
  auto iter = fx.chat.startContactsIterator();
  ASSERT_TRUE(fx.chat.removeContact(temp, &iter));
  EXPECT_EQ(MAX_CONTACTS, fx.chat.getNumContacts());
  ASSERT_TRUE(iter.hasNext(&fx.chat, peer));
  EXPECT_EQ(2, peer.id.pub_key[0]);
  ASSERT_TRUE(fx.chat.removeContact(peer, &iter));
  ASSERT_TRUE(fx.chat.addContact(temp));
  existing = fx.chat.lookupContactByPubKey(temp.id.pub_key, PUB_KEY_SIZE);
  ASSERT_NE(nullptr, existing);
  auto* saved = fx.chat.prepareSavedContact(existing);
  ASSERT_NE(nullptr, saved);
  EXPECT_TRUE(existing->isEmptySlot());
  EXPECT_EQ(0, saved->gps_lat);
  saved->id = temp.id;
  saved->type = ADV_TYPE_CHAT;
  EXPECT_EQ(MAX_CONTACTS, fx.chat.getNumContacts());
  int count = 0;
  while (iter.hasNext(&fx.chat, peer)) ++count;
  EXPECT_EQ(MAX_CONTACTS, count);
  EXPECT_TRUE(peer.id.matches(temp.id));
}

/// A second encoding of one ACK cannot consume a newly armed matching record.
TEST(DirectAck, MixedFormsConsumeOnlyOnce) {
  for (bool multipartFirst : {false, true}) {
    MeshFixture fx;
    fx.chat.begin();
    for (bool multipart : {multipartFirst, !multipartFirst}) {
      fx.chat.pending = {1, 123, {}, true};
      auto* packet = multipart ? fx.chat.createMultiAck(123, 1) : fx.chat.createAck(123);
      ASSERT_NE(packet, nullptr);
      packet->header |= ROUTE_TYPE_DIRECT;
      fx.mgr.queueInbound(packet, fx.ms.getMillis());
      fx.chat.loop();
      EXPECT_EQ(fx.chat.pending.occupied, multipart != multipartFirst);
    }
  }
}

/// Follow the original peer across slot changes and skip route repair after removal.
TEST(ContactSync, FloodAckFollowsTheSentPeerOrSkipsRepairAfterRemoval) {
  MeshFixture fx;
  mesh::Packet packet{};
  packet.header = ROUTE_TYPE_FLOOD;
  fx.chat.onAckRecv(&packet, 0);
  EXPECT_TRUE(packet.isRouteFlood());
  ContactInfo peer{};
  peer.type = ADV_TYPE_CHAT;
  for (int i = 1; i <= 3; ++i) {
    peer.id.pub_key[0] = i;
    ASSERT_TRUE(fx.chat.addContact(peer));
  }
  peer.id.pub_key[0] = 2;
  fx.chat.pending = {1, 0, peer.id, true};
  peer.id.pub_key[0] = 1;
  ASSERT_TRUE(fx.chat.removeContact(peer));
  fx.chat.onAckRecv(&packet, 0);
  EXPECT_FALSE(packet.isRouteFlood());
  ASSERT_NE(nullptr, fx.chat.repaired);
  EXPECT_EQ(2, fx.chat.repaired->id.pub_key[0]);
  fx.chat.repaired = nullptr;
  packet.header = ROUTE_TYPE_FLOOD;
  fx.chat.onAckRecv(&packet, 0);
  EXPECT_TRUE(packet.isRouteFlood());
  peer.id.pub_key[0] = 2;
  fx.chat.pending = {2, 123, peer.id, true};
  ASSERT_TRUE(fx.chat.removeContact(peer));
  fx.chat.onAckRecv(&packet, 123);
  EXPECT_FALSE(packet.isRouteFlood());
  EXPECT_EQ(nullptr, fx.chat.repaired);
}
