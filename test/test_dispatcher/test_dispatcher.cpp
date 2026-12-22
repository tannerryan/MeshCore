#include <gtest/gtest.h>

#include "Dispatcher.cpp"
#include "helpers/StaticPoolPacketManager.h"

namespace {
class Clock : public mesh::MillisecondClock {
public:
  uint32_t now = 100;
  unsigned long getMillis() override { return now; }
};

class Radio : public mesh::Radio {
public:
  using mesh::Radio::setTxAllowed;
  unsigned sends = 0;
  unsigned cadChecks = 0, estimates = 0;
  bool receiving = false;
  uint32_t maxAirtime = 10;
  int recvRaw(uint8_t*, int) override { return 0; }
  uint32_t getEstAirtimeFor(int length) override { ++estimates; return length == MAX_TRANS_UNIT ? maxAirtime : 10; }
  float packetScore(float, int) override { return 0; }
  bool startSendRaw(const uint8_t*, int) override { ++sends; return true; }
  bool isSendComplete() override { return true; }
  void onSendFinished() override {}
  bool isInRecvMode() const override { return true; }
  bool isReceiving() override { ++cadChecks; return receiving; }
};

class Dispatcher : public mesh::Dispatcher {
public:
  unsigned long dutyCycleWindow = 3600000;
  Dispatcher(Radio& radio, Clock& clock, mesh::PacketManager& manager)
      : mesh::Dispatcher(radio, clock, manager) {}

  unsigned received = 0;
  mesh::DispatcherAction onRecvPacket(mesh::Packet*) override {
    ++received;
    return ACTION_RETRANSMIT(0);
  }
  unsigned long getDutyCycleWindowMs() const override { return dutyCycleWindow; }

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

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
