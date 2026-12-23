#pragma once

#include <Arduino.h>

/// Events emitted by a rotary input device.
enum class RotaryInputEvent : uint8_t {
  None,
  Next,
  Prev,
};

/// Polling contract for rotary input hardware.
class RotaryInput {
public:
  /// Release this input interface through its virtual destructor.
  virtual ~RotaryInput() = default;

  /// Initialize input hardware and report whether it is ready.
  virtual bool begin() = 0;
  /// Return one pending rotary input event.
  virtual RotaryInputEvent poll() = 0;
  /// Return whether the rotary input is ready to poll.
  virtual bool isReady() const = 0;
};
