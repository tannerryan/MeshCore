#pragma once

#include "BaseSerialInterface.h"

/// Bounded companion framing over one connected TCP peer.
class TcpSerialInterface : public BaseSerialInterface {
  static constexpr size_t HeaderSize = 3;
  static constexpr size_t QueueSize = 4;
  /// One queued frame including its three-byte prefix.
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
  int8_t roomFrameDistance = -1;
  uint32_t roomFrameGeneration = 0;
  uint8_t received[MAX_FRAME_SIZE];
  size_t frameLength = 0;
  size_t receivedLength = 0;
  /// Parser phase for an incoming frame.
  enum class ReceiveState { Marker, LengthLow, LengthHigh, Body };
  ReceiveState state = ReceiveState::Marker;

protected:
  /// Drop queued and partial frames and advance the session generation.
  void resetSession();
  /// Return incoming byte count from the concrete peer.
  virtual int available() = 0;
  /// Read one byte from the concrete peer.
  virtual int read() = 0;
  /// Return bytes sent, zero for backpressure, or -1 on connection failure.
  virtual int sendBytes(const uint8_t* data, size_t length) = 0;
  /// Close the concrete peer connection.
  virtual void stopClient() = 0;

public:
  /// Allow peer traffic.
  void enable() override { enabled = true; }
  /// Close the peer and clear its session state.
  void disable() override;
  /// Return whether the interface is enabled.
  bool isEnabled() const override { return enabled; }
  /// Return the current peer session generation.
  uint32_t connectionGeneration() const override { return generation; }
  /// Return whether all four outgoing queue slots are occupied.
  bool isWriteBusy() const override { return count == QueueSize; }
  /// Queue a frame when enabled, connected and space remains.
  size_t writeFrame(const uint8_t src[], size_t len) override;
  /// Retire a room frame only after its complete framed reply is written.
  RoomFrameWrite writeRoomFrame(const uint8_t src[], size_t len) override;
  /// Report completion of the marked frame in its original connection.
  bool roomFrameWritten() const override;
  /// Send queued bytes and poll one incoming frame into dest.
  size_t checkRecvFrame(uint8_t dest[]) override;
};
