#include <algorithm>
#include <deque>
#include <vector>
#include <gtest/gtest.h>

#include "helpers/MultiSerialInterface.h"
#include "helpers/ArduinoSerialInterface.h"
#include "helpers/TcpSerialInterface.h"

namespace {

TEST(CompanionTransport, FinalUsbReplyDrainsOnceOrTimesOutWithoutReadingAnotherCommand) {
  struct Port : Stream {
    std::deque<uint8_t> input{'<', 1, 0, 66, '<', 1, 0, 66};
    std::vector<uint8_t> output;
    bool stalled = false;
    unsigned calls = 0;
    int available() override { return input.size(); }
    int read() override { auto b = input.front(); input.pop_front(); return b; }
    size_t write(const uint8_t* bytes, size_t) override {
      if (++calls == 1 || (stalled && calls > 2)) return 0;
      output.push_back(bytes[0]);
      return 1;
    }
  };
  for (bool stalled : {false, true}) {
    Port port;
    port.stalled = stalled;
    ArduinoSerialInterface usb;
    usb.begin(port);
    MultiSerialInterface serial;
    ASSERT_TRUE(serial.addInterface(InterfaceType::USB, &usb));
    serial.enable();
    uint8_t frame[MAX_FRAME_SIZE];
    ASSERT_EQ(serial.checkRecvFrame(frame), 1U);
    const uint8_t reply[] = {29, 'O', 'K'};
    const auto start = millis();
    EXPECT_EQ(serial.writeFinalUsbFrame(reply, sizeof(reply)), !stalled);
    EXPECT_LE(millis() - start, 250U);
    EXPECT_EQ(port.input.size(), 4U);
    std::vector<uint8_t> expected{'>', 3, 0, 29, 'O', 'K'};
    if (stalled) expected.resize(1);
    EXPECT_EQ(port.output, expected);
  }
}

TEST(CompanionTransport, UsbResumesPartialFramesBeforeAcceptingTheNextCommand) {
  /// Synthetic port used by the companion transport test.
  struct Port : Stream {
    std::vector<uint8_t> output;
    size_t limit = 0;
    const char* input = "<\1\0!";
    /// Return unread bytes from the simulated input stream.
    int available() override { return 1; }
    /// Read one byte from the simulated input stream.
    int read() override { return *input++; }
    /// Write bytes to the simulated output stream.
    size_t write(const uint8_t* bytes, size_t size) override {
      const size_t count = std::min(limit, size);
      output.insert(output.end(), bytes, bytes + count);
      limit -= count;
      return count;
    }
  };

  const uint8_t message[] = {1, 2, 3};
  for (size_t split = 0; split < 6; ++split) {
    Port port;
    ArduinoSerialInterface usb;
    usb.begin(port);
    usb.enable();
    port.limit = split;
    if (!split) {
      EXPECT_EQ(usb.writeFrame(message, 3), 0U);
      EXPECT_FALSE(usb.isWriteBusy());
      port.limit = 1;
    }
    ASSERT_EQ(usb.writeFrame(message, 3), 3U);
    ASSERT_TRUE(usb.isWriteBusy());
    EXPECT_EQ(usb.writeFrame(message, 3), 0U);
    uint8_t frame[MAX_FRAME_SIZE];
    EXPECT_EQ(usb.checkRecvFrame(frame), 0U);
    while (port.output.size() < 5) {
      const auto previous = port.output.size();
      port.limit = 1;
      EXPECT_EQ(usb.checkRecvFrame(frame), 0U);
      ASSERT_EQ(port.output.size(), previous + 1);
    }
    port.limit = 1;
    ASSERT_EQ(usb.checkRecvFrame(frame), 1U);
    EXPECT_EQ(frame[0], '!');
    EXPECT_FALSE(usb.isWriteBusy());
    EXPECT_EQ(port.output, (std::vector<uint8_t>{'>', 3, 0, 1, 2, 3}));
  }
}

TEST(CompanionTransport, UsbDrainsOversizedFrameAcrossPolls) {
  /// Synthetic port used by the companion transport test.
  struct Port : Stream {
    std::deque<uint8_t> bytes;
    /// Return unread bytes from the simulated input stream.
    int available() override { return bytes.size(); }
    /// Read one byte from the simulated input stream.
    int read() override {
      auto value = bytes.front();
      bytes.pop_front();
      return value;
    }
  } port;
  ArduinoSerialInterface usb;
  usb.begin(port);
  usb.enable();
  uint8_t frame[MAX_FRAME_SIZE];
  port.bytes = {'<', 176, 0};
  port.bytes.resize(179, 1);
  EXPECT_EQ(176u, usb.checkRecvFrame(frame));
  port.bytes = {'<', 177, 0};
  port.bytes.resize(179, '<');
  EXPECT_EQ(0u, usb.checkRecvFrame(frame));
  port.bytes = {'<', '<', 1, 0, 'B'};
  ASSERT_EQ(1u, usb.checkRecvFrame(frame));
  EXPECT_EQ('B', frame[0]);
}

/// Controllable TCP companion session for transport tests.
class TestTransport : public TcpSerialInterface {
  std::deque<uint8_t> inbound;
  bool connected = false;

