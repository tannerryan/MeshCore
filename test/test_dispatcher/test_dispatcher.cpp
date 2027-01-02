#include <gtest/gtest.h>
#include <vector>

#include "Dispatcher.cpp"
#include "helpers/StaticPoolPacketManager.h"

namespace {
/// Deterministic millisecond clock for timing tests.
class Clock : public mesh::MillisecondClock {
public:
  unsigned long now = 100;
  /// Return the fixture monotonic clock in milliseconds.
  unsigned long getMillis() override { return now; }
};

/// Deterministic radio for dispatcher scheduling tests.
class Radio : public mesh::Radio {
public:
  using mesh::Radio::setTxAllowed;
  unsigned sends = 0;
  std::vector<uint8_t> lastFrame;
  unsigned agcResets = 0;
  unsigned cadChecks = 0, estimates = 0;
  bool receiving = false;
  bool armed = true;
  bool pending = false;
  bool sendComplete = true;
  uint32_t maxAirtime = 10;
  uint32_t frameAirtime = 10;
  bool incoming = false;
  /// Return a valid frame when the fixture signals a receive.
  int recvRaw(uint8_t* bytes, int) override {
    if (!incoming) return 0;
    incoming = false;
    bytes[0] = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
    bytes[1] = 0;
    bytes[2] = 0xab;
    return 3;
  }
  /// Return estimated airtime for the requested length.
  uint32_t getEstAirtimeFor(int length) override { ++estimates; return length == MAX_TRANS_UNIT ? maxAirtime : frameAirtime; }
  /// Compute the fixture packet score.
  float packetScore(float, int) override { return 0; }
  /// Capture the frame before the dispatcher's buffer expires.
  bool startSendRaw(const uint8_t* bytes, int len) override {
    ++sends;
    lastFrame.assign(bytes, bytes + len);
    return true;
  }
  /// Report the configured transmit completion state.
  bool isSendComplete() override { return sendComplete; }
  /// Ignore send completion in this dispatcher radio double.
  void onSendFinished() override {}
  /// Count receiver gain resets requested by dispatcher timing.
  void resetAGC() override { ++agcResets; }
  /// Return the configured radio receive mode.
  bool isInRecvMode() const override { return armed; }
  /// Simulate a packet waiting for the next receive poll.
  bool hasPendingReceive() const override { return pending; }
  /// Count CAD checks and return the configured busy state.
  bool isReceiving() override { ++cadChecks; return receiving; }
};

/// Synthetic dispatcher used by the dispatcher test.
class Dispatcher : public mesh::Dispatcher {
public:
  using mesh::Dispatcher::rxDelayMillis;
  unsigned long dutyCycleWindow = 3600000;
  float airtimeFactor = 1;
  int agcInterval = 0;
  /// Bind a host radio and clock to the dispatcher fixture.
  Dispatcher(Radio& radio, Clock& clock, mesh::PacketManager& manager)
      : mesh::Dispatcher(radio, clock, manager) {}

  unsigned received = 0;
  uint8_t failedMarker = 0;
  /// Record the identity of a failed queued transmission.
  void logTxFail(mesh::Packet* packet, int) override { failedMarker = packet->payload[0]; }
  /// Report whether the receive watchdog flagged a stall.
  bool missedReceiveDeadline() const { return _err_flags & ERR_EVENT_STARTRX_TIMEOUT; }
  bool poolFull() const { return _err_flags & ERR_EVENT_FULL; }
  /// Record the dispatch decision for a received packet.
  mesh::DispatcherAction onRecvPacket(mesh::Packet*) override {
    ++received;
    return ACTION_RETRANSMIT(0);
  }
  /// Return the fixture duty-cycle window in milliseconds.
  unsigned long getDutyCycleWindowMs() const override { return dutyCycleWindow; }
  /// Allow a live duty change while a packet waits for credit.
  float getAirtimeBudgetFactor() const override { return airtimeFactor; }
  /// Return the fixture AGC reset interval in milliseconds.
  int getAGCResetInterval() const override { return agcInterval; }

