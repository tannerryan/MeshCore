#include <gtest/gtest.h>

#include <cstddef>
#include <queue>
#include <vector>

#include "KissModem.h"

static constexpr int TEST_TX_AVAILABLE_BYTES = 4096;
static constexpr size_t TEST_DEFAULT_MAX_WRITE_CHUNK = SIZE_MAX;
static constexpr size_t TEST_PARTIAL_WRITE_CHUNK = 2;
static constexpr int TEST_PARTIAL_WRITE_FLUSH_LOOPS = 3;
static constexpr uint8_t TEST_SNR = 8;
static constexpr uint8_t TEST_RSSI = 200;

/// KISS stream with controllable partial writes and backpressure.
class BlockingStream : public Stream {
public:
  /// Queue input bytes for a simulated host transport.
  void pushRx(const std::vector<uint8_t>& bytes) {
    for (uint8_t b : bytes) {
      _rx.push(b);
    }
  }

  /// Enable or disable simulated output backpressure.
  void setBlockWrites(bool blocked) {
    _block_writes = blocked;
  }

  /// Return the count of accepted output writes.
  size_t writesCount() const {
    return _writes.size();
  }

  /// Copy the bytes accepted by simulated output.
  std::vector<uint8_t> writesSnapshot() const {
    return _writes;
  }

  /// Return writable capacity of the simulated output stream.
  int availableForWrite() override {
    return _block_writes ? 0 : TEST_TX_AVAILABLE_BYTES;
  }

  /// Limit bytes accepted by each simulated write.
  void setMaxWriteChunk(size_t chunk) {
    _max_write_chunk = chunk;
  }

  /// Write bytes to the simulated output stream.
  size_t write(const uint8_t* buffer, size_t size) override {
    if (_block_writes) {
      ADD_FAILURE() << "Write attempted with no available output capacity";
      return 0;
    }
    const size_t chunk = (size < _max_write_chunk) ? size : _max_write_chunk;
    for (size_t i = 0; i < chunk; i++) {
      _writes.push_back(buffer[i]);
    }
    return chunk;
  }

  /// Write bytes to the simulated output stream.
  size_t write(uint8_t b) override {
    return write(&b, 1);
  }

  /// Return unread bytes from the simulated input stream.
  int available() override {
    return static_cast<int>(_rx.size());
  }

  /// Read one byte from the simulated input stream.
  int read() override {
    if (_rx.empty()) {
      return -1;
    }
    int b = _rx.front();
    _rx.pop();
    return b;
  }

private:
  std::queue<uint8_t> _rx;
  std::vector<uint8_t> _writes;
  bool _block_writes = false;
  size_t _max_write_chunk = TEST_DEFAULT_MAX_WRITE_CHUNK;
};

/// Deterministic random source for KISS send tests.
class FakeRNG : public mesh::RNG {
public:
  /// Fill the test buffer with deterministic random bytes.
  void random(uint8_t* dest, size_t sz) override {
    for (size_t i = 0; i < sz; i++) {
      dest[i] = 0;
    }
  }
};

/// Radio double that records KISS driver sends.
class FakeRadio : public mesh::Radio {
public:
  /// Return the configured receive activity state.
  bool isReceiving() override { return false; }
  /// Return estimated airtime for the requested length.
  uint32_t getEstAirtimeFor(uint16_t) override { return 10; }
  /// Record a driver send and return the configured result.
  bool startSendRaw(const uint8_t*, uint16_t) override {
    _start_send_count++;
    return _start_send_result && !rxAtStart;
  }
  /// Simulate a completion first latched by the transmit guard.
  bool hasPendingReceive() const override { return rxAtStart && _start_send_count; }
  bool rxAtStart = false;
  /// Report whether the simulated send completed.
  bool isSendComplete() override { return _send_complete; }
  /// Record send completion in the radio double.
  void onSendFinished() override { _send_finished_count++; }
  /// Return the configured noise floor.
  int16_t getNoiseFloor() override { return -120; }

  /// Set the radio send result for the next fixture operation.
  void setStartSendResult(bool result) { _start_send_result = result; }
  /// Set the simulated transmit completion state.
  void setSendComplete(bool complete) { _send_complete = complete; }
  /// Return how many driver send calls were made.
  int startSendCount() const { return _start_send_count; }
  /// Return how many driver send completions were observed.
  int sendFinishedCount() const { return _send_finished_count; }

private:
  bool _start_send_result = true;
  bool _send_complete = true;
  int _start_send_count = 0;
  int _send_finished_count = 0;
};

