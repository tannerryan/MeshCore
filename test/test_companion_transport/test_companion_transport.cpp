#include <algorithm>
#include <deque>
#include <vector>
#include <gtest/gtest.h>

#include "helpers/MultiSerialInterface.h"
#include "helpers/ArduinoSerialInterface.h"
#include "helpers/TcpSerialInterface.h"

namespace {

/// Verify companion transport USB resumes partial frames before accepting the next command.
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

/// Verify companion transport USB drains oversized frame across polls.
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

/// Verify companion transport maintains framing across partial reads and writes.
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

/// Verify companion transport reconnect does not inherit previous session state.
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

/// Verify companion transport retains pending commands while responses have backpressure.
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

/// Verify companion transport routes replies and pushes to active app only.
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