  /// Queue a packet for dispatcher timing checks.
  void queuePacket(uint8_t marker = 42, uint8_t priority = 0, uint32_t delay = 0) {
    auto* packet = obtainNewPacket();
    ASSERT_NE(nullptr, packet);
    packet->header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
    packet->payload_len = 1;
    packet->payload[0] = marker;
    sendPacket(packet, priority, delay);
  }
};
}

/// Very small but valid bases can produce delays beyond a signed 32-bit integer.
TEST(Dispatcher, BoundsReceiveDelayBeforeConversion) {
  EXPECT_EQ(Dispatcher::rxDelayMillis(1e-37f, 1, 10000), 32000);
  EXPECT_EQ(Dispatcher::rxDelayMillis(10, 1, 10000), 0);
}

/// Cancelling the only retry cannot let later traffic skip a busy channel.
TEST(Dispatcher, CancellationRestartsChannelWait) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  radio.receiving = true;
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  ASSERT_EQ(radio.cadChecks, 1U);
  manager.free(manager.removeOutboundByIdx(0));
  clock.now += 400;
  dispatcher.loop();
  clock.now += 5000;
  dispatcher.queuePacket();
  dispatcher.loop();
  EXPECT_EQ(radio.cadChecks, 2U);
  EXPECT_EQ(radio.sends, 0U);
}

/// A failed pool allocation leaves zero capacity before the first receive.
TEST(Dispatcher, ReportsEmptyPoolAtStartup) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(0);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  EXPECT_TRUE(dispatcher.poolFull());
  EXPECT_EQ(dispatcher.obtainNewPacket(), nullptr);
  EXPECT_FALSE(radio.txAllowed());
}

/// A scoped direct frame must reach the radio byte for byte, including its two-byte hop.
TEST(Dispatcher, SendsTransportCodesPathAndPayloadUnchanged) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);

  const std::vector<uint8_t> frame = {0x3f, 0x12, 0x34, 0x56, 0x78, 0x41, 0xab, 0xcd, 0x42};
  auto* packet = dispatcher.obtainNewPacket();
  ASSERT_NE(nullptr, packet);
  ASSERT_TRUE(packet->readFromRadio(frame.data(), frame.size()));
  dispatcher.sendPacket(packet, 0);
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(frame, radio.lastFrame);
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

/// Cap sleep at the next gain reset even when the millisecond counter wraps.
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

TEST(Dispatcher, AirtimeFailureDefersWithoutDrainingBudget) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  const auto budget = dispatcher.getRemainingTxBudget();
  radio.maxAirtime = radio.frameAirtime = 0;
  for (int i = 0; i < 100; ++i) {
    ++clock.now;
    dispatcher.loop();
  }
  EXPECT_EQ(radio.sends, 0U);
  EXPECT_EQ(radio.estimates, 2U);
  EXPECT_EQ(dispatcher.getRemainingTxBudget(), budget);
  radio.maxAirtime = 10;
  clock.now += 2;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
}

/// An invalid maximum cannot block a usable exact estimate.
TEST(Dispatcher, UsesExactEstimateWithoutMaximum) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  radio.maxAirtime = 0;
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
}

/// A late first poll starts the receive deadline, including across a wrap.
TEST(Dispatcher, TimesReceiverFromFirstService) {
  Clock clock;
  Radio radio;
  radio.armed = false;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  clock.now = UINT32_MAX - 100;
  dispatcher.loop();
  EXPECT_FALSE(dispatcher.missedReceiveDeadline());
  clock.now += 8000;
  dispatcher.loop();
  EXPECT_FALSE(dispatcher.missedReceiveDeadline());
  ++clock.now;
  dispatcher.loop();
  EXPECT_TRUE(dispatcher.missedReceiveDeadline());
}

