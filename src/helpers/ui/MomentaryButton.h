#pragma once

#include <Arduino.h>

#define BUTTON_EVENT_NONE        0
#define BUTTON_EVENT_CLICK       1
#define BUTTON_EVENT_LONG_PRESS  2
#define BUTTON_EVENT_DOUBLE_CLICK 3
#define BUTTON_EVENT_TRIPLE_CLICK 4

/// Debounced digital or analog button with optional click counting.
class MomentaryButton {
  int8_t _pin;
  int8_t prev;
  bool _held = false;
  bool _reverse, _pull;
  int _long_millis;
  int _threshold;  // analog mode
  uint32_t down_at;
  uint8_t _click_count;
  uint32_t _last_click_time;
  int _multi_click_window;
  bool _pending_click;

  /// Report whether the input is currently active.
  bool isPressed(int level) const;

public:
  /// Configure digital input timing, polarity and multi-click handling.
  MomentaryButton(int8_t pin, int long_press_mills=0, bool reverse=false, bool pulldownup=false, bool multiclick=true);
  /// Configure an analog input with its press threshold.
  MomentaryButton(int8_t pin, int long_press_mills, int analog_threshold);
  /// Configure the selected digital or analog input pin.
  virtual void begin();
  /// Read a debounced button event, optionally repeating a held click.
  virtual int check(bool repeat_click=false);
  /// Discard a pending multi-click sequence.
  void cancelClick();
  /// Return the configured input pin number.
  uint8_t getPin() { return _pin; }
  /// Report whether the input is currently active.
  bool isPressed() const;
};
