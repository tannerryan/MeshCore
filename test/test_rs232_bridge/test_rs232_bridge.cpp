#include <Arduino.h>
#include <gtest/gtest.h>

// Use the Native filesystem double with the M1 UART branch.
#define ESP32
#include "helpers/IdentityStore.h"
#undef ESP32
#define NRF52_PLATFORM
#define WITH_RS232_BRIDGE
#define WITH_RS232_BRIDGE_TX 17
#define WITH_RS232_BRIDGE_RX 18
#define configTICK_RATE_HZ   1024

/// Represent nRF52 fixture ticks with the platform's 32-bit width.
using TickType_t = uint32_t;

/// Model the two fields used by monotonic uptime.
struct TimeOut_t {
  TickType_t xTimeOnEntering;
  int xOverflowCount;
};

/// Use the fixture clock for UART idle gaps and packet deadlines.
inline void vTaskSetTimeOutState(TimeOut_t *time) {
  *time = {millis(), 0};
}
/// Return the fixture tick value in milliseconds.
inline uint32_t tick2ms(TickType_t ticks) {
  return ticks;
}
/// Ignore Arduino random setup in this fixture.
inline void randomSeed(long) {}
/// Return the lower endpoint of Arduino's random range.
inline long random(long lower, long) {
  return lower;
}

#include "helpers/StaticPoolPacketManager.h"
#include "helpers/bridges/BridgeBase.cpp"
#include "helpers/bridges/RS232Bridge.cpp"

namespace {
/// Run the production transmitter and parser with independent duplicate state.
class RS232BridgeTest : public ::testing::Test {
protected:
  NodePrefs prefs;
  HardwareSerial source, destination;
  StaticPoolPacketManager pool{ 3 };
  RS232Bridge receiver{ &prefs, destination, &pool, nullptr };

  void SetUp() override {
    g_mock_millis = 0;
    prefs.bridge_baud = 115200;
    prefs.bridge_delay = 0;
    receiver.begin();
  }

  /// Use a fresh sender so duplicate filtering only affects the receiver.
  void writeFrame(uint8_t version) {
    source.output.clear();
    RS232Bridge sender(&prefs, source, &pool, nullptr);
    sender.begin();
    mesh::Packet packet;
    packet.header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT) | (version << PH_VER_SHIFT);
    packet.payload_len = 1;
    packet.payload[0] = 42;
    sender.sendPacket(&packet);
    ASSERT_GT(source.output.size(), 6U);
  }

  /// Present just one slice of the captured frame to the receiver.
  void feed(size_t first, size_t last) {
    ASSERT_LE(last, source.output.size());
    destination.input.insert(destination.input.end(), source.output.begin() + first,
                             source.output.begin() + last);
    receiver.loop();
  }
};

/// A reserved version must neither reach the mesh nor suppress a later v1 packet.
TEST_F(RS232BridgeTest, OnlyVersionOneEntersMesh) {
  for (auto version : { PAYLOAD_VER_2, PAYLOAD_VER_3, PAYLOAD_VER_4 }) {
    writeFrame(version);
    feed(0, source.output.size());
    EXPECT_FALSE(pool.hasInbound());
    EXPECT_EQ(pool.getFreeCount(), 3);
  }
  writeFrame(PAYLOAD_VER_1);
  feed(0, source.output.size());
  auto *packet = pool.getNextInbound(0);
  ASSERT_NE(packet, nullptr);
  EXPECT_EQ(packet->getPayloadVer(), PAYLOAD_VER_1);
  pool.free(packet);
}

/// Resume framing after a stalled sender and allow a short write to be retried.
TEST_F(RS232BridgeTest, RecoversAfterShortWrite) {
  RS232Bridge sender(&prefs, source, &pool, nullptr);
  sender.begin();
  mesh::Packet packet;
  packet.header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
  packet.payload_len = 1;
  packet.payload[0] = 42;
  source.maxWrite = 5;
  sender.sendPacket(&packet);
  ASSERT_EQ(source.output.size(), 5U);
  feed(0, 5);
  delay(1000);
  source.maxWrite = SIZE_MAX;
  sender.sendPacket(&packet);
  feed(5, source.output.size());
  ASSERT_TRUE(pool.hasInbound());
  pool.free(pool.getNextInbound(millis()));
}

/// A partial UART frame cannot span either an off/on or baud-change restart.
TEST_F(RS232BridgeTest, RestartDiscardsPartialFrame) {
  writeFrame(PAYLOAD_VER_1);
  for (bool changeBaud : { false, true }) {
    SCOPED_TRACE(changeBaud);
    const size_t split = 5;
    feed(0, split);
    EXPECT_FALSE(pool.hasInbound());
    receiver.end();
    if (changeBaud) prefs.bridge_baud = 9600;
    receiver.begin();
    EXPECT_EQ(destination.baud, prefs.bridge_baud);
    feed(split, source.output.size());
    ASSERT_FALSE(pool.hasInbound());
  }
  feed(0, 5);
  EXPECT_FALSE(pool.hasInbound());
  feed(5, source.output.size());
  auto *packet = pool.getNextInbound(0);
  ASSERT_NE(packet, nullptr);
  EXPECT_EQ(packet->payload_len, 1);
  EXPECT_EQ(packet->payload[0], 42);
  pool.free(packet);
  EXPECT_EQ(pool.getFreeCount(), 3);
}
} // namespace

/// Run bridge restart regression cases.
int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
