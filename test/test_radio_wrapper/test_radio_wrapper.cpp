#include <gtest/gtest.h>

#define WITH_MQTT_OBSERVER 1
#define LORA_SF 8
#include "Dispatcher.cpp"
#include "helpers/radiolib/RadioLibWrappers.cpp"
#include "helpers/StaticPoolPacketManager.h"

namespace observer {
/// Keep MQTT transport disabled while exercising its receive-time profile snapshot.
bool active() { return false; }
/// Ignore observer captures so radio tests can exercise the receive path offline.
void capture(const uint8_t*, uint8_t, float, float, float, bool) {}
}

namespace {
/// Inert board double for radio wrapper tests.
class FakeBoard : public mesh::MainBoard {
public:
  PhysicalLayer* radio = nullptr;
  bool completeRxOnBeforeTransmit = false;
  unsigned beforeTransmit = 0;
  unsigned afterTransmit = 0;
  /// Inject a completed receive during board transmit preparation.
  void onBeforeTransmit() override {
    ++beforeTransmit;
    if (completeRxOnBeforeTransmit && radio) {
      completeRxOnBeforeTransmit = false;
      radio->completeRx(false);
    }
  }
  /// Count cleanup after a cancelled or finished transmit attempt.
  void onAfterTransmit() override { ++afterTransmit; }

private:
  /// Return the fixture battery voltage in millivolts.
  uint16_t getBattMilliVolts() override { return 0; }
  /// Return the synthetic board manufacturer.
  const char* getManufacturerName() const override { return "test"; }
  /// Return the fixture startup reason.
  uint8_t getStartupReason() const override { return BD_STARTUP_NORMAL; }
  /// Ignore reboot requests in this board double.
  void reboot() override {}
};

/// Configurable radio wrapper that counts probes and parameter changes.
class FakeWrapper : public RadioLibWrapper {
public:
  using RadioLibWrapper::RadioLibWrapper;
  /// Report whether the fixture requires a local completion callback.
  bool localCompletionOnly() const { return rxLocalOnly; }
  unsigned activityProbes = 0;
  unsigned rssiProbes = 0;
  unsigned paramChanges = 0;
  float frequency = 0;
  uint8_t spreadingFactor = LORA_SF;
  float rssi = -110;
  bool reject = false;
  bool receiving = false;
  bool hasCRC = true;
  bool completeRxOnPacketEstimate = false;
  bool completeRxOnActivityProbe = false;
  /// Inject a simulated radio header error.
  void headerError() { recoverHeaderError(); }
  /// Compare a received packet score with a specified receive-time profile.
  float scoreAtSF(float snr, int sf, int len) { return packetScoreInt(snr, sf, len); }

  /// Return the configured in-progress packet state.
  bool isReceivingPacket() override {
    ++activityProbes;
    if (completeRxOnActivityProbe) {
      completeRxOnActivityProbe = false;
      _radio->completeRx(false);
    }
    return receiving;
  }
  /// Report the configured CRC result.
  bool lastRxHadCRC() override { return hasCRC; }
  /// Apply requested radio parameters in the fixture.
  bool applyParams(float freq, float, uint8_t sf, uint8_t) override {
    ++paramChanges;
    frequency = freq;
    spreadingFactor = sf;
    _radio->airtimePerByteUs = sf * 1000;
    return !reject;
  }
  /// Return the spreading factor configured on the simulated radio.
  uint8_t getSpreadingFactor() const override { return spreadingFactor; }
  /// Return the current fixture RSSI value.
  float getCurrentRSSI() override { ++rssiProbes; return rssi; }
  /// Complete a frame between the dispatcher's busy check and transmit start.
  uint32_t getEstAirtimeFor(int len) override {
    const auto estimate = RadioLibWrapper::getEstAirtimeFor(len);
    if (completeRxOnPacketEstimate && len != MAX_TRANS_UNIT) {
      completeRxOnPacketEstimate = false;
      _radio->completeRx(false);
    }
    return estimate;
  }
};

/// Clock used by the radio and dispatcher integration fixture.
class RadioClock : public mesh::MillisecondClock {
public:
  /// Return the same synthetic uptime read by the radio wrapper.
  unsigned long getMillis() override { return g_mock_millis; }
};

/// Exercise the production dispatcher path for relay and reply scheduling.
class RadioDispatcher : public mesh::Dispatcher {
public:
  /// Bind the wrapper, clock and packet pool.
  RadioDispatcher(FakeWrapper& radio, RadioClock& clock, mesh::PacketManager& pool)
      : mesh::Dispatcher(radio, clock, pool) {}
  unsigned received = 0;
  unsigned replies = 0;
  unsigned completedSends = 0;
  unsigned failedSends = 0;
  bool permittedInHandler = false;

