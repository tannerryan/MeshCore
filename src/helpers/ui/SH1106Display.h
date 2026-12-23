#pragma once

#include "DisplayDriver.h"
#include <Wire.h>
#include <Adafruit_GFX.h>
#define SH110X_NO_SPLASH
#include <Adafruit_SH110X.h>

#ifndef PIN_OLED_RESET
#define PIN_OLED_RESET -1
#endif

#ifndef DISPLAY_ADDRESS
#define DISPLAY_ADDRESS 0x3C
#endif

/// SH1106 OLED implementation of the display contract.
class SH1106Display : public DisplayDriver
{
  Adafruit_SH1106G display;
  bool _isOn;
  uint8_t _color;

  /// Check whether the selected I2C display address responds.
  bool i2c_probe(TwoWire &wire, uint8_t addr);

public:
  /// Construct a 128 by 64 pixel SH1106 display.
  SH1106Display() : DisplayDriver(128, 64), display(128, 64, &Wire, PIN_OLED_RESET) { _isOn = false; }
  /// Probe and initialize the display controller and report readiness.
  bool begin();

  /// Return whether the display panel is powered for drawing.
  bool isOn() override { return _isOn; }
  /// Send the panel power-on command.
  void turnOn() override;
  /// Send the panel power-off command.
  void turnOff() override;
  /// Clear the active frame or panel.
  void clear() override;
  /// Begin drawing a frame with the selected background color.
  void startFrame(ColorVal bkg = UIColor::window_bkg) override;
  /// Choose the text scale for subsequent drawing.
  void setTextSize(int sz) override;
  /// Choose the drawing color for subsequent operations.
  void setColor(ColorVal c) override;
  /// Set the text origin in logical pixels.
  void setCursor(int x, int y) override;
  /// Draw the supplied text at the current cursor.
  void print(const char *str) override;
  /// Draw a filled rectangle in logical pixels.
  void fillRect(int x, int y, int w, int h) override;
  /// Draw a rectangle outline in logical pixels.
  void drawRect(int x, int y, int w, int h) override;
  /// Draw a one-bit bitmap at the given logical coordinates.
  void drawXbm(int x, int y, const uint8_t *bits, int w, int h) override;
  /// Measure the rendered width of a text string in pixels.
  uint16_t getTextWidth(const char *str) override;
  /// Flush the completed frame to the panel.
  void endFrame() override;
};
