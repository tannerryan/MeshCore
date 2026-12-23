#pragma once

#include "DisplayDriver.h"
#include "SSD1306Display.h"
#include "SH1106Display.h"

/// Select an available OLED controller at startup and forward drawing calls.
class AutoDetectDisplay : public DisplayDriver {
  DisplayDriver* _impl;
  SSD1306Display _ssd1306;
  SH1106Display _sh1106;

  /// Probe an I2C address and identify the display controller.
  int getDisplayStatus(TwoWire& wire, uint8_t addr);
public:
  /// Start with SSD1306 until controller detection selects a driver.
  AutoDetectDisplay() : DisplayDriver(128, 64), _impl(&_ssd1306) { }
  /// Probe and initialize the display controller and report readiness.
  bool begin();

  /// Return whether the display panel is powered for drawing.
  bool isOn() override { return _impl->isOn(); }
  /// Power on the selected display.
  void turnOn() override { _impl->turnOn(); }
  /// Power off the selected display.
  void turnOff() override { _impl->turnOff(); }
  /// Clear the active frame or panel.
  void clear() override { _impl->clear(); }
  /// Begin drawing a frame with the selected background color.
  void startFrame(ColorVal bkg = UIColor::window_bkg) override { _impl->startFrame(bkg); }
  /// Choose the text scale for subsequent drawing.
  void setTextSize(int sz) override { _impl->setTextSize(sz); }
  /// Choose the drawing color for subsequent operations.
  void setColor(ColorVal c) override { _impl->setColor(c); }
  /// Set the text origin in logical pixels.
  void setCursor(int x, int y) override { _impl->setCursor(x, y); }
  /// Draw the supplied text at the current cursor.
  void print(const char* str) override { _impl->print(str); }
  /// Draw a filled rectangle in logical pixels.
  void fillRect(int x, int y, int w, int h) override { _impl->fillRect(x, y, w, h); }
  /// Draw a rectangle outline in logical pixels.
  void drawRect(int x, int y, int w, int h) override { _impl->drawRect(x, y, w, h); }
  /// Draw a one-bit bitmap at the given logical coordinates.
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override { _impl->drawXbm(x, y, bits, w, h); }
  /// Measure the rendered width of a text string in pixels.
  uint16_t getTextWidth(const char* str) override { return _impl->getTextWidth(str); }
  /// Flush the completed frame to the panel.
  void endFrame() override { _impl->endFrame(); }
};