  /// Queue a reply and relay when the incoming frame retains permission.
  mesh::DispatcherAction onRecvPacket(mesh::Packet* pkt) override {
    ++received;
    permittedInHandler = _radio->txAllowed();
    if (!permittedInHandler) return ACTION_RELEASE;
    auto* reply = obtainNewPacket();
    if (reply) {
      reply->header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT);
      reply->payload_len = 1;
      reply->payload[0] = 0xAC;
      sendPacket(reply, 0);
      ++replies;
    }
    return pkt->isRouteFlood() ? ACTION_RETRANSMIT(0) : ACTION_RELEASE;
  }
  /// Process the synthetic flood without a receive holdoff.
  int calcRxDelay(float, uint32_t) const override { return 0; }
  /// Count fully completed driver sends.
  void logTx(mesh::Packet*, int) override { ++completedSends; }
  /// Count send timeouts without treating them as completed frames.
  void logTxFail(mesh::Packet*, int) override { ++failedSends; }
};

/// Fixture for radio wrapper cases.
class RadioWrapperTest : public ::testing::Test {
protected:
  PhysicalLayer radio;
  FakeBoard board;
  FakeWrapper wrapper{radio, board};
  uint8_t raw[8]{};

  /// Reset fixture state before each test case.
  void SetUp() override {
    g_mock_millis = UINT32_MAX - 5;
    g_mock_irq_high = false;
    board.radio = &radio;
    wrapper.begin();
  }
};

/// Verify radio wrapper rejects raw sends until the applied profile is confirmed.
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
    radio.completeTx();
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

/// Publish the noise floor on the loop after 64 idle samples.
TEST_F(RadioWrapperTest, CalibrationCompletesOnTheLoopAfter64IdleSamples) {
  wrapper.recvRaw(raw, sizeof(raw));
  for (int i = 0; i < 64; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.rssiProbes, 64U);
  EXPECT_EQ(wrapper.getNoiseFloor(), 0);
  wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -110);
}

/// Verify radio wrapper calibration continues across rejected samples and retune.
TEST_F(RadioWrapperTest, CalibrationContinuesAcrossRejectedSamplesAndRetune) {
  wrapper.recvRaw(raw, sizeof(raw));
  for (int i = 0; i < 65; ++i) wrapper.loop();
  ASSERT_EQ(wrapper.getNoiseFloor(), -110);

  wrapper.triggerNoiseFloorCalibrate(10);
  wrapper.rssi = -108;
  for (int i = 0; i < 16; ++i) wrapper.loop();
  wrapper.rssi = -95;
  for (int i = 0; i < 140; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.rssiProbes, 128U);
  EXPECT_EQ(wrapper.getNoiseFloor(), -110);

  wrapper.triggerNoiseFloorCalibrate(10);
  wrapper.setParams(869.618f, 62.5f, 8, 5);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isChannelActive());

  wrapper.rssi = -108;
  for (int i = 0; i < 49; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -108);
}

