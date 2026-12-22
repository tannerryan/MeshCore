#include <gtest/gtest.h>

#define LORA_SF 8
#include "Dispatcher.cpp"
#include "helpers/radiolib/RadioLibWrappers.cpp"

namespace {
class FakeBoard : public mesh::MainBoard {
  uint16_t getBattMilliVolts() override { return 0; }
  const char* getManufacturerName() const override { return "test"; }
  uint8_t getStartupReason() const override { return BD_STARTUP_NORMAL; }
  void reboot() override {}
};

class FakeWrapper : public RadioLibWrapper {
public:
  using RadioLibWrapper::RadioLibWrapper;
  bool localCompletionOnly() const { return rxLocalOnly; }
  unsigned activityProbes = 0;
  unsigned rssiProbes = 0;
  unsigned paramChanges = 0;
  float frequency = 0;
  float rssi = -110;
  bool reject = false;
  bool receiving = false;
  bool hasCRC = true;
  void headerError() { recoverHeaderError(); }

  bool isReceivingPacket() override { ++activityProbes; return receiving; }
  bool lastRxHadCRC() override { return hasCRC; }
  bool applyParams(float freq, float, uint8_t sf, uint8_t) override {
    ++paramChanges;
    frequency = freq;
    _radio->airtimePerByteUs = sf * 1000;
    return !reject;
  }
  float getCurrentRSSI() override { ++rssiProbes; return rssi; }
};

class RadioWrapperTest : public ::testing::Test {
protected:
  PhysicalLayer radio;
  FakeBoard board;
  FakeWrapper wrapper{radio, board};
  uint8_t raw[8]{};

  void SetUp() override {
    g_mock_millis = UINT32_MAX - 5;
    wrapper.begin();
  }
};

TEST_F(RadioWrapperTest, RejectsRawSendsUntilTheAppliedProfileIsConfirmed) {
  for (auto p : {LoRaProfile{450, 125, 9, 6, 3}, LoRaProfile{800, 62.5f, 7, 5, 6}}) {
    wrapper.configure(p, false);
    const auto starts = radio.txStarts;
    ASSERT_FALSE(wrapper.startSendRaw(raw, sizeof(raw)));
    ASSERT_TRUE(wrapper.authorize(p));
    wrapper.setParams(p.freq, p.bw, p.sf, p.cr);
    EXPECT_EQ(radio.txStarts, starts);
    ASSERT_TRUE(wrapper.startSendRaw(raw, sizeof(raw)));
    wrapper.setTxPower(p.power + 1);
    EXPECT_FALSE(wrapper.txAllowed());
    radio.onPacket();
    ASSERT_TRUE(wrapper.isSendComplete());
    wrapper.onSendFinished();
    EXPECT_FALSE(wrapper.authorize(p));
    EXPECT_FALSE(wrapper.startSendRaw(raw, sizeof(raw)));
    EXPECT_EQ(radio.txStarts, starts + 1);
  }
  wrapper.reject = true;
  wrapper.configure({800, 125, 7, 5, 4}, true);
  EXPECT_FALSE(wrapper.txAllowed());
}

TEST_F(RadioWrapperTest, CalibrationCompletesOnTheLoopAfter64IdleSamples) {
  wrapper.recvRaw(raw, sizeof(raw));
  for (int i = 0; i < 64; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.rssiProbes, 64U);
  EXPECT_EQ(wrapper.getNoiseFloor(), 0);
  wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -110);
}

TEST_F(RadioWrapperTest, CalibrationContinuesAcrossRejectedSamplesAndRetune) {
  wrapper.recvRaw(raw, sizeof(raw));
  for (int i = 0; i < 65; ++i) wrapper.loop();
  ASSERT_EQ(wrapper.getNoiseFloor(), -110);

  wrapper.triggerNoiseFloorCalibrate(10);
  wrapper.rssi = -108;
  for (int i = 0; i < 16; ++i) wrapper.loop();
  wrapper.rssi = -95;
  for (int i = 0; i < 140; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -110);

  wrapper.triggerNoiseFloorCalibrate(10);
  wrapper.setParams(869.618f, 62.5f, 8, 5);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isChannelActive());

  wrapper.rssi = -108;
  for (int i = 0; i < 49; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -108);
}

TEST_F(RadioWrapperTest, CalibrationDefersToPendingReceiveIrq) {
  radio.packetLength = 4;
  radio.completeOnRxStart = true;
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);

  wrapper.loop();
  EXPECT_EQ(wrapper.activityProbes, 0U);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.getPacketsRecv(), 1U);
}

TEST_F(RadioWrapperTest, ReceiveRestartPacesFailuresAndRecoversAcrossClockWrap) {
  radio.rxError = -10;
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_EQ(radio.rxStarts, 1U);
  EXPECT_FALSE(wrapper.isInRecvMode());

  for (int i = 0; i < 99; ++i) {
    delay(1);
    wrapper.recvRaw(raw, sizeof(raw));
  }
  EXPECT_EQ(radio.rxStarts, 1U);

  radio.rxError = RADIOLIB_ERR_NONE;
  delay(1);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_EQ(radio.rxStarts, 2U);
  EXPECT_TRUE(wrapper.isInRecvMode());
}