/// Inert board double for KISS transport tests.
class FakeBoard : public mesh::MainBoard {
public:
  /// Return the fixture battery voltage in millivolts.
  uint16_t getBattMilliVolts() override { return 4200; }
  /// Return the fixture MCU temperature.
  float getMCUTemperature() override { return 24.0f; }
  /// Return the synthetic board manufacturer.
  const char* getManufacturerName() override { return "test-board"; }
  /// Record whether the complete reply reached the stream before reboot.
  void reboot() override { bytesAtReboot = stream->writesCount(); }
  BlockingStream* stream = nullptr;
  size_t bytesAtReboot = 0;
};

/// Inert sensor double for KISS transport tests.
class FakeSensors : public SensorManager {
public:
  /// Return the fixture sensor response.
  bool querySensors(uint8_t, CayenneLPP&) override { return false; }
};

/// Fixture for KISS TX permission and output backpressure.
class KissModemFixture : public ::testing::Test {
protected:
  BlockingStream serial;
  mesh::LocalIdentity identity;
  FakeRNG rng;
  FakeRadio radio;
  FakeBoard board;
  FakeSensors sensors;
  KissModem modem;

  /// Connect KISS modem backpressure test doubles.
  KissModemFixture()
    : modem(serial, identity, rng, radio, board, sensors) {
    board.stream = &serial;
    modem.begin();
  }

  /// Encode a KISS data frame for the fixture.
  static std::vector<uint8_t> dataFrame(const std::vector<uint8_t>& packet) {
    std::vector<uint8_t> frame = {KISS_FEND, KISS_CMD_DATA};
    frame.insert(frame.end(), packet.begin(), packet.end());
    frame.push_back(KISS_FEND);
    return frame;
  }

  /// Drive the modem until a radio send begins.
  void advanceToTxSending() {
    modem.loop();
    modem.loop();
    delay((uint32_t)KISS_DEFAULT_TXDELAY * 10);
    modem.loop();
  }
};

/// A completed RX defers the pending transmit without reporting a failed TxDone.
TEST_F(KissModemFixture, ReceiveAtTxStartPreservesSlot) {
  radio.rxAtStart = true;
  serial.pushRx(dataFrame({1}));
  advanceToTxSending();
  ASSERT_EQ(radio.startSendCount(), 1);
  radio.rxAtStart = false;
  modem.loop();
  EXPECT_TRUE(modem.isActuallyTransmitting());
  EXPECT_EQ(serial.writesCount(), 0U);
}

/// Reboot only after the software queue has handed off the complete reply.
TEST_F(KissModemFixture, RebootDrainsShortWrites) {
  serial.setMaxWriteChunk(1);
  serial.pushRx({KISS_FEND, KISS_CMD_SETHARDWARE, HW_CMD_REBOOT, KISS_FEND});
  modem.loop();
  EXPECT_EQ(board.bytesAtReboot, 4U);
}