/// Keep the last estimate for interference checks while recovering from a low floor.
TEST_F(RadioWrapperTest, AgcResetKeepsFloorUntilFreshSamplesAreReady) {
  wrapper.recvRaw(raw, sizeof(raw));
  wrapper.rssi = -120;
  for (int i = 0; i < 65; ++i) wrapper.loop();
  ASSERT_EQ(wrapper.getNoiseFloor(), -120);
  wrapper.triggerNoiseFloorCalibrate(10);
  wrapper.resetAGC();
  wrapper.recvRaw(raw, sizeof(raw));
  wrapper.rssi = -100;
  EXPECT_TRUE(wrapper.isChannelActive());
  for (int i = 0; i < 64; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -120);
  wrapper.triggerNoiseFloorCalibrate(10);  // Don't discard a block awaiting its average.
  wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -100);
  EXPECT_FALSE(wrapper.isChannelActive());
  wrapper.triggerNoiseFloorCalibrate(10);
  wrapper.rssi = -80;
  for (int i = 0; i < 65; ++i) wrapper.loop();
  EXPECT_EQ(wrapper.getNoiseFloor(), -100);
}

/// Verify radio wrapper calibration defers to pending receive irq.
TEST_F(RadioWrapperTest, CalibrationDefersToPendingReceiveIrq) {
  radio.packetLength = 4;
  radio.completeOnRxStart = true;
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);

  wrapper.loop();
  EXPECT_EQ(wrapper.activityProbes, 0U);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.getPacketsRecv(), 1U);
}

/// Verify radio wrapper receive restart paces failures and recovers across clock wrap.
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

/// Verify radio wrapper completion during transmit start is preserved.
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

/// Verify radio wrapper retune preserves completed receive and applies latest request.
TEST_F(RadioWrapperTest, RetunePreservesCompletedReceiveAndAppliesLatestRequest) {
  radio.packetLength = 4;
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  for (bool inStandby : {false, true}) {
    const unsigned changes = wrapper.paramChanges;
    radio.completeInStandby = inStandby;
    if (!inStandby) radio.completeRx();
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

/// Score ordinary receptions with the configured spreading factor.
TEST_F(RadioWrapperTest, PacketScoreFollowsRadioSettings) {
  for (uint8_t sf : {8, 12}) {
    wrapper.setParams(915, 125, sf, 5);
    wrapper.recvRaw(raw, sizeof(raw));
    radio.packetLength = 4;
    radio.completeRx(true);
    ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
    EXPECT_FLOAT_EQ(wrapper.packetScore(-11, 4), wrapper.scoreAtSF(-11, sf, 4));
  }
}

/// A missed standby callback must preserve the frame and its receive profile.
TEST_F(RadioWrapperTest, MissedCompletionDuringRetuneStandbyKeepsOldProfile) {
  const LoRaProfile oldProfile{915, 125, 9, 5, 4};
  wrapper.configure(oldProfile, true);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  radio.packetLength = 4;
  radio.completeInStandby = true;
  radio.standbyCallback = false;

  wrapper.setParams(800.125f, 62.5f, oldProfile.sf + 2, 5);
  EXPECT_TRUE(wrapper.applyPending());
  EXPECT_FLOAT_EQ(wrapper.frequency, oldProfile.freq);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.getPacketsRecv(), 1U);
  EXPECT_EQ(wrapper.receivedAirtime(4), 4U * oldProfile.sf);
  EXPECT_EQ(wrapper.getEstAirtimeFor(4), 4U * (oldProfile.sf + 2));
  EXPECT_FLOAT_EQ(wrapper.packetScore(-11, 4), wrapper.scoreAtSF(-11, oldProfile.sf, 4));
  EXPECT_FLOAT_EQ(wrapper.completedProfile().freq, oldProfile.freq);
  EXPECT_EQ(wrapper.completedProfile().sf, oldProfile.sf);
  EXPECT_FLOAT_EQ(wrapper.receptionScore(-11, 4), wrapper.scoreAtSF(-11, oldProfile.sf, 4));
  EXPECT_FLOAT_EQ(wrapper.frequency, 800.125f);
  radio.onPacket();  // A delayed callback must not replay the frame.
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getPacketsRecv(), 1U);
  EXPECT_EQ(radio.txStarts, 0U);
}

/// Read a frame completed during the activity query before resetting the radio.
TEST_F(RadioWrapperTest, MissedCompletionDuringAgcProbeSurvives) {
  wrapper.configure({915, 125, 9, 5, 4}, true);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  radio.packetLength = 4;
  wrapper.completeRxOnActivityProbe = true;
  const auto sleeps = radio.sleeps;
  wrapper.resetAGC();
  EXPECT_EQ(radio.sleeps, sleeps);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(radio.txStarts, 0U);
}