TEST_F(RadioWrapperTest, CompletionDuringTransmitStartIsPreserved) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  radio.completeOnTxStart = true;
  ASSERT_TRUE(wrapper.startSendRaw(raw, sizeof(raw)));
  EXPECT_TRUE(wrapper.isSendComplete());
  EXPECT_FALSE(wrapper.isSendComplete());
  wrapper.onSendFinished();

  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isInRecvMode());
}

TEST_F(RadioWrapperTest, RetunePreservesCompletedReceiveAndAppliesLatestRequest) {
  radio.packetLength = 4;
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  for (bool inStandby : {false, true}) {
    const unsigned changes = wrapper.paramChanges;
    radio.completeInStandby = inStandby;
    if (!inStandby) radio.onPacket();
    wrapper.setParams(915, 125, 8, 5);
    wrapper.setParams(800.125f, 62.5f, 7, 5);
    EXPECT_EQ(wrapper.paramChanges, changes);
    EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
    EXPECT_EQ(wrapper.paramChanges, changes + 1);
    EXPECT_FLOAT_EQ(wrapper.frequency, 800.125f);
    EXPECT_TRUE(wrapper.isInRecvMode());
    EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  }
}

TEST_F(RadioWrapperTest, RetuneWaitsForTransmissionAndAppliesLatestRequest) {
  wrapper.configure({800, 125, 7, 5, 4}, true);
  wrapper.paramChanges = 0;
  radio.airtimePerByteUs = 1000;
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), MAX_TRANS_UNIT);
  ASSERT_TRUE(wrapper.startSendRaw(raw, sizeof(raw)));
  wrapper.setParams(800.125f, 62.5f, 7, 5);
  wrapper.setParams(869.618f, 62.5f, 8, 5);
  EXPECT_EQ(wrapper.paramChanges, 0U);
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), MAX_TRANS_UNIT);
  EXPECT_EQ(radio.airtimeCalls, 1U);
  radio.onPacket();
  ASSERT_TRUE(wrapper.isSendComplete());
  wrapper.onSendFinished();
  EXPECT_EQ(wrapper.paramChanges, 1U);
  EXPECT_FLOAT_EQ(wrapper.frequency, 869.618f);
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), 8U * MAX_TRANS_UNIT);
  EXPECT_EQ(radio.airtimeCalls, 2U);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isInRecvMode());
}

TEST_F(RadioWrapperTest, MaximumAirtimeCachePreservesPerLengthEstimatesAndCad) {
  wrapper.recvRaw(raw, sizeof(raw));
  wrapper.setCADEnabled(true);
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), MAX_TRANS_UNIT);
  EXPECT_EQ(wrapper.getEstAirtimeFor(3), 3U);
  EXPECT_FALSE(wrapper.isReceiving());
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), MAX_TRANS_UNIT);
  EXPECT_EQ(wrapper.getEstAirtimeFor(4), 4U);
  EXPECT_EQ(radio.airtimeCalls, 3U);

  wrapper.setParams(869.618f, 62.5f, 7, 5);
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), 7U * MAX_TRANS_UNIT);
  EXPECT_EQ(wrapper.getEstAirtimeFor(4), 28U);
  EXPECT_EQ(radio.airtimeCalls, 5U);
}

TEST_F(RadioWrapperTest, CompletionBeforeActivationIsLocalAndKeepsItsAirtime) {
  LoRaProfile p{800, 125, 7, 5, 4};
  wrapper.configure(p, false);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.onPacket();
  ASSERT_TRUE(wrapper.authorize(p));
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_TRUE(wrapper.localCompletionOnly());
  EXPECT_TRUE(wrapper.txGranted());

  radio.onPacket();
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
  radio.onPacket();
  wrapper.setParams(800, 125, 10, 5);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_TRUE(wrapper.localCompletionOnly());
  EXPECT_EQ(wrapper.receivedAirtime(4), 28U);
  EXPECT_EQ(wrapper.getEstAirtimeFor(4), 40U);
}

TEST_F(RadioWrapperTest, MaximumAirtimeCacheRetriesAfterRadioLibError) {
  radio.airtimeError = -20;
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), 0U);
  radio.airtimeError = RADIOLIB_ERR_NONE;
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), MAX_TRANS_UNIT);
  EXPECT_EQ(radio.airtimeCalls, 2U);
}

TEST_F(RadioWrapperTest, ReceiveRequiresCrc) {
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  wrapper.hasCRC = false;
  radio.onPacket();

  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getPacketsRecvErrors(), 1U);
  EXPECT_TRUE(wrapper.isInRecvMode());
}

