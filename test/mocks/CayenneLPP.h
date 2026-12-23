#pragma once

#include <cstddef>
#include <cstdint>

/// Minimal telemetry packet stub for native tests.
class CayenneLPP {
public:
  /// Accept a capacity without allocating telemetry data.
  explicit CayenneLPP(size_t) {}
  /// Return the empty telemetry fixture buffer.
  const uint8_t* getBuffer() const { return nullptr; }
  /// Return the telemetry fixture byte count.
  uint16_t getSize() const { return 0; }
};
