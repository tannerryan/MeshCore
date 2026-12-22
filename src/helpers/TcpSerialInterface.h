#pragma once

#include "BaseSerialInterface.h"

class TcpSerialInterface : public BaseSerialInterface {
  static constexpr size_t HeaderSize = 3;
  static constexpr size_t QueueSize = 4;
  struct Frame {
    uint8_t bytes[HeaderSize + MAX_FRAME_SIZE];
    size_t length;
  };

  bool enabled = false;
  uint32_t generation = 0;
  Frame queue[QueueSize];
  size_t head = 0;
  size_t count = 0;
  size_t sent = 0;
  uint8_t received[MAX_FRAME_SIZE];
  size_t frameLength = 0;
  size_t receivedLength = 0;
  enum class ReceiveState { Marker, LengthLow, LengthHigh, Body };
  ReceiveState state = ReceiveState::Marker;

protected:
  void resetSession();
  virtual int available() = 0;
  virtual int read() = 0;
  // Returns bytes sent, zero for backpressure, or -1 on connection failure.
  virtual int sendBytes(const uint8_t* data, size_t length) = 0;
  virtual void stopClient() = 0;

public:
  void enable() override { enabled = true; }
  void disable() override;
  bool isEnabled() const override { return enabled; }
  uint32_t connectionGeneration() const override { return generation; }
  bool isWriteBusy() const override { return count == QueueSize; }
  size_t writeFrame(const uint8_t src[], size_t len) override;
  size_t checkRecvFrame(uint8_t dest[]) override;
};
