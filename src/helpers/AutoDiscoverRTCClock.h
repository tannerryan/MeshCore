#pragma once

#include <Mesh.h>
#include <Arduino.h>
#include <Wire.h>

/// Uses a detected I2C clock or the supplied fallback clock.
class AutoDiscoverRTCClock : public mesh::RTCClock {
  mesh::RTCClock* _fallback;

  /// Returns whether an I2C device responds at addr.
  bool i2c_probe(TwoWire& wire, uint8_t addr);
public:
  /// Borrows the clock used when no hardware RTC is detected.
  AutoDiscoverRTCClock(mesh::RTCClock& fallback) : _fallback(&fallback) { }

  /// Probes wire for a supported hardware clock.
  void begin(TwoWire& wire);
  /// Returns the selected clock's current Unix time in seconds.
  uint32_t getCurrentTime() override;
  /// Sets the selected clock's Unix time in seconds.
  void setCurrentTime(uint32_t time) override;

  /// Advances the fallback clock's timekeeping.
  void tick() override {
    _fallback->tick();   // is typically VolatileRTCClock, which now needs tick()
  }
};