/// Flush exactly one framed ping reply when output resumes.
TEST_F(KissModemFixture, PingResponseShouldNotStallLoopUnderTxBackpressure) {
  serial.setBlockWrites(true);
  serial.pushRx({KISS_FEND, KISS_CMD_SETHARDWARE, HW_CMD_PING, KISS_FEND});

  modem.loop();
  EXPECT_EQ(serial.writesCount(), 0U);
  serial.setBlockWrites(false);
  modem.loop();
  const std::vector<uint8_t> expected = {KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP(HW_CMD_PING), KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

TEST_F(KissModemFixture, PingResponseKeepsStandardKissFraming) {
  serial.pushRx({KISS_FEND, KISS_CMD_SETHARDWARE, HW_CMD_PING, KISS_FEND});
  modem.loop();

  const std::vector<uint8_t> expected = {KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP(HW_CMD_PING), KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

TEST_F(KissModemFixture, HostInputBudgetLeavesTimeForTransmitCompletion) {
  serial.pushRx(dataFrame({0x01}));
  advanceToTxSending();
  ASSERT_EQ(radio.startSendCount(), 1);

  serial.pushRx(std::vector<uint8_t>(4096, 0));
  modem.loop();

  EXPECT_GT(serial.available(), 0);
  EXPECT_LT(serial.available(), 4096);
  EXPECT_EQ(radio.sendFinishedCount(), 1);
}

TEST_F(KissModemFixture, HostFrameContinuesAcrossInputBudgetBoundary) {
  std::vector<uint8_t> input(254, 0);
  input.insert(input.end(), {KISS_FEND, KISS_CMD_SETHARDWARE, HW_CMD_PING, KISS_FEND});
  serial.pushRx(input);

  modem.loop();
  EXPECT_EQ(serial.writesCount(), 0U);
  modem.loop();

  const std::vector<uint8_t> expected = {KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP(HW_CMD_PING), KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

TEST_F(KissModemFixture, PingResponseKeepsFramingWithPartialBulkWrites) {
  serial.setMaxWriteChunk(TEST_PARTIAL_WRITE_CHUNK);
  serial.pushRx({KISS_FEND, KISS_CMD_SETHARDWARE, HW_CMD_PING, KISS_FEND});
  for (int i = 0; i < TEST_PARTIAL_WRITE_FLUSH_LOOPS; i++) {
    modem.loop();
  }

  const std::vector<uint8_t> expected = {KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP(HW_CMD_PING), KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

TEST_F(KissModemFixture, PacketAndMetaAreQueuedTogetherUnderBackpressure) {
  static constexpr uint8_t TEST_PACKET[] = {0x01, 0x02, 0x03};

  serial.setBlockWrites(true);
  modem.onPacketReceived((int8_t)TEST_SNR, (int8_t)TEST_RSSI, TEST_PACKET, sizeof(TEST_PACKET));
  serial.setBlockWrites(false);
  modem.loop();
  modem.loop();

  const std::vector<uint8_t> expected = {
      KISS_FEND, KISS_CMD_DATA, TEST_PACKET[0], TEST_PACKET[1], TEST_PACKET[2], KISS_FEND,
      KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP_RX_META, TEST_SNR, TEST_RSSI, KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

TEST_F(KissModemFixture, RadioTxCompletionAdvancesWhileHostOutputIsBackedUp) {
  serial.pushRx(dataFrame({0x42}));
  advanceToTxSending();
  ASSERT_EQ(radio.startSendCount(), 1);

  serial.setBlockWrites(true);
  modem.loop();
  EXPECT_EQ(radio.sendFinishedCount(), 1);
  EXPECT_TRUE(modem.isTxBusy());

  serial.setBlockWrites(false);
  modem.loop();

  const std::vector<uint8_t> expected = {KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP_TX_DONE, 0x01, KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
  EXPECT_FALSE(modem.isTxBusy());
}

TEST_F(KissModemFixture, QueueFullReportsBusyWithoutDroppingQueuedFrames) {
  static constexpr uint8_t TEST_PACKET_ONE[] = {0x11, 0x12};
  static constexpr uint8_t TEST_PACKET_TWO[] = {0x21, 0x22};

  serial.setBlockWrites(true);
  modem.onPacketReceived((int8_t)TEST_SNR, (int8_t)TEST_RSSI, TEST_PACKET_ONE, sizeof(TEST_PACKET_ONE));
  modem.onPacketReceived((int8_t)TEST_SNR, (int8_t)TEST_RSSI, TEST_PACKET_TWO, sizeof(TEST_PACKET_TWO));
  serial.setBlockWrites(false);
  modem.loop();

  const std::vector<uint8_t> expected = {
      KISS_FEND, KISS_CMD_DATA, TEST_PACKET_ONE[0], TEST_PACKET_ONE[1], KISS_FEND,
      KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP_RX_META, TEST_SNR, TEST_RSSI, KISS_FEND,
      KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP_ERROR, HW_ERR_TX_BUSY, KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

TEST_F(KissModemFixture, QueuedEncoderEscapesKissSpecialBytes) {
  static constexpr uint8_t TEST_PACKET[] = {KISS_FEND, KISS_FESC, 0x01};

  modem.onPacketReceived((int8_t)TEST_SNR, (int8_t)TEST_RSSI, TEST_PACKET, sizeof(TEST_PACKET));

  const std::vector<uint8_t> expected = {
      KISS_FEND, KISS_CMD_DATA, KISS_FESC, KISS_TFEND, KISS_FESC, KISS_TFESC, 0x01, KISS_FEND,
      KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP_RX_META, TEST_SNR, TEST_RSSI, KISS_FEND};
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

TEST_F(KissModemFixture, MaxPacketWorstCaseEscapingFitsQueuedFrame) {
  std::vector<uint8_t> packet(KISS_MAX_PACKET_SIZE, KISS_FEND);
  std::vector<uint8_t> expected = {KISS_FEND, KISS_CMD_DATA};
  for (size_t i = 0; i < packet.size(); i++) {
    expected.push_back(KISS_FESC);
    expected.push_back(KISS_TFEND);
  }
  expected.push_back(KISS_FEND);
  expected.insert(expected.end(), {KISS_FEND, KISS_CMD_SETHARDWARE, HW_RESP_RX_META, TEST_SNR, TEST_RSSI, KISS_FEND});

  modem.onPacketReceived((int8_t)TEST_SNR, (int8_t)TEST_RSSI, packet.data(), packet.size());
  EXPECT_EQ(serial.writesSnapshot(), expected);
}

/// Run KISS framing and backpressure checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