  /// Return unread bytes from the simulated input stream.
  int available() override { return inbound.size(); }
  /// Read one byte from the simulated input stream.
  int read() override {
    if (inbound.empty()) return -1;
    const uint8_t next = inbound.front();
    inbound.pop_front();
    return next;
  }
  /// Accept or refuse bytes through the simulated TCP transport.
  int sendBytes(const uint8_t* data, size_t length) override {
    const size_t sent = std::min(length, writeSize);
    outbound.insert(outbound.end(), data, data + sent);
    return sent;
  }
  /// Close the simulated TCP peer.
  void stopClient() override {
    connected = false;
    inbound.clear();
  }

public:
  size_t writeSize = MAX_FRAME_SIZE + 3;
  std::vector<uint8_t> outbound;

  /// Report whether a simulated client session is open.
  bool isConnected() const override { return connected; }
  /// Open a simulated companion TCP session.
  void connect() {
    resetSession();
    outbound.clear();
    connected = true;
  }
  /// Close the simulated companion TCP session.
  void disconnect() {
    stopClient();
    resetSession();
  }
  /// Queue incoming bytes for a simulated companion session.
  void receive(std::initializer_list<uint8_t> bytes) {
    inbound.insert(inbound.end(), bytes.begin(), bytes.end());
  }
};

TEST(CompanionTransport, MaintainsFramingAcrossPartialReadsAndWrites) {
  TestTransport transport;
  transport.enable();
  transport.connect();
  transport.writeSize = 2;

  uint8_t frame[MAX_FRAME_SIZE];
  transport.receive({'<', 2});
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  transport.receive({0, 22});
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  transport.receive({14});
  ASSERT_EQ(transport.checkRecvFrame(frame), 2U);
  EXPECT_EQ(frame[0], 22);
  EXPECT_EQ(frame[1], 14);

  const uint8_t reply[] = {13, 14};
  ASSERT_EQ(transport.writeFrame(reply, sizeof(reply)), sizeof(reply));
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  EXPECT_EQ(transport.outbound, (std::vector<uint8_t>{'>', 2, 0, 13, 14}));
}

TEST(CompanionTransport, ReconnectDoesNotInheritPreviousSessionState) {
  TestTransport transport;
  transport.enable();
  transport.connect();
  transport.writeSize = 0;

  uint8_t frame[MAX_FRAME_SIZE];
  transport.receive({'<', 2, 0, 22});
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  ASSERT_EQ(transport.writeFrame(reinterpret_cast<const uint8_t*>("old"), 3), 3U);
  transport.disconnect();
  transport.connect();
  transport.writeSize = MAX_FRAME_SIZE;

  transport.receive({'<', 2, 0, 22, 14});
  ASSERT_EQ(transport.checkRecvFrame(frame), 2U);
  EXPECT_EQ(frame[0], 22);
  EXPECT_EQ(frame[1], 14);
  EXPECT_TRUE(transport.outbound.empty());
}

TEST(CompanionTransport, RetainsPendingCommandsWhileResponsesHaveBackpressure) {
  TestTransport transport;
  transport.enable();
  transport.connect();
  transport.writeSize = 0;

  const uint8_t reply[] = {13};
  for (int i = 0; i < 4; ++i) ASSERT_EQ(transport.writeFrame(reply, sizeof(reply)), sizeof(reply));
  ASSERT_TRUE(transport.isWriteBusy());
  EXPECT_EQ(transport.writeFrame(reply, sizeof(reply)), 0U);

  uint8_t frame[MAX_FRAME_SIZE];
  transport.receive({'<', 2, 0, 22, 14});
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  EXPECT_TRUE(transport.outbound.empty());

  transport.writeSize = MAX_FRAME_SIZE;
  ASSERT_EQ(transport.checkRecvFrame(frame), 2U);
  EXPECT_EQ(frame[0], 22);
  EXPECT_EQ(frame[1], 14);
  EXPECT_EQ(transport.outbound, (std::vector<uint8_t>{'>', 1, 0, 13}));
}

/// Require a complete marked room reply in its original TCP session.
TEST(CompanionTransport, TcpRoomHandoffWaitsForExactFramedReply) {
  TestTransport transport;
  transport.enable();
  transport.connect();
  transport.writeSize = 0;
  const uint8_t other[] = {9};
  const uint8_t post101[] = {101, 1};
  const uint8_t post102[] = {102, 2};
  ASSERT_EQ(transport.writeFrame(other, sizeof(other)), sizeof(other));
  ASSERT_EQ(transport.writeRoomFrame(post101, sizeof(post101)), RoomFrameWrite::Pending);
  EXPECT_EQ(transport.writeRoomFrame(post102, sizeof(post102)), RoomFrameWrite::Refused);
  uint8_t frame[MAX_FRAME_SIZE];
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  EXPECT_TRUE(transport.outbound.empty());
  EXPECT_FALSE(transport.roomFrameWritten());

  transport.writeSize = 4;
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);  // unrelated frame completed
  EXPECT_FALSE(transport.roomFrameWritten());
  transport.writeSize = 3;
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);  // room header only
  EXPECT_FALSE(transport.roomFrameWritten());
  transport.writeSize = 2;
  EXPECT_EQ(transport.checkRecvFrame(frame), 0U);
  EXPECT_TRUE(transport.roomFrameWritten());
  EXPECT_EQ(transport.outbound,
            (std::vector<uint8_t>{'>', 1, 0, 9, '>', 2, 0, 101, 1}));

  transport.writeSize = 0;
  EXPECT_EQ(transport.writeRoomFrame(post102, sizeof(post102)), RoomFrameWrite::Pending);
  EXPECT_FALSE(transport.roomFrameWritten());
  transport.disconnect();
  transport.connect();
  EXPECT_FALSE(transport.roomFrameWritten());
  for (int i = 0; i < 4; ++i) {
    ASSERT_EQ(transport.writeFrame(other, sizeof(other)), sizeof(other));
  }
  EXPECT_EQ(transport.writeRoomFrame(post101, sizeof(post101)), RoomFrameWrite::Refused);
  EXPECT_FALSE(transport.roomFrameWritten());
}

