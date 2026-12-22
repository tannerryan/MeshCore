#pragma once

#include "../SerialEthernetInterface.h"
#include <atomic>

class RAK13800EthernetInterface : public TcpSerialInterface {
  // The worker owns every W5100S call, including socket reads, writes and DHCP.
  // Only the main task touches the frame queue, parser and connection generation.
  // Closed is acknowledged with Idle after clearing both transfer buffers.
  enum class State : uint8_t { Idle, Online, Closing, Closed };
  std::atomic<State> state{State::Idle};
  std::atomic<bool> accepting{false};
  uint8_t rx[MAX_FRAME_SIZE + 3], tx[MAX_FRAME_SIZE + 3];
  std::atomic<size_t> rxSize{0}, txSize{0};
  size_t consumed = 0;
  size_t submitted = 0;
  bool connected = false;
  bool started = false;
  TickType_t lastAttempt = 0;

  void run();
  int available() override;
  int read() override;
  int sendBytes(const uint8_t* data, size_t length) override;
  void stopClient() override;

public:
  void begin();
  void loop() override;
  void enable() override {
    TcpSerialInterface::enable();
    accepting.store(true);
  }
  void disable() override {
    accepting.store(false);
    TcpSerialInterface::disable();
  }
  bool isConnected() const override { return connected && state.load() == State::Online; }
};
