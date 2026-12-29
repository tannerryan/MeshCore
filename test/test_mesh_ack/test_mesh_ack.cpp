#include <gtest/gtest.h>
#include <Mesh.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/SimpleMeshTables.h>
#include <cstring>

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
  /// Return the fixture's fixed millisecond tick.
  unsigned long getMillis() override { return 1; }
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

/// Accept radio sends without hardware or receive callbacks.
struct Radio : mesh::Radio {
  using mesh::Radio::setTxAllowed;
  /// Report no pending received frame.
  int recvRaw(uint8_t*, int) override { return 0; }
  /// Give every packet a fixed airtime estimate.
  uint32_t getEstAirtimeFor(int) override { return 1; }
  /// Give every candidate packet the same reception score.
  float packetScore(float, int) override { return 1; }
  /// Accept a queued send without touching hardware.
  bool startSendRaw(const uint8_t*, int) override { return true; }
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
  bool consumeAck = false;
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
    if (consumeAck) packet->markDoNotRetransmit();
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
    EXPECT_EQ(mesh.receive(received), ACTION_RELEASE);
    EXPECT_EQ(pool.getOutboundTotal(), 1);
    auto* ordinary = pool.removeOutboundByIdx(0);
    ASSERT_NE(ordinary, nullptr);
    EXPECT_EQ(ordinary->getPayloadType(), PAYLOAD_TYPE_ACK);
    EXPECT_EQ(ordinary->payload_len, MAX_PACKET_PAYLOAD);
    EXPECT_EQ(memcmp(ordinary->payload, received->payload, MAX_PACKET_PAYLOAD), 0);
    EXPECT_EQ(ordinary->getPathHashSize(), 2);
    pool.free(ordinary);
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
  EXPECT_EQ(mesh.receive(received), ACTION_RELEASE);
  ASSERT_EQ(pool.getOutboundTotal(), 2);
  auto* extra = pool.removeOutboundByIdx(0);
  auto* ordinary = pool.removeOutboundByIdx(0);
  ASSERT_NE(extra, nullptr);
  ASSERT_NE(ordinary, nullptr);
  EXPECT_EQ(extra->payload_len, 5);
  EXPECT_EQ(extra->payload[0], (1 << 4) | PAYLOAD_TYPE_ACK);
  EXPECT_EQ(memcmp(extra->payload + 1, received->payload, 4), 0);
  EXPECT_EQ(extra->getPathHashSize(), 3);
  EXPECT_EQ(ordinary->getPayloadType(), PAYLOAD_TYPE_ACK);
  EXPECT_EQ(ordinary->payload_len, 4);
  EXPECT_EQ(memcmp(ordinary->payload, received->payload, 4), 0);
  EXPECT_EQ(ordinary->getPathHashSize(), 3);
  pool.free(extra);
  pool.free(ordinary);
  pool.free(received);
  EXPECT_EQ(pool.getFreeCount(), 4);
}

/// Run the ACK regression cases and return their result.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
