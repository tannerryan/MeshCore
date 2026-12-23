#pragma once

#ifdef PIN_VIBRATION

#include <Arduino.h>

#ifndef VIBRATION_TIMEOUT
#define VIBRATION_TIMEOUT 5000 // 5 seconds default
#endif

/// Vibration motor pulse controlled by the UI loop.
class GenericVibration {
public:
  /// Configure the vibration output pin.
  void begin();
  /// Start or restart the vibration pulse.
  void trigger();
  /// End a motor pulse when its timer elapses.
  void loop();
  /// Return whether the motor or haptic effect is active.
  bool isVibrating();
  /// Stop the current vibration effect immediately.
  void stop();

private:
  unsigned long duration;
};

#endif // ifdef PIN_VIBRATION
