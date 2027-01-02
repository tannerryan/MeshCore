#include <gtest/gtest.h>
#include <Mesh.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/SimpleMeshTables.h>
#include <cstring>
#include <vector>

#include "../../examples/simple_secure_chat/TerminalFlood.h"

#include "Dispatcher.cpp"
#include "Mesh.cpp"

namespace mesh {
/// Initialize a blank identity for the ACK fixture.
Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }
/// Accept signatures so fixture routing does not depend on cryptography.
bool Identity::verify(const uint8_t*, const uint8_t*, int) const { return true; }
/// Reuse the blank identity for local ACK construction.
LocalIdentity::LocalIdentity() : Identity() {}
/// Produce a deterministic signature when a fixture packet needs one.
void LocalIdentity::sign(uint8_t* signature, const uint8_t*, int) const {
  memset(signature, 0, SIGNATURE_SIZE);
}
/// Produce a deterministic shared secret for fixture packet handling.
void LocalIdentity::calcSharedSecret(uint8_t* secret, const uint8_t*) const {
  memset(secret, 0, PUB_KEY_SIZE);
}
}

namespace {
/// Hold the dispatcher clock fixed during ACK scheduling.
struct Clock : mesh::MillisecondClock {
  unsigned long tick = 1;

  /// Return the simulated millisecond tick.
  unsigned long getMillis() override { return tick; }
};

/// Hold mesh time fixed during ACK processing.
struct RTC : mesh::RTCClock {
  /// Return the fixture's fixed Unix second.
  uint32_t getCurrentTime() override { return 1; }
  /// Ignore clock changes outside the ACK behavior under test.
  void setCurrentTime(uint32_t) override {}
};

/// Supply deterministic bytes for packet construction.
struct RNG : mesh::RNG {
  /// Fill random requests with zero bytes.
  void random(uint8_t* dest, size_t len) override { memset(dest, 0, len); }
};

/// Exchange synthetic frames with the dispatcher.
struct Radio : mesh::Radio {
  using mesh::Radio::setTxAllowed;
  std::vector<uint8_t> frame;
  std::vector<uint8_t> input;
  unsigned sends = 0;
  uint32_t airtime = 1;
  /// Deliver the next radio frame once.
  int recvRaw(uint8_t* out, int capacity) override {
    if (input.empty() || input.size() > static_cast<size_t>(capacity)) return 0;
    const int len = input.size();
    memcpy(out, input.data(), len);
    input.clear();
    return len;
  }
  /// Give every packet a fixed airtime estimate.
  uint32_t getEstAirtimeFor(int) override { return airtime; }
  /// Give every candidate packet the same reception score.
  float packetScore(float, int) override { return 1; }
  /// Capture the bytes the dispatcher sends to the radio.
  bool startSendRaw(const uint8_t* bytes, int length) override {
    ++sends;
    frame.assign(bytes, bytes + length);
    return true;
  }
  /// Complete accepted sends immediately.
  bool isSendComplete() override { return true; }
  /// Leave the inert radio unchanged after a completed send.
  void onSendFinished() override {}
  /// Keep the dispatcher eligible to receive another frame.
  bool isInRecvMode() const override { return true; }
};

/// Count packet allocations while retaining production pool behavior.
struct Pool : StaticPoolPacketManager {
  using StaticPoolPacketManager::StaticPoolPacketManager;
  int allocations = 0;
  /// Record every attempted pool allocation before delegating to the pool.
  mesh::Packet* allocNew() override {
    ++allocations;
    return StaticPoolPacketManager::allocNew();
  }
};

/// Expose production ACK construction and receive handling to the fixture.
struct AckMesh : mesh::Mesh {
  uint8_t extras = 0;
  unsigned receipts = 0, rejected = 0;
  float factor = 1;
  /// Select the duty limit for this fixture.
  float getAirtimeBudgetFactor() const override { return factor; }
  /// Count displaced transmissions.
  void onTxRejected(mesh::Packet*, int, uint32_t) override { ++rejected; }
  bool consumeAck = false;
  bool allowTextRetry = false;
  unsigned peerMessages = 0;
  unsigned textRetries = 0;
  /// Bind the fake dependencies and production packet pool.
  AckMesh(Radio& radio, Clock& clock, RNG& rng, RTC& rtc,
          Pool& pool, SimpleMeshTables& tables)
      : Mesh(radio, clock, rng, rtc, pool, tables) {}
  /// Select the fixture's optional additional ACK count.
  uint8_t getExtraAckTransmitCount() const override { return extras; }
  /// Permit routing so ACK behavior is not filtered by the fixture.
  bool allowPacketForward(const mesh::Packet*) override { return true; }
  /// Mark an ACK matched by the local recipient.
  void onAckRecv(mesh::Packet* packet, uint32_t) override {
    ++receipts;
    if (consumeAck) packet->markDoNotRetransmit();
  }
  /// Recognize the fixture sender for the authenticated text path.
  int searchPeersByHash(const uint8_t*) override { return 1; }
  /// Supply the same key as the fixture datagram.
  void getPeerSharedSecret(uint8_t* key, int) override { memset(key, 0, PUB_KEY_SIZE); }
  /// Count ordinary authenticated text processing.
  void onPeerDataRecv(mesh::Packet*, uint8_t, int, const uint8_t*, uint8_t*, size_t) override {
    ++peerMessages;
  }
  /// Enable processing duplicate text addressed to this endpoint.
  bool retryDuplicatePeerText() const override { return allowTextRetry; }
  /// Count authenticated duplicates passed to the special endpoint path.
  void onPeerTextRetry(mesh::Packet*, int, const uint8_t*, uint8_t*, size_t) override { ++textRetries; }
  /// Construct a valid encrypted text packet for this local identity.
  mesh::Packet* text() {
    const uint8_t key[PUB_KEY_SIZE]{};
    const uint8_t data[] = {1, 0, 0, 0, 8, 1, 2, 3, 4, 'x'};
    return createDatagram(PAYLOAD_TYPE_TXT_MSG, self_id, key, data, sizeof(data));
  }
  /// Build an optional ACK through the production capacity check.
  mesh::Packet* extra(const uint8_t* bytes, uint8_t len) {
    return createMultiAck(bytes, len, 1);
  }
  /// Create a received ACK with a matching local path and selected width.
  mesh::Packet* incoming(Pool& pool, uint8_t len, uint8_t width) {
    auto* packet = pool.allocNew();
    if (!packet) return nullptr;
    packet->header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT);
    packet->setPathHashSizeAndCount(width, 1);
    self_id.pub_key[0] = 0x42;
    packet->path[0] = 0x42;
    if (width > 1) packet->path[1] = self_id.pub_key[1];
    if (width > 2) packet->path[2] = self_id.pub_key[2];
    packet->payload_len = len;
    for (uint8_t i = 0; i < len; ++i) packet->payload[i] = i;
    return packet;
  }
  /// Pass the received packet through production ACK handling.
  mesh::DispatcherAction receive(mesh::Packet* packet) {
    return onRecvPacket(packet);
  }
};
}

