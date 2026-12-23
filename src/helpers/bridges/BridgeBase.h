#pragma once

#include "helpers/AbstractBridge.h"
#include "helpers/CommonCLI.h"
#include "helpers/SimpleMeshTables.h"

#include <RTClib.h>

/// Shared checksum, duplicate and packet-queue behavior for serial bridges.
class BridgeBase : public AbstractBridge {
public:
  /// Release bridge-owned state through the abstract base.
  virtual ~BridgeBase() = default;

  /// Return whether bridge initialization completed.
  bool isRunning() const override;

  /// Marker at the start of bridge frames.
  static constexpr uint16_t BRIDGE_PACKET_MAGIC = 0xC03E;

  /// Wire size of the frame marker.
  static constexpr uint16_t BRIDGE_MAGIC_SIZE = sizeof(BRIDGE_PACKET_MAGIC);
  /// Wire size of an explicit frame length.
  static constexpr uint16_t BRIDGE_LENGTH_SIZE = sizeof(uint16_t);
  /// Wire size of the Fletcher-16 checksum.
  static constexpr uint16_t BRIDGE_CHECKSUM_SIZE = sizeof(uint16_t);

protected:
  /// Whether bridge initialization completed.
  bool _initialized = false;

  /// Borrowed packet manager for allocation and queuing.
  mesh::PacketManager *_mgr;

  /// Borrowed clock for debug timestamps.
  mesh::RTCClock *_rtc;

  /// Borrowed node preferences.
  NodePrefs *_prefs;

  /// Recently seen packets used to suppress bridge loops.
  SimpleMeshTables _seen_packets;

  /// Borrow dependencies that must outlive the bridge.
  BridgeBase(NodePrefs *prefs, mesh::PacketManager *mgr, mesh::RTCClock *rtc)
      : _prefs(prefs), _mgr(mgr), _rtc(rtc) {}

  /// Return UTC debug time in a shared static buffer, overwritten by the next call.
  const char *getLogDateTime();

  /// Calculate Fletcher-16 over len bytes.
  static uint16_t fletcher16(const uint8_t *data, size_t len);

  /// Compare a received checksum with Fletcher-16 over len bytes.
  bool validateChecksum(const uint8_t *data, size_t len, uint16_t received_checksum);

  /// Take packet ownership, queue unseen packets after bridge_delay ms, and free others.
  void handleReceivedPacket(mesh::Packet *packet);
};
