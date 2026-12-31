#pragma once

#include <Mesh.h>
#include <Arduino.h>
#include "MonotonicMillis.h"

/// Maintain a volatile mesh clock by accumulating elapsed milliseconds.
class VolatileRTCClock : public mesh::RTCClock {
  uint32_t base_time;
  uint64_t prev_millis;
public:
  /// Start at a fixed fallback timestamp until another source sets the clock.
  VolatileRTCClock() : base_time(1715770351), prev_millis(arduinoUptimeMillis()) {}
  /// Return Unix seconds as of the last tick or explicit update.
  uint32_t getCurrentTime() override { return base_time; }
  /// Set Unix seconds and reset the fractional time accumulator.
  void setCurrentTime(uint32_t time) override {
    base_time = time;
    prev_millis = arduinoUptimeMillis();
  }

  /// Advance by whole seconds, retaining the fractional remainder.
  void tick() override {
    const uint64_t elapsed = arduinoUptimeMillis() - prev_millis;
    if (elapsed >= 1000) {
      const uint64_t seconds = elapsed / 1000;
      base_time += seconds;
      prev_millis += seconds * 1000;
    }
  }
};

/// Adapt the board millisecond counter to the mesh scheduler.
class ArduinoMillis : public mesh::MillisecondClock {
public:
  /// Return the wrapping monotonic millisecond count.
  unsigned long getMillis() override { return arduinoMonotonicMillis(); }
};

/// Adapt the Arduino pseudorandom generator to the mesh RNG interface.
class StdRNG : public mesh::RNG {
public:
  /// Seed the shared Arduino generator.
  void begin(long seed) { randomSeed(seed); }
  /// Fill the requested number of bytes using the Arduino generator.
  void random(uint8_t* dest, size_t sz) override {
    for (int i = 0; i < sz; i++) {
      dest[i] = (::random(0, 256) & 0xFF);
    }
  }
};