/// A consumed ACK must stop even when the next hop matches this node.
TEST(DirectAck, ConsumedAckIsNotForwarded) {
  Radio radio;
  Clock clock;
  RNG rng;
  RTC rtc;
  Pool pool(2);
  SimpleMeshTables tables;
  AckMesh mesh(radio, clock, rng, rtc, pool, tables);
  mesh.begin();
  radio.setTxAllowed(true);
  mesh.consumeAck = true;
  auto* received = mesh.incoming(pool, 4, 2);
  ASSERT_NE(received, nullptr);
  EXPECT_EQ(mesh.receive(received), ACTION_RELEASE);
  EXPECT_TRUE(received->isMarkedDoNotRetransmit());
  EXPECT_EQ(pool.getOutboundTotal(), 0);
  pool.free(received);
}

/// Authenticate an enabled text retry without delivering or forwarding it again.
TEST(PeerTextRetry, RepeatedTextRemainsLocalAndRequiresAuthentication) {
  Radio radio;
  Clock clock;
  RNG rng;
  RTC rtc;
  Pool pool(2);
  SimpleMeshTables tables;
  AckMesh mesh(radio, clock, rng, rtc, pool, tables);
  mesh.begin();

  auto* packet = mesh.text();
  ASSERT_NE(nullptr, packet);
  packet->header = (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT;
  packet->setPathHashSizeAndCount(1, 0);
  mesh::Packet received = *packet;
  EXPECT_EQ(ACTION_RELEASE, mesh.receive(&received));
  EXPECT_EQ(1U, mesh.peerMessages);

  received = *packet;
  EXPECT_EQ(ACTION_RELEASE, mesh.receive(&received));
  EXPECT_EQ(0U, mesh.textRetries);

  mesh.allowTextRetry = true;
  received = *packet;
  EXPECT_EQ(ACTION_RELEASE, mesh.receive(&received));
  EXPECT_EQ(1U, mesh.textRetries);

  received = *packet;
  received.setPathHashSizeAndCount(1, 1);
  received.path[0] = 0;
  EXPECT_EQ(ACTION_RELEASE, mesh.receive(&received));

  received = *packet;
  received.payload[2] ^= 1;
  tables.markSeen(&received);
  EXPECT_EQ(ACTION_RELEASE, mesh.receive(&received));
  EXPECT_EQ(1U, mesh.textRetries);
  EXPECT_EQ(1U, mesh.peerMessages);
  EXPECT_EQ(0, pool.getOutboundTotal());
  pool.free(packet);
}

/// Terminal floods carry two-byte path mode and the original payload at the requested time.
TEST(TerminalFlood, SendsTwoByteModeAtTheRequestedTime) {
  for (uint8_t type : {PAYLOAD_TYPE_REQ, PAYLOAD_TYPE_RESPONSE, PAYLOAD_TYPE_TXT_MSG,
                       PAYLOAD_TYPE_ACK, PAYLOAD_TYPE_ADVERT, PAYLOAD_TYPE_GRP_TXT,
                       PAYLOAD_TYPE_GRP_DATA, PAYLOAD_TYPE_ANON_REQ, PAYLOAD_TYPE_PATH,
                       PAYLOAD_TYPE_MULTIPART, PAYLOAD_TYPE_CONTROL}) {
    SCOPED_TRACE(unsigned(type));
    Radio radio;
    Clock clock;
    RNG rng;
    RTC rtc;
    Pool pool(1);
    SimpleMeshTables tables;
    AckMesh mesh(radio, clock, rng, rtc, pool, tables);
    mesh.begin();
    radio.setTxAllowed(true);

    auto* packet = mesh.obtainNewPacket();
    ASSERT_NE(packet, nullptr);
    packet->header = type << PH_TYPE_SHIFT;
    packet->payload_len = 4;
    std::memcpy(packet->payload, "\x11\x22\x33\x44", packet->payload_len);
    terminal_chat::sendOriginFlood(mesh, packet, 200);

    clock.tick += 199;
    mesh.loop();
    EXPECT_TRUE(radio.frame.empty());
    ++clock.tick;
    mesh.loop();

    const std::vector<uint8_t> expected{
      static_cast<uint8_t>((type << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD),
      0x40, 0x11, 0x22, 0x33, 0x44,
    };
    EXPECT_EQ(radio.frame, expected);
    mesh::Packet peer;
    ASSERT_TRUE(peer.readFromRadio(radio.frame.data(), radio.frame.size()));
    EXPECT_EQ(peer.getPathHashSize(), 2);
    EXPECT_EQ(peer.getPayloadType(), type);
  }
}

/// Both flood routes return ownership of rejected packets to the pool.
TEST(FloodQueue, ReleasesRejectedPackets) {
  Radio radio;
  Clock clock;
  RNG rng;
  RTC rtc;
  Pool pool(1);
  SimpleMeshTables tables;
  AckMesh mesh(radio, clock, rng, rtc, pool, tables);
  mesh.begin();
  radio.setTxAllowed(true);

  uint16_t codes[2] = {};
  for (uint16_t* scope : {static_cast<uint16_t*>(nullptr), codes}) {
    auto* trace = mesh.obtainNewPacket();
    ASSERT_NE(trace, nullptr);
    trace->header = PAYLOAD_TYPE_TRACE << PH_TYPE_SHIFT;
    if (scope) mesh.sendFlood(trace, scope);
    else mesh.sendFlood(trace);
    ASSERT_EQ(pool.getFreeCount(), 1);

    auto* invalid_path = mesh.obtainNewPacket();
    ASSERT_NE(invalid_path, nullptr);
    invalid_path->header = PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT;
    if (scope) mesh.sendFlood(invalid_path, scope, 0, 4);
    else mesh.sendFlood(invalid_path, uint32_t{0}, 4);
    ASSERT_EQ(pool.getFreeCount(), 1);
    EXPECT_EQ(pool.getOutboundTotal(), 0);
  }
}

/// Verify the largest fitting ACK preserves payload bytes and pool balance.
TEST(MultipartAck, FitsExactlyWithoutChangingPayloadBytesOrPoolBalance) {
  Radio radio;
  Clock clock;
  RNG rng;
  RTC rtc;
  Pool pool(3);
  SimpleMeshTables tables;
  AckMesh mesh(radio, clock, rng, rtc, pool, tables);
  uint8_t ack[MAX_PACKET_PAYLOAD - 1];
  for (size_t i = 0; i < sizeof(ack); ++i) ack[i] = static_cast<uint8_t>(i);

  const int before = pool.allocations;
  auto* packet = mesh.extra(ack, sizeof(ack));
  ASSERT_NE(packet, nullptr);
  EXPECT_EQ(pool.allocations, before + 1);
  EXPECT_EQ(pool.getFreeCount(), 2);
  EXPECT_EQ(packet->getPayloadType(), PAYLOAD_TYPE_MULTIPART);
  EXPECT_EQ(packet->payload_len, MAX_PACKET_PAYLOAD);
  EXPECT_EQ(packet->payload[0], (1 << 4) | PAYLOAD_TYPE_ACK);
  EXPECT_EQ(memcmp(packet->payload + 1, ack, sizeof(ack)), 0);
  pool.free(packet);
  EXPECT_EQ(pool.getFreeCount(), 3);
}

/// Reject an unfittable extra before allocation while preserving the ordinary
/// ACK and pool balance.
TEST(MultipartAck, UnfittableExtraDoesNotAllocateOrSuppressOrdinaryAck) {
  for (uint8_t extras : {uint8_t{0}, uint8_t{1}}) {
    Radio radio;
    Clock clock;
    RNG rng;
    RTC rtc;
    Pool pool(4);
    SimpleMeshTables tables;
    AckMesh mesh(radio, clock, rng, rtc, pool, tables);
    mesh.begin();
    radio.setTxAllowed(true);
    mesh.extras = extras;

    auto* received = mesh.incoming(pool, MAX_PACKET_PAYLOAD, 2);
    ASSERT_NE(received, nullptr);
    const int before = pool.allocations;
    if (extras) {
      EXPECT_EQ(mesh.extra(received->payload, received->payload_len), nullptr);
      EXPECT_EQ(pool.allocations, before);
      EXPECT_EQ(pool.getFreeCount(), 3);
    }
    const auto expected = *received;
    EXPECT_EQ(mesh.receive(received), ACTION_RETRANSMIT(0));
    EXPECT_EQ(pool.getOutboundTotal(), 0);
    EXPECT_EQ(received->getPayloadType(), PAYLOAD_TYPE_ACK);
    EXPECT_EQ(received->payload_len, MAX_PACKET_PAYLOAD);
    EXPECT_EQ(memcmp(received->payload, expected.payload, MAX_PACKET_PAYLOAD), 0);
    EXPECT_EQ(received->getPathHashSize(), 2);
    pool.free(received);
    EXPECT_EQ(pool.getFreeCount(), 4);
  }
}

/// Keep valid extra and ordinary ACK bytes, path width and pool balance.
TEST(MultipartAck, ValidAdditionalAckRetainsOrdinaryAckAndPathWidth) {
  Radio radio;
  Clock clock;
  RNG rng;
  RTC rtc;
  Pool pool(4);
  SimpleMeshTables tables;
  AckMesh mesh(radio, clock, rng, rtc, pool, tables);
  mesh.begin();
  radio.setTxAllowed(true);
  mesh.extras = 1;
  auto* received = mesh.incoming(pool, 4, 3);
  ASSERT_NE(received, nullptr);
  const auto expected = *received;
  EXPECT_EQ(mesh.receive(received), ACTION_RETRANSMIT_DELAYED(0, 300));
  ASSERT_EQ(pool.getOutboundTotal(), 1);
  auto* extra = pool.removeOutboundByIdx(0);
  ASSERT_NE(extra, nullptr);
  EXPECT_EQ(extra->payload_len, 5);
  EXPECT_EQ(extra->payload[0], (1 << 4) | PAYLOAD_TYPE_ACK);
  EXPECT_EQ(memcmp(extra->payload + 1, received->payload, 4), 0);
  EXPECT_EQ(extra->getPathHashSize(), 3);
  EXPECT_EQ(received->getPayloadType(), PAYLOAD_TYPE_ACK);
  EXPECT_EQ(received->payload_len, 4);
  EXPECT_EQ(memcmp(received->payload, expected.payload, 4), 0);
  EXPECT_EQ(received->getPathHashSize(), 3);
  pool.free(extra);
  pool.free(received);
  EXPECT_EQ(pool.getFreeCount(), 4);
}

/// The plain copy advances the waiting relay sequence without duplicating it.
TEST(MultipartAck, MixedFormsUseTheEarlierSendTime) {
  Radio radio;
  Clock clock;
  RNG rng;
  RTC rtc;
  Pool pool(3);
  SimpleMeshTables tables;
  AckMesh mesh(radio, clock, rng, rtc, pool, tables);
  mesh.begin();
  radio.setTxAllowed(true);
  mesh.extras = 1;
  auto* plain = mesh.incoming(pool, 6, 2);
  ASSERT_NE(plain, nullptr);
  auto* multi = mesh.extra(plain->payload, plain->payload_len);
  ASSERT_NE(multi, nullptr);
  multi->header |= ROUTE_TYPE_DIRECT;
  multi->path_len = mesh::Packet::copyPath(multi->path, plain->path, plain->path_len);
  pool.queueInbound(multi, 1);
  pool.queueInbound(plain, 301);
  mesh.loop();
  EXPECT_TRUE(radio.frame.empty());
  clock.tick = 301;
  mesh.loop();
  ASSERT_EQ(radio.frame.size(), 9U);
  EXPECT_EQ(radio.frame[2], 0x13);
  radio.frame.clear();
  clock.tick = 600;
  mesh.loop();
  EXPECT_TRUE(radio.frame.empty());
  clock.tick = 601;
  mesh.loop();
  EXPECT_EQ(radio.frame, (std::vector<uint8_t>{0x0e, 0x40, 0, 1, 2, 3, 4, 5}));
  EXPECT_EQ(pool.getOutboundTotal(), 0);
}

/// Optional copies cannot consume the ordinary relay's last slot.
TEST(MultipartAck, RelaysInPlaceWithNoSpareSlot) {
  Radio radio;
  Clock clock;
  RNG rng;
  RTC rtc;
  Pool pool(1);
  SimpleMeshTables tables;
  AckMesh mesh(radio, clock, rng, rtc, pool, tables);
  mesh.begin();
  radio.setTxAllowed(true);
  mesh.extras = 1;
  auto* packet = mesh.incoming(pool, 4, 2);
  ASSERT_NE(packet, nullptr);
  EXPECT_EQ(mesh.receive(packet), ACTION_RETRANSMIT(0));
  EXPECT_EQ(packet->getPayloadType(), PAYLOAD_TYPE_ACK);
  EXPECT_EQ(packet->getPathHashCount(), 0);
  pool.free(packet);
  EXPECT_EQ(pool.getFreeCount(), 1);
}

/// A repeated relay ACK must not displace its own airtime wait at full capacity.
TEST(DirectAck, DuplicatePreservesDeferredSend) {
  for (bool multipart : {false, true}) {
    for (bool repeatMultipart : {false, true}) {
      Radio radio;
      Clock clock;
      RNG rng;
      RTC rtc;
      Pool pool(32);
      SimpleMeshTables tables;
      AckMesh mesh(radio, clock, rng, rtc, pool, tables);
      mesh.factor = 999;  // 3600 ms per hour.
      mesh.begin();
      radio.setTxAllowed(true);
      radio.airtime = 3500;
      mesh.sendZeroHop(mesh.createAck(123));
      clock.tick = 100;
      mesh.loop();
      clock.tick += radio.airtime;
      mesh.loop();
      ASSERT_EQ(radio.sends, 1u);

      auto* ack = mesh.incoming(pool, 4, 2);
      auto* extra = mesh.extra(ack->payload, ack->payload_len);
      extra->header |= ROUTE_TYPE_DIRECT;
      extra->path_len = mesh::Packet::copyPath(extra->path, ack->path, ack->path_len);
      uint8_t raw[MAX_TRANS_UNIT];
      const auto frame = [&](bool multi) {
        const int len = (multi ? extra : ack)->writeTo(raw);
        return std::vector<uint8_t>(raw, raw + len);
      };
      radio.input = frame(multipart);
      const auto duplicate = frame(repeatMultipart);
      pool.free(ack);
      pool.free(extra);
      radio.airtime = 200;
      clock.tick += 2;
      mesh.loop();
      clock.tick += 601;
      mesh.loop();
      ASSERT_EQ(pool.getOutboundTotal(), 1);
      auto* deferred = pool.getOutboundByIdx(0);
      for (int i = 0; i < 31; ++i) {
        auto* future = mesh.createAck(200 + i);
        ASSERT_NE(future, nullptr);
        future->header |= ROUTE_TYPE_DIRECT;
        pool.queueOutbound(future, 2, clock.tick + 500000);
      }
      ASSERT_EQ(pool.getFreeCount(), 0);
      radio.input = duplicate;
      mesh.loop();
      EXPECT_EQ(mesh.receipts, unsigned(!multipart + !repeatMultipart));
      EXPECT_EQ(mesh.rejected, 0u);
      ASSERT_EQ(pool.getOutboundTotal(), 32);
      EXPECT_EQ(pool.getOutboundByIdx(0), deferred);
      clock.tick = 103599;
      mesh.loop();
      EXPECT_EQ(radio.sends, 1u);
      clock.tick = 103602;
      mesh.loop();
      ASSERT_EQ(radio.sends, 2u);
      mesh::Packet sent;
      ASSERT_TRUE(sent.readFromRadio(radio.frame.data(), radio.frame.size()));
      EXPECT_EQ(sent.getPayloadType(), PAYLOAD_TYPE_ACK);
      EXPECT_EQ(sent.getPathHashCount(), 0);
      EXPECT_EQ(memcmp(sent.payload, "\x00\x01\x02\x03", 4), 0);
      for (int i = 0; i < 32; ++i) {
        clock.tick += radio.airtime;
        mesh.loop();
        EXPECT_EQ(pool.getFreeCount(), i + 1);
        EXPECT_EQ(pool.getOutboundTotal(), 31 - i);
        clock.tick += 500000;
        mesh.loop();
      }
      EXPECT_EQ(radio.sends, 33u);
    }
  }
}

/// Run the ACK regression cases and return their result.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