/// Verify radio wrapper retune waits for transmission and applies latest request.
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
  radio.completeTx();
  ASSERT_TRUE(wrapper.isSendComplete());
  wrapper.onSendFinished();
  EXPECT_EQ(wrapper.paramChanges, 1U);
  EXPECT_FLOAT_EQ(wrapper.frequency, 869.618f);
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), 8U * MAX_TRANS_UNIT);
  EXPECT_EQ(radio.airtimeCalls, 2U);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isInRecvMode());
}

/// A missing CAD interrupt across rollover must return busy and rearm RX.
TEST_F(RadioWrapperTest, MissingCadIrqReturnsToReception) {
  wrapper.configure({915, 7.8f, 12, 5, 4}, true);
  wrapper.recvRaw(raw, sizeof(raw));
  wrapper.setCADEnabled(true);
  radio.cadCompletes = false;
  const uint32_t before = millis();
  EXPECT_TRUE(wrapper.isReceiving());
  const uint32_t elapsed = millis() - before;
  EXPECT_GT(elapsed, 4 * 525U);
  EXPECT_LT(elapsed, 5000U);
  ASSERT_TRUE(wrapper.isInRecvMode());
  radio.packetLength = 4;
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  radio.cadCompletes = true;
  EXPECT_FALSE(wrapper.isReceiving());
  EXPECT_EQ(millis() - before, elapsed);
}

/// Verify radio wrapper maximum airtime cache preserves per length estimates and CAD.
TEST_F(RadioWrapperTest, MaximumAirtimeCachePreservesPerLengthEstimatesAndCad) {
  wrapper.configure({915, 125, 9, 5, 4}, true);
  radio.airtimePerByteUs = 1000;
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

/// An estimate must cover the entire frame when its airtime is between ticks.
TEST_F(RadioWrapperTest, AirtimeEstimateRoundsUpToTheNextMillisecond) {
  wrapper.configure({915, 125, 9, 5, 4}, true);
  radio.airtimePerByteUs = 1001;
  EXPECT_EQ(wrapper.getEstAirtimeFor(3), 4U);
}

/// Verify radio wrapper completion before activation is local and keeps its airtime.
TEST_F(RadioWrapperTest, CompletionBeforeActivationIsLocalAndKeepsItsAirtime) {
  LoRaProfile p{800, 125, 7, 5, 4};
  wrapper.configure(p, false);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx();
  ASSERT_TRUE(wrapper.authorize(p));
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_TRUE(wrapper.localCompletionOnly());
  EXPECT_TRUE(wrapper.txGranted());

  radio.completeRx();
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
  radio.completeRx();
  wrapper.setParams(800, 125, 10, 5);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_TRUE(wrapper.localCompletionOnly());
  EXPECT_EQ(wrapper.receivedAirtime(4), 28U);
  EXPECT_EQ(wrapper.getEstAirtimeFor(4), 40U);
}

/// Verify radio wrapper maximum airtime cache retries after radio lib error.
TEST_F(RadioWrapperTest, MaximumAirtimeCacheRetriesAfterRadioLibError) {
  radio.airtimeError = -20;
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), 0U);
  radio.airtimeError = RADIOLIB_ERR_NONE;
  EXPECT_EQ(wrapper.getEstAirtimeFor(MAX_TRANS_UNIT), MAX_TRANS_UNIT);
  EXPECT_EQ(radio.airtimeCalls, 2U);
}

