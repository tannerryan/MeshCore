#pragma once

#include "BaseSerialInterface.h"
#include <Arduino.h>

/// USB or UART companion framing over a caller-owned Arduino Stream.
class ArduinoSerialInterface : public BaseSerialInterface {
  bool _isEnabled;
  uint8_t _state;
  uint16_t _frame_len;
  uint16_t rx_len;
  Stream* _serial;
  uint8_t rx_buf[MAX_FRAME_SIZE];
  uint8_t tx_buf[MAX_FRAME_SIZE + 3];
  uint16_t sent = 0;
  uint16_t pending = 0;
  RoomFrameWrite roomFrameState = RoomFrameWrite::Refused;

public:
  /// Initialize disabled framing state.
  ArduinoSerialInterface() { _isEnabled = false; _state = 0; }

  /// Bind a Stream that must outlive this interface.
  void begin(Stream& serial) { 
    _serial = &serial; 
  #ifdef RAK_4631
    pinMode(WB_IO2, OUTPUT);
  #endif  
  }

  /// Enable receive framing and allow outgoing frames.
  void enable() override;
  /// Disable framing and discard a pending outgoing suffix.
  void disable() override;
  /// Return the local enable flag.
  bool isEnabled() const override { return _isEnabled; }

  /// Return true because a bare Stream cannot detect a peer.
  bool isConnected() const override;

  /// Return whether an outgoing frame still has unsent bytes.
  bool isWriteBusy() const override;
  /// Advance an incomplete write without reading another command.
  void loop() override;
  /// Accept at most MAX_FRAME_SIZE bytes when enabled and idle.
  size_t writeFrame(const uint8_t src[], size_t len) override;
  /// Track the whole framed room reply through Stream writes.
  RoomFrameWrite writeRoomFrame(const uint8_t src[], size_t len) override;
  /// Report completion only after the pending suffix is written.
  bool roomFrameWritten() const override;
  /// Drain outgoing bytes and poll one incoming frame into dest.
  size_t checkRecvFrame(uint8_t dest[]) override;
};