TEST_F(RadioWrapperTest, ManyFailedRearmsRecoverWithoutTransmit) {
  wrapper.configure({800, 125, 8, 5, 4}, false);
  g_mock_millis = UINT32_MAX - 15000;
  radio.rxError = -10;
  for (int i = 0; i < 300; ++i) {
    wrapper.recvRaw(raw, sizeof(raw));
    delay(100);
  }
  EXPECT_EQ(radio.rxStarts, 300U);
  EXPECT_FALSE(wrapper.isInRecvMode());
  radio.rxError = RADIOLIB_ERR_NONE;
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isInRecvMode());
  radio.packetLength = 4;
  radio.onPacket();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(radio.txStarts, 0U);
  EXPECT_EQ(wrapper.getFailedRecoveries(), 300U);
  EXPECT_EQ(wrapper.getRecoveries(), 1U);
}
TEST_F(RadioWrapperTest, LostCompletionIrqHasNoIndependentPacketDelivery) {
  wrapper.configure({800, 125, 8, 5, 4}, false);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  for (int i = 0; i < 300; ++i) {
    wrapper.loop();
    EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
    delay(100);
  }
  EXPECT_EQ(radio.rxStarts, 1U);
  EXPECT_EQ(wrapper.getPacketsRecv(), 0U);
  EXPECT_EQ(radio.txStarts, 0U);
  radio.onPacket();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
}
TEST_F(RadioWrapperTest, AgcResetRearmsAndReceivesWithoutTransmit) {
  wrapper.configure({800, 125, 8, 5, 4}, false);
  wrapper.recvRaw(raw, sizeof(raw));
  wrapper.resetAGC();
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.onPacket();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(radio.txStarts, 0U);
  EXPECT_EQ(wrapper.getRecoveries(), 0U);
}

TEST_F(RadioWrapperTest, ReceiverHealthCountsOnlyCompleteCrcCheckedReads) {
  char reply[80];
  wrapper.formatReceiverHealth(reply, sizeof(reply));
  EXPECT_NE(strstr(reply, "rx:0 age_s:never rec:0 last:none fail:0"), nullptr);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.readError = -20;
  radio.onPacket();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getValidReceptions(), 0U);
  radio.readError = RADIOLIB_ERR_NONE;
  wrapper.hasCRC = false;
  radio.onPacket();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getValidReceptions(), 0U);
  wrapper.hasCRC = true;
  radio.packetLength = sizeof(raw) + 1;
  radio.onPacket();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), int(sizeof(raw)));
  EXPECT_EQ(wrapper.getValidReceptions(), 0U);
  radio.packetLength = 4;
  radio.onPacket();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getValidReceptions(), 1U);
  EXPECT_EQ(wrapper.getFailedRecoveries(), 0U);
  wrapper.formatReceiverHealth(reply, sizeof(reply));
  EXPECT_NE(strstr(reply, "rx:1 age_s:0"), nullptr);
  EXPECT_EQ(radio.txStarts, 0U);
}

TEST_F(RadioWrapperTest, ReceiverHealthDistinguishesFailedAndSuccessfulRecovery) {
  wrapper.recordInitFailure();
  wrapper.recordInitFailure();
  wrapper.recordInitSuccess();
  EXPECT_EQ(wrapper.getFailedRecoveries(), 2U);
  EXPECT_EQ(wrapper.getRecoveries(), 1U);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.rxError = -10;
  wrapper.headerError();
  EXPECT_EQ(wrapper.getFailedRecoveries(), 3U);
  EXPECT_EQ(wrapper.getRecoveries(), 1U);
  radio.rxError = RADIOLIB_ERR_NONE;
  delay(100);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_EQ(wrapper.getRecoveries(), 2U);
  char reply[80];
  wrapper.formatReceiverHealth(reply, sizeof(reply));
  EXPECT_NE(strstr(reply, "last:header fail:3"), nullptr);
  EXPECT_EQ(radio.txStarts, 0U);
  wrapper.resetStats();
  wrapper.formatReceiverHealth(reply, sizeof(reply));
  EXPECT_NE(strstr(reply, "rx:0 age_s:never rec:0 last:none fail:0"), nullptr);
}

TEST(RadioWrapper, StartupFailuresRemainVisibleAfterReceiverBegins) {
  PhysicalLayer radio;
  FakeBoard board;
  FakeWrapper wrapper(radio, board);
  wrapper.recordInitFailure();
  wrapper.recordInitFailure();
  wrapper.recordInitSuccess();
  wrapper.begin();
  EXPECT_EQ(wrapper.getFailedRecoveries(), 2U);
  EXPECT_EQ(wrapper.getRecoveries(), 1U);
  EXPECT_EQ(radio.txStarts, 0U);
}

TEST_F(RadioWrapperTest, ReceiverAgeUsesWideMonotonicTimeWithoutIdleWork) {
  g_mock_millis = 1000;
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.onPacket();
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  const unsigned starts = radio.rxStarts;
  const uint64_t afterThreeWraps = (UINT64_C(3) << 32) + 12000;
  EXPECT_EQ(wrapper.receiverAgeSeconds(afterThreeWraps),
            static_cast<uint32_t>((afterThreeWraps - 1000) / 1000));
  char reply[80];
  for (int i = 0; i < 100; ++i) wrapper.formatReceiverHealth(reply, sizeof(reply));
  EXPECT_EQ(radio.rxStarts, starts);
  EXPECT_EQ(radio.txStarts, 0U);
}
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
