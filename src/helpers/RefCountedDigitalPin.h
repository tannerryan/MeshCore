#pragma once

#include <Arduino.h>

/// Keeps a shared output active while at least one caller holds a claim.
class RefCountedDigitalPin {
  uint8_t _pin;
  int8_t _claims = 0;
  uint8_t _active = 0;
public:
  /// Sets the output pin and the level used while claimed.
  RefCountedDigitalPin(uint8_t pin,uint8_t active=HIGH): _pin(pin), _active(active) { }

  /// Initializes the pin at its inactive level.
  void begin() {
    pinMode(_pin, OUTPUT);
    digitalWrite(_pin, !_active);  // initial state
  }

  // A RAK12501 can leave WB_IO2 as input, so each change restores output mode.
  /// Activates the output and restores output mode when claimed.
  void claim() {
    _claims++;
    if (_claims > 0) {
      digitalWrite(_pin, _active);
      pinMode(_pin, OUTPUT);
    }
  }

  /// Releases one claim and deactivates the output at zero claims.
  void release() {
    if (_claims == 0) return; // avoid negative _claims

    _claims--;
    if (_claims == 0) {
      digitalWrite(_pin, !_active);
      pinMode(_pin, OUTPUT);
    }
  }
};