/// Preserve an ordinary RadioLib receive estimate and bound unusable estimates by the frame size.
TEST_F(RadioWrapperTest, ReceiveDeadlineCoversTheLongestFrameWhenEstimationFails) {
  const auto ordinary = wrapper.calcMaxPacketMillis(7, 62.5f, 5, 32);
  EXPECT_EQ(ordinary.preambleMillis, 91U);
  EXPECT_EQ(ordinary.payloadMillis, 264U);

  radio.airtimePerByteUs = 0;
  EXPECT_EQ(wrapper.calcMaxPacketMillis(12, 7.8f, 5, 16).payloadMillis, 218454U);
  radio.airtimePerByteUs = 1;
  EXPECT_EQ(wrapper.calcMaxPacketMillis(12, 41.7f, 5, 16).payloadMillis, 40895U);
  radio.airtimePerByteUs = INT32_MAX / MAX_TRANS_UNIT;
  EXPECT_EQ(wrapper.calcMaxPacketMillis(12, 62.5f, 5, 16).payloadMillis, 27263U);
  radio.airtimeError = -20;
  EXPECT_EQ(wrapper.calcMaxPacketMillis(12, 7.8f, 5, 16).payloadMillis, 218454U);
  EXPECT_EQ(wrapper.calcMaxPacketMillis(12, 62.5f, 8, 16).payloadMillis, 27263U);
}

/// Verify radio wrapper receive requires CRC.
TEST_F(RadioWrapperTest, ReceiveRequiresCrc) {
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  wrapper.hasCRC = false;
  radio.completeRx();

  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getPacketsRecvErrors(), 1U);
  EXPECT_TRUE(wrapper.isInRecvMode());
}

/// Verify radio wrapper many failed rearms recover without transmit.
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
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(radio.txStarts, 0U);
  EXPECT_EQ(wrapper.getFailedRecoveries(), 300U);
  EXPECT_EQ(wrapper.getRecoveries(), 1U);
}
/// Recover a missed completion edge from the asserted DIO pin without sending.
TEST_F(RadioWrapperTest, LostCompletionIrqRecoversFromAssertedPin) {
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
  radio.completeRx(false);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.getPacketsRecv(), 1U);
  EXPECT_TRUE(wrapper.localCompletionOnly());
  EXPECT_EQ(radio.txStarts, 0U);
}
/// Keep relay eligibility when an authorized receive callback is lost.
TEST_F(RadioWrapperTest, LostCallbackRetainsAuthorizedRelayAndReplyEligibility) {
  LoRaProfile p{800, 125, 8, 5, 4};
  wrapper.configure(p, true);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx(false);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
  EXPECT_TRUE(wrapper.txAllowed());
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getPacketsRecv(), 1U);
}

/// Recover repeated missed callbacks and reject one delayed callback after rearming.
TEST_F(RadioWrapperTest, PersistentLossAndLateCallbackDoNotDuplicateFrames) {
  LoRaProfile p{800, 125, 8, 5, 4};
  wrapper.configure(p, true);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  for (unsigned i = 0; i < 20; ++i) {
    radio.completeRx(false);
    ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
    EXPECT_FALSE(wrapper.localCompletionOnly());
    EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  }
  radio.onPacket();  // A callback delayed beyond the previous read.
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getPacketsRecv(), 20U);
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.getPacketsRecv(), 21U);
  EXPECT_FALSE(wrapper.localCompletionOnly());
}

/// Keep an unreported completion through a same-profile retune and gain reset.
TEST_F(RadioWrapperTest, RetuneAndGainResetPreserveMissedCompletion) {
  LoRaProfile p{800, 125, 8, 5, 4};
  wrapper.configure(p, true);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx(false);
  const auto sleeps = radio.sleeps;
  wrapper.resetAGC();
  wrapper.setParams(p.freq, p.bw, p.sf, p.cr);
  EXPECT_EQ(radio.sleeps, sleeps);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
  EXPECT_TRUE(wrapper.txAllowed());

  radio.completeRx(false);
  wrapper.setParams(p.freq, p.bw, 10, p.cr);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_TRUE(wrapper.localCompletionOnly());
  EXPECT_EQ(wrapper.receivedAirtime(4), 32U);
  EXPECT_EQ(wrapper.getEstAirtimeFor(4), 40U);
}

/// A header recovery must read an already completed frame before rearming.
TEST_F(RadioWrapperTest, HeaderRecoveryPreservesMissedCompletion) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx(false);
  wrapper.headerError();
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
  EXPECT_EQ(wrapper.getPacketsRecvErrors(), 0U);
}

