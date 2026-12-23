#pragma once

#ifdef HAS_DRV2605

#include <Arduino.h>
#include <Adafruit_DRV2605.h>

#ifndef VIBRATION_TIMEOUT
#define VIBRATION_TIMEOUT 5000 // cooldown between vibrations
#endif

#ifndef DRV2605_EFFECT
#define DRV2605_EFFECT 16   // "1000 ms alert" from the DRV2605 effect library
#endif

/// Nonblocking I2C haptic feedback with a cooldown and quiet mode.
class DRV2605Vibration {
public:
  /// Initialize the I2C haptic driver.
  void begin();
  /// Start one vibration effect when cooldown permits.
  void trigger(bool force = false);
  /// Leave effect completion to the haptic controller.
  void loop();
  /// Return false because controller effects are treated as instantaneous.
  bool isVibrating();
  /// Stop the current vibration effect immediately.
  void stop();
  /// Mute or unmute haptic feedback.
  void quiet(bool q) { _quiet = q; }
  /// Return whether feedback is muted.
  bool isQuiet() const { return _quiet; }

private:
  Adafruit_DRV2605 drv;
  bool _ready = false;
  bool _quiet = false;
  unsigned long _last_trigger = 0;
};

#endif // ifdef HAS_DRV2605
