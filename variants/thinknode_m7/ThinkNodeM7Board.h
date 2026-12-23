#pragma once

#include <Arduino.h>
#include <helpers/RefCountedDigitalPin.h>
#include <helpers/ESP32Board.h>
#include "variant.h"
#include "NullDisplayDriver.h"
#include "MomentaryButton.h"

/// Use the ESP32 board controls with the M7 active-low transmit LED.
class ThinkNodeM7Board : public ESP32Board {

public:
  /// Initialize the ESP32 board, transmit LED and I2C bus.
  void begin();
  /// Switch off the transmit LED and enter deep sleep without a wake timer.
  void powerOff() override;
  /// Return the ThinkNode M7 model name reported to clients.
  const char* getManufacturerName() const override;
};