/// Shared wrapper recovery keeps a frame finishing in standby when its callback is missed.
TEST_F(RadioWrapperTest, MissedCompletionDuringHeaderRecoveryStandbySurvives) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  radio.packetLength = 4;
  radio.completeInStandby = true;
  radio.standbyCallback = false;
  wrapper.headerError();
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getPacketsRecv(), 1U);
  EXPECT_EQ(wrapper.getPacketsRecvErrors(), 0U);
  EXPECT_EQ(radio.txStarts, 0U);
}

/// Keep an ambiguous pre-authorization frame local and recover on the next arm.
TEST_F(RadioWrapperTest, MissedCallbackBeforeAuthorizationCannotGainPermission) {
  LoRaProfile p{800, 125, 8, 5, 4};
  wrapper.configure(p, false);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx(false);
  ASSERT_TRUE(wrapper.authorize(p));
  radio.onPacket();  // The completion callback arrives after authorization.
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_TRUE(wrapper.localCompletionOnly());
  radio.completeRx(false);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
  wrapper.disableTx();
  radio.completeRx(false);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_TRUE(wrapper.localCompletionOnly());
}

/// A new callback after authorization still permits the first received reply.
TEST_F(RadioWrapperTest, CallbackAfterAuthorizationKeepsFirstReplyEligible) {
  LoRaProfile p{800, 125, 8, 5, 4};
  wrapper.configure(p, false);
  wrapper.recvRaw(raw, sizeof(raw));
  ASSERT_TRUE(wrapper.authorize(p));
  radio.packetLength = 4;
  radio.completeRx();
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
}

/// A missed completion must make the channel busy before a queued send begins.
TEST_F(RadioWrapperTest, MissedCompletionBlocksAnOverlappingSend) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx(false);
  EXPECT_TRUE(wrapper.isReceiving());
  EXPECT_FALSE(wrapper.startSendRaw(raw, sizeof(raw)));
  EXPECT_EQ(radio.txStarts, 0U);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
}

/// A frame arriving after the busy check must survive the final send guard.
TEST_F(RadioWrapperTest, CompletionAfterBusyCheckSurvivesSendAttempt) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_FALSE(wrapper.isReceiving());
  radio.packetLength = 4;
  radio.completeRx(false);
  EXPECT_FALSE(wrapper.startSendRaw(raw, sizeof(raw)));
  EXPECT_EQ(radio.txStarts, 0U);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
}

/// A frame completing during TX indicator setup must not be overwritten.
TEST_F(RadioWrapperTest, CompletionDuringBoardTransmitHookSurvives) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  board.completeRxOnBeforeTransmit = true;
  EXPECT_FALSE(wrapper.startSendRaw(raw, sizeof(raw)));
  EXPECT_EQ(board.beforeTransmit, 1U);
  EXPECT_EQ(board.afterTransmit, 1U);
  EXPECT_EQ(radio.txStarts, 0U);
  ASSERT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
}

/// Finish a send from TX_DONE after its callback is lost, and count it once.
TEST_F(RadioWrapperTest, MissedTransmitCallbackFinishesOnce) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  ASSERT_TRUE(wrapper.startSendRaw(raw, sizeof(raw)));
  radio.completeTx(false);
  ASSERT_TRUE(wrapper.isSendComplete());
  EXPECT_FALSE(wrapper.isSendComplete());
  wrapper.onSendFinished();
  EXPECT_EQ(wrapper.getPacketsSent(), 1U);
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isInRecvMode());
}

/// A failed transmit start returns to receive mode without a completion callback.
TEST_F(RadioWrapperTest, FailedTransmitStartReturnsToReception) {
  wrapper.configure({800, 125, 8, 5, 4}, true);
  radio.txError = -10;
  EXPECT_FALSE(wrapper.startSendRaw(raw, sizeof(raw)));
  EXPECT_FALSE(wrapper.isSendComplete());
  wrapper.recvRaw(raw, sizeof(raw));
  EXPECT_TRUE(wrapper.isInRecvMode());
  radio.packetLength = 4;
  radio.completeRx(false);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_FALSE(wrapper.localCompletionOnly());
}