/// Refill at the same rate even when each poll earns a fraction of a millisecond.
TEST(Dispatcher, AirtimeRefillCarriesFractionsAcrossPolls) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  ASSERT_EQ(radio.sends, 1U);
  clock.now += 30;
  dispatcher.loop();
  const auto budget = dispatcher.getRemainingTxBudget();

  radio.receiving = true;
  dispatcher.queuePacket();
  for (int i = 0; i < 10; ++i) {
    clock.now += 3;
    dispatcher.loop();
  }
  EXPECT_EQ(dispatcher.getRemainingTxBudget(), budget + 15);
  EXPECT_EQ(radio.sends, 1U);
}

/// Keep a packet queued until its full estimated airtime fits the budget.
TEST(Dispatcher, AirtimeDefersPacketUntilItsEstimateFits) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.dutyCycleWindow = 400;
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  clock.now += 90;
  dispatcher.loop();
  ASSERT_EQ(dispatcher.getRemainingTxBudget(), 110UL);

  radio.maxAirtime = 160;
  radio.frameAirtime = 120;
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
  EXPECT_EQ(manager.getOutboundTotal(), 1);

  clock.now += 20;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 2U);
  EXPECT_EQ(manager.getOutboundTotal(), 0);
}

/// A rate increase across wrap must advance only the airtime wait, keeping the full cost.
TEST(Dispatcher, DutyChangeRechecksOnlyAirtimeDeadlines) {
  Clock clock;
  clock.now = UINT32_MAX - 4000;
  Radio radio;
  StaticPoolPacketManager manager(3);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.airtimeFactor = 999;
  radio.maxAirtime = radio.frameAirtime = 3085;
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  clock.now += 3085;
  dispatcher.loop();
  ASSERT_EQ(dispatcher.getRemainingTxBudget(), 515U);

  auto* delayed = manager.allocNew();
  manager.queueOutbound(delayed, 0, clock.now + 10000);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  ASSERT_EQ(manager.getOutboundCount(clock.now), 0);
  dispatcher.airtimeFactor = 1;
  dispatcher.loop();
  clock.now += 5139;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 2U);
  EXPECT_EQ(manager.getOutboundTotal(), 1);
  EXPECT_EQ(manager.getOutboundByIdx(0), delayed);
}

/// Refill the post-send reserve at the new rate without admitting a frame above the new cap.
TEST(Dispatcher, DutyChangeUpdatesReserveAndCapacity) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.airtimeFactor = 999;
  radio.maxAirtime = radio.frameAirtime = 3600;
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  clock.now += 3600;
  dispatcher.loop();
  ASSERT_EQ(dispatcher.getRemainingTxBudget(), 0U);
  dispatcher.airtimeFactor = 1;
  radio.frameAirtime = 10;
  dispatcher.queuePacket();
  dispatcher.loop();
  clock.now += 199;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
  clock.now += 2;
  dispatcher.loop();
  ASSERT_EQ(radio.sends, 2U);

  clock.now += 10;
  dispatcher.loop();
  radio.maxAirtime = radio.frameAirtime = 4000;
  dispatcher.queuePacket();
  clock.now += 20;
  dispatcher.loop();
  ASSERT_EQ(manager.getOutboundTotal(), 1);
  dispatcher.airtimeFactor = 999;
  dispatcher.loop();
  EXPECT_EQ(manager.getFreeCount(), 2);
  EXPECT_EQ(radio.sends, 2U);
}

/// Make room for a receive during an airtime reserve without evicting a future protocol send.
TEST(Dispatcher, ReceiveKeepsTheFutureProtocolSendAcrossWrap) {
  Clock clock;
  clock.now = UINT32_MAX - 4000;
  Radio radio;
  radio.maxAirtime = radio.frameAirtime = 3600;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.airtimeFactor = 999;
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  ASSERT_EQ(radio.sends, 1U);
  clock.now += 3600;
  dispatcher.loop();
  ASSERT_EQ(dispatcher.getRemainingTxBudget(), 0U);

  dispatcher.queuePacket(1);
  dispatcher.queuePacket(2, 10, 5000);
  auto* scheduled = manager.getOutboundByIdx(1);
  ASSERT_NE(scheduled, nullptr);
  radio.incoming = true;
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.received, 1U);
  EXPECT_EQ(dispatcher.failedMarker, 1U);
  EXPECT_EQ(manager.getOutboundByIdx(0), scheduled);
  EXPECT_EQ(scheduled->payload[0], 2U);
}