/// Require every byte of a USB room reply before reporting local completion.
TEST(CompanionTransport, UsbRoomHandoffWaitsForFullStreamWrite) {
  struct Port : Stream {
    std::vector<uint8_t> output;
    size_t budget = 0;
    int available() override { return 0; }
    int read() override { return -1; }
    size_t write(const uint8_t* bytes, size_t size) override {
      const size_t count = std::min(budget, size);
      output.insert(output.end(), bytes, bytes + count);
      budget -= count;
      return count;
    }
  } port;
  ArduinoSerialInterface usb;
  usb.begin(port);
  usb.enable();
  const uint8_t post101[] = {101, 1};
  const uint8_t post102[] = {102, 2};
  EXPECT_EQ(usb.writeRoomFrame(post101, sizeof(post101)), RoomFrameWrite::Refused);
  port.budget = 2;
  EXPECT_EQ(usb.writeRoomFrame(post101, sizeof(post101)), RoomFrameWrite::Pending);
  EXPECT_FALSE(usb.roomFrameWritten());
  EXPECT_EQ(usb.writeRoomFrame(post102, sizeof(post102)), RoomFrameWrite::Refused);
  uint8_t frame[MAX_FRAME_SIZE];
  port.budget = 2;
  EXPECT_EQ(usb.checkRecvFrame(frame), 0U);
  EXPECT_FALSE(usb.roomFrameWritten());
  port.budget = 1;
  EXPECT_EQ(usb.checkRecvFrame(frame), 0U);
  EXPECT_TRUE(usb.roomFrameWritten());
  EXPECT_EQ(port.output, (std::vector<uint8_t>{'>', 2, 0, 101, 1}));
  port.budget = 5;
  EXPECT_EQ(usb.writeRoomFrame(post102, sizeof(post102)), RoomFrameWrite::HandedOff);
  EXPECT_TRUE(usb.roomFrameWritten());
  usb.disable();
  EXPECT_FALSE(usb.roomFrameWritten());
}