/// Run a recovered flood through dispatcher reply, relay and completion paths.
TEST(RadioWrapper, RecoveredFloodUsesNormalDispatcherHandling) {
  g_mock_millis = 1000;
  g_mock_irq_high = false;
  PhysicalLayer radio;
  FakeBoard board;
  FakeWrapper wrapper(radio, board);
  RadioClock clock;
  StaticPoolPacketManager pool(4);
  RadioDispatcher dispatcher(wrapper, clock, pool);
  dispatcher.begin();
  wrapper.configure({800, 125, 8, 5, 4}, true);
  wrapper.recvRaw(radio.packetData, sizeof(radio.packetData));
  const uint8_t frame[] = {ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT), 0, 42};
  memcpy(radio.packetData, frame, sizeof(frame));
  radio.packetLength = sizeof(frame);
  radio.completeInStandby = true;
  radio.standbyCallback = false;
  wrapper.setParams(800, 125, 8, 5);
  dispatcher.loop();
  EXPECT_EQ(dispatcher.received, 1U);
  EXPECT_TRUE(dispatcher.permittedInHandler);
  EXPECT_EQ(dispatcher.replies, 1U);
  EXPECT_EQ(pool.getOutboundTotal() + radio.txStarts, 2U);
  for (int i = 0; i < 4; ++i) {
    if (radio.txDone == false && radio.txStarts > dispatcher.completedSends) radio.completeTx(false);
    ++g_mock_millis;
    dispatcher.loop();
  }
  EXPECT_EQ(radio.txStarts, 2U);
  EXPECT_EQ(dispatcher.completedSends, 2U);
  EXPECT_EQ(pool.getOutboundTotal(), 0);
}

/// Preserve both the received frame and a queued send when completion is late.
TEST(RadioWrapper, CompletionDuringSendSelectionRetainsQueuedWork) {
  g_mock_millis = 1000;
  g_mock_irq_high = false;
  PhysicalLayer radio;
  FakeBoard board;
  FakeWrapper wrapper(radio, board);
  RadioClock clock;
  StaticPoolPacketManager pool(5);
  RadioDispatcher dispatcher(wrapper, clock, pool);
  dispatcher.begin();
  wrapper.configure({800, 125, 8, 5, 4}, true);
  wrapper.recvRaw(radio.packetData, sizeof(radio.packetData));

  auto* queued = dispatcher.obtainNewPacket();
  ASSERT_NE(queued, nullptr);
  queued->header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
  queued->payload_len = 1;
  queued->payload[0] = 7;
  dispatcher.sendPacket(queued, 7);
  const uint8_t frame[] = {ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT), 0, 42};
  memcpy(radio.packetData, frame, sizeof(frame));
  radio.packetLength = sizeof(frame);
  wrapper.completeRxOnPacketEstimate = true;

  ++g_mock_millis;
  dispatcher.loop();
  EXPECT_EQ(radio.txStarts, 0U);
  EXPECT_EQ(dispatcher.failedSends, 0U);
  EXPECT_EQ(pool.getOutboundTotal(), 1);
  EXPECT_FALSE(wrapper.completeRxOnPacketEstimate);
  EXPECT_TRUE(radio.rxDone);
  EXPECT_TRUE(wrapper.isInRecvMode());

  ++g_mock_millis;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.received, 1U);
  EXPECT_EQ(dispatcher.replies, 1U);
  EXPECT_EQ(pool.getOutboundTotal() + radio.txStarts, 3U);

  g_mock_millis += 201;
  for (int i = 0; i < 8 && dispatcher.completedSends < 3; ++i) {
    if (radio.txStarts > dispatcher.completedSends && !radio.txDone) radio.completeTx(false);
    ++g_mock_millis;
    dispatcher.loop();
  }
  EXPECT_EQ(radio.txStarts, 3U);
  EXPECT_EQ(dispatcher.completedSends, 3U);
  EXPECT_EQ(dispatcher.failedSends, 0U);
  EXPECT_EQ(pool.getOutboundTotal(), 0);
  EXPECT_EQ(radio.sentLastByte[0], 0xAC);
  EXPECT_EQ(radio.sentLastByte[1], 42);
  EXPECT_EQ(radio.sentLastByte[2], 7);
}

