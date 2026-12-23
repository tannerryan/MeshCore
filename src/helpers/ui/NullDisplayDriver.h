#pragma once

#include <helpers/ui/DisplayDriver.h>

/// Headless display implementation that ignores drawing calls.
class NullDisplayDriver : public DisplayDriver {
public:
  /// Construct a logical display without physical output.
  NullDisplayDriver() : DisplayDriver(128, 64) { }
  /// Return false because no panel is present.
  bool begin() { return false; }

  /// Report false because the headless driver has no panel.
  bool isOn() override { return false; }
  /// Ignore power-on requests for the absent panel.
  void turnOn() override { }
  /// Ignore power-off requests for the absent panel.
  void turnOff() override { }
  /// Ignore clear requests for the absent panel.
  void clear() override { }
  /// Ignore frame setup for the absent panel.
  void startFrame(ColorVal bkg = UIColor::window_bkg) override { }
  /// Ignore text scale changes for the absent panel.
  void setTextSize(int sz) override { }
  /// Ignore color changes for the absent panel.
  void setColor(ColorVal c) override { }
  /// Ignore cursor changes for the absent panel.
  void setCursor(int x, int y) override { }
  /// Ignore text output for the absent panel.
  void print(const char* str) override { }
  /// Ignore filled rectangles for the absent panel.
  void fillRect(int x, int y, int w, int h) override { }
  /// Ignore rectangle outlines for the absent panel.
  void drawRect(int x, int y, int w, int h) override { }
  /// Ignore bitmaps for the absent panel.
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override { }
  /// Report zero width because no text is drawn.
  uint16_t getTextWidth(const char* str) override { return 0; }
  /// Ignore frame completion for the absent panel.
  void endFrame() { }
};
