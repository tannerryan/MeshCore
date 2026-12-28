#pragma once

#include "../SerialEthernetInterface.h"
#include <atomic>

/// W5100S companion transport with a dedicated socket and DHCP worker.
class RAK13800EthernetInterface : public TcpSerialInterface {
  // The worker owns every W5100S call, including socket reads, writes and DHCP.
  // Only the main task touches the frame queue, parser and connection generation.
  // Closed is acknowledged with Idle after clearing both transfer buffers.
  /// Worker/main-task session handoff state.
  enum class State : uint8_t { Idle, Online, Closing, Closed };
  std::atomic<State> state{State::Idle};
  std::atomic<bool> accepting{false};
  uint8_t rx[MAX_FRAME_SIZE + 3], tx[MAX_FRAME_SIZE + 3];
  std::atomic<size_t> rxSize{0}, txSize{0};
  size_t consumed = 0;
  size_t submitted = 0;
  bool connected = false;
  TaskHandle_t worker = nullptr;
  TickType_t lastAttempt = 0;

  /// Own all W5100S calls and retry link, lease and socket failures.
  void run();
  /// Return unread bytes copied from the worker-owned socket.
  int available() override;
  /// Consume one buffered input byte, or return minus one when empty.
  int read() override;
  /// Queue one framed write and acknowledge it after the worker completes it.
  int sendBytes(const uint8_t* data, size_t length) override;
  /// Request closure of the current worker-owned socket.
  void stopClient() override;

public:
  /// Start the Ethernet worker once, retrying task allocation from loop after 30 seconds.
  void begin();
  /// Transfer session state and retry a failed worker allocation on the main task.
  void loop() override;
  /// Allow the worker to accept a TCP companion session.
  void enable() override {
    TcpSerialInterface::enable();
    accepting.store(true);
    if (worker) xTaskNotifyGive(worker);
  }
  /// Stop accepting and close the current TCP session.
  void disable() override {
    accepting.store(false);
    TcpSerialInterface::disable();
  }
  /// Report only a session acknowledged as online by both tasks.
  bool isConnected() const override { return connected && state.load() == State::Online; }
};
