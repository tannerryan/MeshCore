#include <gtest/gtest.h>

#include "Dispatcher.cpp"
#include "helpers/StaticPoolPacketManager.h"

namespace {
/// Deterministic millisecond clock for timing tests.
class Clock : public mesh::MillisecondClock {
public:
  uint32_t now = 100;
  /// Return the fixture monotonic clock in milliseconds.
  unsigned long getMillis() override { return now; }
};

/// Deterministic radio for dispatcher scheduling tests.
class Radio : public mesh::Radio {
public:
  using mesh::Radio::setTxAllowed;
  unsigned sends = 0;
  unsigned agcResets = 0;
  unsigned cadChecks = 0, estimates = 0;
  bool receiving = false;
  bool armed = true;
  bool pending = false;
  uint32_t maxAirtime = 10;
  /// Report no inbound frame in the dispatcher timing fixture.
  int recvRaw(uint8_t*, int) override { return 0; }
  /// Return estimated airtime for the requested length.
  uint32_t getEstAirtimeFor(int length) override { ++estimates; return length == MAX_TRANS_UNIT ? maxAirtime : 10; }
  /// Compute the fixture packet score.
  float packetScore(float, int) override { return 0; }
  /// Record a driver send and return the configured result.
  bool startSendRaw(const uint8_t*, int) override { ++sends; return true; }
  /// Report whether the simulated send completed.
  bool isSendComplete() override { return true; }
  /// Ignore send completion in this dispatcher radio double.
  void onSendFinished() override {}
  /// Count receiver gain resets requested by dispatcher timing.
  void resetAGC() override { ++agcResets; }
  /// Return the configured radio receive mode.
  bool isInRecvMode() const override { return armed; }
  bool hasPendingReceive() const override { return pending; }
  /// Count CAD checks and return the configured busy state.
  bool isReceiving() override { ++cadChecks; return receiving; }
};

/// Synthetic dispatcher used by the dispatcher test.
class Dispatcher : public mesh::Dispatcher {
public:
  unsigned long dutyCycleWindow = 3600000;
  int agcInterval = 0;
  /// Bind a host radio and clock to the dispatcher fixture.
  Dispatcher(Radio& radio, Clock& clock, mesh::PacketManager& manager)
      : mesh::Dispatcher(radio, clock, manager) {}

  unsigned received = 0;
  /// Record the dispatch decision for a received packet.
  mesh::DispatcherAction onRecvPacket(mesh::Packet*) override {
    ++received;
    return ACTION_RETRANSMIT(0);
  }
  /// Return the fixture duty-cycle window in milliseconds.
  unsigned long getDutyCycleWindowMs() const override { return dutyCycleWindow; }
  /// Return the fixture AGC reset interval in milliseconds.
  int getAGCResetInterval() const override { return agcInterval; }

  /// Queue a packet for dispatcher timing checks.
  void queuePacket() {
    auto* packet = obtainNewPacket();
    ASSERT_NE(nullptr, packet);
    packet->header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
    packet->payload_len = 1;
    packet->payload[0] = 42;
    sendPacket(packet, 0);
  }
};
}

/// A send leaves the outbound queue before its completion arrives.
TEST(Dispatcher, SleepRequiresArmedIdleReceiverAndNoWork) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(4);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 30000U);
  radio.armed = false;
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 0U);
  radio.armed = true;
  radio.pending = true;
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 0U);
  radio.pending = false;
  manager.queueInbound(manager.allocNew(), clock.now + 50);
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 0U);
  clock.now += 51;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 30000U);
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 0U);
  dispatcher.loop();
  ASSERT_EQ(radio.sends, 1U);
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 0U);
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 30000U);
}

TEST(Dispatcher, SleepStopsAtAgcDeadlineAcrossWrap) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  clock.now = UINT32_MAX - 999;
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.agcInterval = 4000;
  dispatcher.begin();
  dispatcher.loop();
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 4000U);
  EXPECT_EQ(dispatcher.maxSleepMillis(20), 20U);
  clock.now = 2999;
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 1U);
  clock.now = 3000;
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 0U);
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.maxSleepMillis(30000), 4000U);
}

