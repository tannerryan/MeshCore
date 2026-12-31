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
  AutoDetectDisplay() : DisplayDriver(128, 64), _impl(nullptr) { }
  /// Probe and initialize the panel. Draw only after this returns true.
  bool begin();

  bool isOn() override { return _impl && _impl->isOn(); }
  /// Power on the selected display.
  void turnOn() override { if (_impl) _impl->turnOn(); }
  /// Power off the selected display.
  void turnOff() override { if (_impl) _impl->turnOff(); }
  void clear() override { _impl->clear(); }
  void startFrame(ColorVal bkg = UIColor::window_bkg) override { _impl->startFrame(bkg); }
  void setTextSize(int sz) override { _impl->setTextSize(sz); }
  void setColor(ColorVal c) override { _impl->setColor(c); }
  void setCursor(int x, int y) override { _impl->setCursor(x, y); }
  void print(const char* str) override { _impl->print(str); }
  void fillRect(int x, int y, int w, int h) override { _impl->fillRect(x, y, w, h); }
  void drawRect(int x, int y, int w, int h) override { _impl->drawRect(x, y, w, h); }
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override { _impl->drawXbm(x, y, bits, w, h); }
  uint16_t getTextWidth(const char* str) override { return _impl->getTextWidth(str); }
  void endFrame() override { _impl->endFrame(); }
};
