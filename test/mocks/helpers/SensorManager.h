#pragma once

#include <cstdint>
#include "CayenneLPP.h"

/// Minimal sensor query contract for native tests.
class SensorManager {
public:
  /// Release sensor manager host fixture resources.
  virtual ~SensorManager() = default;
  /// Return the fixture sensor response.
  virtual bool querySensors(uint8_t, CayenneLPP&) { return false; }
};