/// Verify dispatcher permission changes keep local delivery and cancel relay across wrap.
TEST(Dispatcher, PermissionChangesKeepLocalDeliveryAndCancelRelayAcrossWrap) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(4);
  clock.now = UINT32_MAX - 9;
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  dispatcher.queuePacket();
  EXPECT_EQ(manager.getOutboundTotal(), 0);
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  manager.queueInbound(manager.allocNew(), 0);
  radio.setTxAllowed(false);
  EXPECT_EQ(manager.getFreeCount(), 3);
  radio.setTxAllowed(true);
  clock.now = 1;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.received, 1U);
  EXPECT_EQ(manager.getFreeCount(), 4);
  EXPECT_EQ(radio.sends, 0U);
  dispatcher.queuePacket();
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
}

/// Verify dispatcher airtime failure defers without draining budget.
TEST(Dispatcher, AirtimeFailureDefersWithoutDrainingBudget) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  const auto budget = dispatcher.getRemainingTxBudget();
  radio.maxAirtime = 0;
  for (int i = 0; i < 100; ++i) {
    ++clock.now;
    dispatcher.loop();
  }
  EXPECT_EQ(radio.sends, 0U);
  EXPECT_EQ(radio.estimates, 1U);
  EXPECT_EQ(dispatcher.getRemainingTxBudget(), budget);
  radio.maxAirtime = 10;
  clock.now += 2;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
}

/// Verify dispatcher sends after idle beyond half the clock range.
TEST(Dispatcher, SendsAfterIdleBeyondHalfTheClockRange) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  ++clock.now;
  dispatcher.queuePacket();
  dispatcher.loop();
  ASSERT_EQ(1u, radio.sends);

  ++clock.now;
  dispatcher.loop();  // finish the first send
  ++clock.now;
  dispatcher.loop();  // let its holdoff expire with an empty queue
  clock.now += 0x80000000u;
  dispatcher.queuePacket();
  dispatcher.loop();
  EXPECT_EQ(2u, radio.sends);
}

/// Verify enabling AGC late schedules a reset across disabled periods and wrap.
TEST(Dispatcher, LateAgcEnableDoesNotWaitForClockWrap) {
  Clock clock;
  clock.now = 0x80000000u + 1000;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  dispatcher.agcInterval = 1000;
  dispatcher.loop();
  EXPECT_EQ(radio.agcResets, 1U);
  clock.now += 500;
  dispatcher.loop();
  EXPECT_EQ(radio.agcResets, 1U);
  clock.now += 501;
  dispatcher.loop();
  EXPECT_EQ(radio.agcResets, 2U);
  dispatcher.agcInterval = 0;
  dispatcher.loop();
  clock.now += 0x80000000u;
  dispatcher.agcInterval = 1000;
  dispatcher.loop();
  EXPECT_EQ(radio.agcResets, 3U);
}

/// Verify dispatcher transmit holdoff expires across clock rollover.
TEST(Dispatcher, TransmitHoldoffExpiresAcrossClockRollover) {
  Clock clock;
  clock.now = UINT32_MAX - 2;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  ++clock.now;
  dispatcher.queuePacket();
  dispatcher.loop();
  ASSERT_EQ(1u, radio.sends);

  ++clock.now;
  dispatcher.queuePacket();
  dispatcher.loop();
  EXPECT_EQ(1u, radio.sends);

  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(2u, radio.sends);
}

/// Verify dispatcher budget shortfall during CAD replaces the retry deadline.
TEST(Dispatcher, BudgetShortfallDuringCadReplacesTheRetryDeadline) {
  Clock clock;
  Radio radio;
  radio.receiving = true;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.dutyCycleWindow = 100;
  dispatcher.begin();
  radio.setTxAllowed(true);

  ++clock.now;
  dispatcher.queuePacket();
  dispatcher.loop();
  ASSERT_EQ(1U, radio.cadChecks);
  ASSERT_EQ(0U, radio.sends);

  clock.now = 111;
  radio.maxAirtime = 110;
  dispatcher.loop();
  radio.maxAirtime = 10;
  radio.receiving = false;

  clock.now = 121;
  dispatcher.loop();
  EXPECT_EQ(1U, radio.cadChecks);
  EXPECT_EQ(0U, radio.sends);

  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(2U, radio.cadChecks);
  EXPECT_EQ(1U, radio.sends);
}

/// Run send scheduling and TX permission checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
