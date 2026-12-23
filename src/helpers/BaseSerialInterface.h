#pragma once

#include <Arduino.h>

#define MAX_FRAME_SIZE  176   // +4 for transport codes (region scoping)

/// Framed local transport used by companion command handlers.
class BaseSerialInterface {
protected:
  /// Construct for use by a concrete transport.
  BaseSerialInterface() { }

public:
  /// Permit the interface to accept and send frames.
  virtual void enable() = 0;
  /// Stop the interface and discard transport-specific pending work.
  virtual void disable() = 0;
  /// Return whether this interface is enabled.
  virtual bool isEnabled() const = 0;

  /// Return whether a peer session is currently available.
  virtual bool isConnected() const = 0;
  /// Return a value that changes when the peer session changes.
  virtual uint32_t connectionGeneration() const { return 0; }
  /// Service transport state without blocking for a complete frame.
  virtual void loop() {};

  /// Return whether the interface cannot accept another outgoing frame.
  virtual bool isWriteBusy() const = 0;
  /// Queue or send len bytes. Returns zero on refusal or len on acceptance.
  virtual size_t writeFrame(const uint8_t src[], size_t len) = 0;
  /// Poll for a frame into caller-owned dest of MAX_FRAME_SIZE bytes.
  /// Return its byte length, or zero when none is complete.
  virtual size_t checkRecvFrame(uint8_t dest[]) = 0;
};