/// Reject a frame that cannot fit a full budget while allowing smaller frames through.
TEST(Dispatcher, AirtimeRejectsPacketsLargerThanTheBudget) {
  Clock clock;
  Radio radio;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.dutyCycleWindow = 12;
  dispatcher.begin();
  radio.setTxAllowed(true);
  radio.maxAirtime = 30;
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 0U);
  EXPECT_EQ(manager.getFreeCount(), 2);

  radio.frameAirtime = 4;
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 1U);
}

/// Long valid transmissions get a fresh RX deadline when they finish.
TEST(Dispatcher, LongTransmitDoesNotTriggerTheReceiveWatchdog) {
  Clock clock;
  Radio radio;
  radio.maxAirtime = radio.frameAirtime = 10000;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.setTxAllowed(true);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  ASSERT_EQ(radio.sends, 1U);

  radio.armed = false;
  radio.sendComplete = false;
  ++clock.now;
  dispatcher.loop();
  clock.now += 10000;
  dispatcher.loop();
  EXPECT_FALSE(dispatcher.missedReceiveDeadline());

  radio.sendComplete = true;
  dispatcher.loop();
  ++clock.now;
  dispatcher.loop();
  EXPECT_FALSE(dispatcher.missedReceiveDeadline());

  clock.now += 8000;
  dispatcher.loop();
  EXPECT_TRUE(dispatcher.missedReceiveDeadline());
}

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

/// Idle polling must retain all earned credit across two counter wraps.
TEST(Dispatcher, RefillsAcrossTwoIdleClockWraps) {
  Clock clock;
  Radio radio;
  radio.frameAirtime = radio.maxAirtime = 3085;
  StaticPoolPacketManager manager(2);
  Dispatcher dispatcher(radio, clock, manager);
  dispatcher.airtimeFactor = 999;
  dispatcher.begin();
  radio.setTxAllowed(true);
  ++clock.now;
  dispatcher.queuePacket();
  dispatcher.loop();
  ASSERT_EQ(radio.sends, 1U);
  clock.now += 3085;
  dispatcher.loop();
  ASSERT_LT(dispatcher.getRemainingTxBudget(), 3600U);
  for (uint64_t remaining = UINT64_C(2) << 32; remaining;) {
    const uint32_t elapsed = std::min<uint64_t>(remaining, 3600000);
    clock.now += elapsed;
    remaining -= elapsed;
    dispatcher.loop();
  }
  EXPECT_GE(dispatcher.getRemainingTxBudget(), radio.frameAirtime);
  dispatcher.queuePacket();
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(radio.sends, 2U);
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

  dispatcher.agcInterval = 0;
  dispatcher.loop();
  clock.now = 0UL - 1000;
  dispatcher.agcInterval = 1000;
  dispatcher.loop();
  ++clock.now;
  dispatcher.loop();
  EXPECT_EQ(radio.agcResets, 4U);
  clock.now = 2;
  dispatcher.loop();
  EXPECT_EQ(radio.agcResets, 5U);
}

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

/// A change to the maximum frame estimate leaves the current CAD retry in place.
TEST(Dispatcher, ShortPacketKeepsCadRetryWhenMaximumEstimateChanges) {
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
  dispatcher.airtimeFactor = 0;
  radio.maxAirtime = 110;
  dispatcher.loop();
  radio.maxAirtime = 10;
  radio.receiving = false;

  clock.now = 301;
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