TEST(CompanionTransport, RoutesRepliesAndPushesToActiveAppOnly) {
  MultiSerialInterface manager;
  TestTransport ethernet, wifi;
  ASSERT_TRUE(manager.addInterface(InterfaceType::Ethernet, &ethernet));
  ASSERT_TRUE(manager.addInterface(InterfaceType::WiFi, &wifi));
  manager.enable();
  EXPECT_FALSE(ethernet.isEnabled());
  EXPECT_FALSE(wifi.isEnabled());
  manager.setNetworkEnabled(true);
  ethernet.connect();
  wifi.connect();

  uint8_t frame[MAX_FRAME_SIZE];
  const uint8_t reply[] = {13};
  EXPECT_EQ(manager.writeFrame(reply, sizeof(reply)), 0U);
  wifi.receive({'<', 2, 0, 22, 14});
  ASSERT_EQ(manager.checkRecvFrame(frame), 2U);
  ASSERT_EQ(manager.activeType(), InterfaceType::WiFi);
  EXPECT_EQ(manager.writeFrame(reply, sizeof(reply)), 1U);
  EXPECT_EQ(manager.writeFrame(reply, sizeof(reply)), 1U);
  ethernet.receive({'<', 2, 0, 22, 14});
  EXPECT_EQ(manager.checkRecvFrame(frame), 0U);
  EXPECT_EQ(manager.checkRecvFrame(frame), 0U);
  EXPECT_TRUE(ethernet.outbound.empty());
  EXPECT_EQ(wifi.outbound, (std::vector<uint8_t>{'>', 1, 0, 13, '>', 1, 0, 13}));

  wifi.disconnect();
  wifi.connect();
  EXPECT_EQ(manager.writeFrame(reply, sizeof(reply)), 0U);
  ethernet.receive({'<', 2, 0, 22, 14});
  ASSERT_EQ(manager.checkRecvFrame(frame), 2U);
  ASSERT_EQ(manager.activeType(), InterfaceType::Ethernet);
  EXPECT_EQ(manager.writeFrame(reply, sizeof(reply)), 1U);
  EXPECT_EQ(manager.checkRecvFrame(frame), 0U);
  EXPECT_EQ(ethernet.outbound, (std::vector<uint8_t>{'>', 1, 0, 13}));
  EXPECT_TRUE(wifi.outbound.empty());

  manager.setNetworkEnabled(false);
  EXPECT_FALSE(manager.isConnected());
  EXPECT_FALSE(ethernet.isConnected());
  EXPECT_FALSE(wifi.isConnected());
  EXPECT_EQ(manager.writeFrame(reply, sizeof(reply)), 0U);
  manager.enable();
  EXPECT_FALSE(ethernet.isEnabled());
  EXPECT_FALSE(wifi.isEnabled());
}

}  // namespace

/// Run framing, backpressure and session boundary checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
