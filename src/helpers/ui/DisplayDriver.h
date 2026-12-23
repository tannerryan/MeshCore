#pragma once

#include <stdint.h>
#include <string.h>

using ColorVal = uint16_t;

/// Shared display palette used by screens and drivers.
class UIColor {
public:
  // color definitions (by element _type_)
  static ColorVal window_bkg, title_bkg, title_txt, primary_txt, secondary_txt, warning_txt, popup_bkg, popup_txt, corp_blue;
};

/// Drawing and power interface for a logical pixel display.
class DisplayDriver {
  int _w, _h;
protected:
  /// Set the initial logical display dimensions in pixels.
  DisplayDriver(int w, int h) { _w = w; _h = h; }
  /// Update the logical drawing width and height in pixels.
  void setLogicalSize(int w, int h) { _w = w; _h = h; }
public:
  /// Return the logical display width in pixels.
  int width() const { return _w; }
  /// Return the logical display height in pixels.
  int height() const { return _h; }

  /// Return whether the display panel is powered for drawing.
  virtual bool isOn() = 0;
  /// Return whether this display uses an e-ink refresh policy.
  virtual bool isEink() { return false; }
  /// Request a full refresh on displays that support partial updates.
  virtual void forceFullRefresh() {}
  /// Register a callback used while waiting for a panel refresh.
  virtual void setBusyHook(void (*hook)()) {}
  /// Power on the display.
  virtual void turnOn() = 0;
  /// Power on with a partial-refresh hint when supported.
  virtual void turnOn(int max_partial) { turnOn(); }
  /// Power off the display.
  virtual void turnOff() = 0;
  /// Power off and optionally blank the panel when supported.
  virtual void turnOff(bool blank) { turnOff(); }
  /// Clear the active frame or panel.
  virtual void clear() = 0;
  /// Begin drawing a frame with the selected background color.
  virtual void startFrame(ColorVal bkg = UIColor::window_bkg) = 0;
  /// Choose the text scale for subsequent drawing.
  virtual void setTextSize(int sz) = 0;
  /// Choose the drawing color for subsequent operations.
  virtual void setColor(ColorVal c) = 0;
  /// Set the text origin in logical pixels.
  virtual void setCursor(int x, int y) = 0;
  /// Draw the supplied text at the current cursor.
  virtual void print(const char* str) = 0;
  /// Draw text with wrapping where the driver supports it.
  virtual void printWordWrap(const char* str, int max_width) { print(str); }
  /// Draw a filled rectangle in logical pixels.
  virtual void fillRect(int x, int y, int w, int h) = 0;
  /// Draw a rectangle outline in logical pixels.
  virtual void drawRect(int x, int y, int w, int h) = 0;
  /// Draw a one-bit bitmap at the given logical coordinates.
  virtual void drawXbm(int x, int y, const uint8_t* bits, int w, int h) = 0;
  /// Measure the rendered width of a text string in pixels.
  virtual uint16_t getTextWidth(const char* str) = 0;
  /// Place text centered around the given horizontal coordinate.
  virtual void drawTextCentered(int mid_x, int y, const char* str) {
    int w = getTextWidth(str);
    setCursor(mid_x - w/2, y);
    print(str);
  }
  /// Place text with its right edge at the given coordinate.
  virtual void drawTextRightAlign(int x_anch, int y, const char* str) {
    int w = getTextWidth(str);
    setCursor(x_anch - w, y);
    print(str);
  }
  /// Place text with its left edge at the given coordinate.
  virtual void drawTextLeftAlign(int x_anch, int y, const char* str) {
    setCursor(x_anch, y);
    print(str);
  }
  
  /// Convert unsupported UTF-8 runs to displayable block characters within the buffer.
  virtual void translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) {
    size_t j = 0;
    for (size_t i = 0; src[i] != 0 && j < dest_size - 1; i++) {
      unsigned char c = (unsigned char)src[i];
      if (c >= 32 && c <= 126) {
        dest[j++] = c;  // ASCII printable
      } else if (c >= 0x80) {
        dest[j++] = '\xDB';  // CP437 full block █
        while (src[i+1] && (src[i+1] & 0xC0) == 0x80) 
          i++;  // skip UTF-8 continuation bytes
      }
    }
    dest[j] = 0;
  }
  
  /// Truncate text to a maximum pixel width and append an ellipsis.
  virtual void drawTextEllipsized(int x, int y, int max_width, const char* str) {
    char temp_str[256];  // reasonable buffer size
    size_t len = strlen(str);
    if (len >= sizeof(temp_str)) len = sizeof(temp_str) - 1;
    memcpy(temp_str, str, len);
    temp_str[len] = 0;
    
    if (getTextWidth(temp_str) <= max_width) {
      setCursor(x, y);
      print(temp_str);
      return;
    }
    
    // for variable-width fonts (GxEPD), add space after ellipsis
    // for fixed-width fonts (OLED), keep tight spacing to save precious characters
    const char* ellipsis;
    // use a simple heuristic: if 'i' and 'l' have different widths, it's variable-width
    int i_width = getTextWidth("i");
    int l_width = getTextWidth("l");
    if (i_width != l_width) {
      ellipsis = "... ";  // variable-width fonts: add space
    } else {
      ellipsis = "...";   // fixed-width fonts: no space
    }
    
    int ellipsis_width = getTextWidth(ellipsis);
    int str_len = strlen(temp_str);
    
    while (str_len > 0 && getTextWidth(temp_str) > max_width - ellipsis_width) {
      temp_str[--str_len] = 0;
    }
    strcat(temp_str, ellipsis);
    
    setCursor(x, y);
    print(temp_str);
  }
  
  /// Flush the completed frame to the panel.
  virtual void endFrame() = 0;
};
