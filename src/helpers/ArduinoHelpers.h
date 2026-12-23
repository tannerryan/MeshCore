#pragma once

#include <Mesh.h>
#include <Arduino.h>
#include "MonotonicMillis.h"

/// Maintain a volatile mesh clock by accumulating elapsed milliseconds.
class VolatileRTCClock : public mesh::RTCClock {
  uint32_t base_time;
  uint32_t fractional_ms;
  uint32_t prev_millis;
public:
  /// Start at a fixed fallback timestamp until another source sets the clock.
  VolatileRTCClock() : base_time(1715770351), fractional_ms(0), prev_millis(millis()) {}
  /// Return Unix seconds as of the last tick or explicit update.
  uint32_t getCurrentTime() override { return base_time; }
  /// Set Unix seconds and reset the fractional time accumulator.
  void setCurrentTime(uint32_t time) override {
    base_time = time;
    fractional_ms = 0;
    prev_millis = arduinoMonotonicMillis();
  }

  /// Advance by elapsed whole seconds and carry unused milliseconds into the next tick.
  void tick() override {
    const uint32_t now = arduinoMonotonicMillis();
    const uint32_t elapsed = now - prev_millis;
    prev_millis = now;
    const uint32_t toNextSecond = 1000 - fractional_ms;
    if (elapsed < toNextSecond) {
      fractional_ms += elapsed;
    } else {
      const uint32_t remaining = elapsed - toNextSecond;
      base_time += 1 + remaining / 1000;
      fractional_ms = remaining % 1000;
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
