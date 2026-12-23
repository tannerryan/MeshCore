#pragma once

#include "DisplayDriver.h"
#include <Wire.h>
#include <Adafruit_GFX.h>
#define SSD1306_NO_SPLASH
#include <Adafruit_SSD1306.h>
#include <helpers/RefCountedDigitalPin.h>

#ifndef PIN_OLED_RESET
  #define PIN_OLED_RESET        21 // Reset pin # (or -1 if sharing Arduino reset pin)
#endif

#ifndef DISPLAY_ADDRESS
  #define DISPLAY_ADDRESS   0x3C
#endif

#if defined(PIN_OLED_CS) != defined(PIN_OLED_DC)
  #error "SPI OLED requires both PIN_OLED_CS and PIN_OLED_DC"
#endif

/// SSD1306 OLED implementation of the display contract.
class SSD1306Display : public DisplayDriver {
  Adafruit_SSD1306 display;
  bool _isOn;
  uint8_t _color;
  RefCountedDigitalPin* _peripher_power;

  /// Check whether the selected I2C display address responds.
  bool i2c_probe(TwoWire& wire, uint8_t addr);
public:
  SSD1306Display(RefCountedDigitalPin* peripher_power=NULL) : DisplayDriver(128, 64), 
#if defined(PIN_OLED_CS) && defined(PIN_OLED_DC)
      display(128, 64, &SPI, PIN_OLED_DC, PIN_OLED_RESET, PIN_OLED_CS),
#else
      display(128, 64, &Wire, PIN_OLED_RESET),
#endif
      _peripher_power(peripher_power)
  {
    _isOn = false; 
  }
  /// Probe and initialize the display controller and report readiness.
  bool begin();

  /// Return whether the display panel is powered for drawing.
  bool isOn() override { return _isOn; }
  /// Power on the display and reclaim its supply when configured.
  void turnOn() override;
  /// Power off the display and release its supply when configured.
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
  void print(const char* str) override;
  /// Draw a filled rectangle in logical pixels.
  void fillRect(int x, int y, int w, int h) override;
  /// Draw a rectangle outline in logical pixels.
  void drawRect(int x, int y, int w, int h) override;
  /// Draw a one-bit bitmap at the given logical coordinates.
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override;
  /// Measure the rendered width of a text string in pixels.
  uint16_t getTextWidth(const char* str) override;
  /// Flush the completed frame to the panel.
  void endFrame() override;
};
