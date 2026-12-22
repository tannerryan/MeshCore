#pragma once

#include <Arduino.h>
#include <helpers/RefCountedDigitalPin.h>
#include <helpers/ESP32Board.h>
#include "variant.h"
#include "NullDisplayDriver.h"
#include "MomentaryButton.h"

class ThinkNodeM7Board : public ESP32Board {

public:
  void begin();
  void powerOff() override;
  const char* getManufacturerName() const override;
};
