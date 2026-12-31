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

/// Pin elapsed time to zero for packet-queue assertions.
inline void vTaskSetTimeOutState(TimeOut_t *time) {
  *time = {};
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
  RS232Bridge sender{ &prefs, source, &pool, nullptr };
  RS232Bridge receiver{ &prefs, destination, &pool, nullptr };

  /// Build one valid wire frame with the real bridge writer.
  void SetUp() override {
    prefs.bridge_baud = 115200;
    prefs.bridge_delay = 0;
    sender.begin();
    receiver.begin();
    mesh::Packet packet;
    packet.header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
    packet.payload_len = 1;
    packet.payload[0] = 42;
    sender.sendPacket(&packet);
    ASSERT_GT(source.output.size(), 6U);
  }

  /// Present just one slice of the captured frame to the receiver.
  void feed(size_t first, size_t last) {
    destination.input.insert(destination.input.end(), source.output.begin() + first,
                             source.output.begin() + last);
    receiver.loop();
  }
};

/// A partial UART frame cannot span either an off/on or baud-change restart.
TEST_F(RS232BridgeTest, RestartDiscardsPartialFrame) {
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