/// A lost transmit completion with no asserted DIO expires and rearms receive.
TEST(RadioWrapper, TransmitTimeoutCannotStallReceiver) {
  g_mock_millis = 1000;
  g_mock_irq_high = false;
  PhysicalLayer radio;
  FakeBoard board;
  FakeWrapper wrapper(radio, board);
  RadioClock clock;
  StaticPoolPacketManager pool(2);
  RadioDispatcher dispatcher(wrapper, clock, pool);
  dispatcher.begin();
  wrapper.configure({800, 125, 8, 5, 4}, true);
  auto* packet = dispatcher.obtainNewPacket();
  ASSERT_NE(packet, nullptr);
  packet->header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
  packet->payload_len = 1;
  packet->payload[0] = 42;
  const auto airtime = wrapper.getEstAirtimeFor(packet->getRawLength());
  const auto budget = dispatcher.getRemainingTxBudget();
  ASSERT_GT(airtime, 0U);
  dispatcher.sendPacket(packet, 0);
  ++g_mock_millis;
  dispatcher.loop();
  ASSERT_EQ(radio.txStarts, 1U);
  radio.onPacket();  // A stale callback without TX_DONE cannot complete the send.
  ++g_mock_millis;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.completedSends, 0U);
  g_mock_millis += 1000;
  dispatcher.loop();
  EXPECT_EQ(dispatcher.failedSends, 1U);
  EXPECT_EQ(dispatcher.getTotalAirTime(), airtime);
  EXPECT_EQ(dispatcher.getRemainingTxBudget(), budget - airtime);
  EXPECT_TRUE(wrapper.isInRecvMode());
  EXPECT_EQ(pool.getFreeCount(), 2);
  radio.packetLength = 3;
  radio.onPacket();  // The old callback arrives after the timeout and rearm.
  dispatcher.loop();
  EXPECT_EQ(dispatcher.received, 0U);
  EXPECT_EQ(radio.txStarts, 1U);
}
/// Verify radio wrapper AGC reset rearms and receives without transmit.
TEST_F(RadioWrapperTest, AgcResetRearmsAndReceivesWithoutTransmit) {
  wrapper.configure({800, 125, 8, 5, 4}, false);
  wrapper.recvRaw(raw, sizeof(raw));
  wrapper.resetAGC();
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(radio.txStarts, 0U);
  EXPECT_EQ(wrapper.getRecoveries(), 0U);
}

/// Verify radio wrapper receiver health counts only complete CRC checked reads.
TEST_F(RadioWrapperTest, ReceiverHealthCountsOnlyCompleteCrcCheckedReads) {
  char reply[80];
  wrapper.formatReceiverHealth(reply, sizeof(reply));
  EXPECT_NE(strstr(reply, "rx:0 age_s:never rec:0 last:none fail:0"), nullptr);
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.readError = -20;
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getValidReceptions(), 0U);
  radio.readError = RADIOLIB_ERR_NONE;
  wrapper.hasCRC = false;
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getValidReceptions(), 0U);
  wrapper.hasCRC = true;
  radio.packetLength = sizeof(raw) + 1;
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), int(sizeof(raw)));
  EXPECT_EQ(wrapper.getValidReceptions(), 0U);
  radio.packetLength = 4;
  radio.completeRx();
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 4);
  EXPECT_EQ(wrapper.recvRaw(raw, sizeof(raw)), 0);
  EXPECT_EQ(wrapper.getValidReceptions(), 1U);
  EXPECT_EQ(wrapper.getFailedRecoveries(), 0U);
  wrapper.formatReceiverHealth(reply, sizeof(reply));
  EXPECT_NE(strstr(reply, "rx:1 age_s:0"), nullptr);
  EXPECT_EQ(radio.txStarts, 0U);
}

/// Verify radio wrapper receiver health distinguishes failed and successful recovery.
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

/// Verify radio wrapper receiver age uses wide monotonic time without idle work.
TEST_F(RadioWrapperTest, ReceiverAgeUsesWideMonotonicTimeWithoutIdleWork) {
  g_mock_millis = 1000;
  wrapper.recvRaw(raw, sizeof(raw));
  radio.packetLength = 4;
  radio.completeRx();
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

/// Run receive recovery and radio permission checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
