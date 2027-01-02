#pragma once

#include "helpers/bridges/BridgeBase.h"

#include <Stream.h>

#ifdef WITH_RS232_BRIDGE

/// Frames mesh packets over a configured RS-232 UART with Fletcher-16 checksums.
class RS232Bridge : public BridgeBase {
public:
  /// Borrows the preferences, UART, packet manager and clock for its lifetime.
  RS232Bridge(NodePrefs *prefs, Stream &serial, mesh::PacketManager *mgr, mesh::RTCClock *rtc);

  /// Configures the build-selected pins and saved bridge baud rate.
  void begin() override;

  /// Stops the UART bridge.
  void end() override;

  /// Parses complete framed packets from available UART bytes.
  void loop() override;

  /// Writes an unseen packet with marker, length and checksum framing.
  void sendPacket(mesh::Packet *packet) override;

  /// Takes a parsed packet from the UART receive path and queues it for mesh handling.
  void onPacketReceived(mesh::Packet *packet) override;

private:
  /// Total marker, length and checksum overhead in bytes.
  static constexpr uint16_t SERIAL_OVERHEAD = BRIDGE_MAGIC_SIZE + BRIDGE_LENGTH_SIZE + BRIDGE_CHECKSUM_SIZE;

  /// Largest framed packet in bytes.
  static constexpr uint16_t MAX_SERIAL_PACKET_SIZE = (MAX_TRANS_UNIT + 1) + SERIAL_OVERHEAD;

  /// Borrowed UART interface.
  Stream *_serial;

  /// Receive frame buffer.
  uint8_t _rx_buffer[MAX_SERIAL_PACKET_SIZE];

  /// Number of bytes currently buffered for a frame.
  uint16_t _rx_buffer_pos = 0;
  uint32_t _last_rx_ms = 0;
};

#endif
