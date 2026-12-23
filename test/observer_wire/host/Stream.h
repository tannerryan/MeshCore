#pragma once

#include <stddef.h>
#include <stdint.h>

/// No-op Arduino stream adapter for observer wire fixtures.
class Stream {
public:
  /// Discard bytes because this fixture does not perform stream I/O.
  size_t write(const uint8_t*, size_t) { return 0; }
  /// Discard text because this fixture does not perform stream I/O.
  size_t print(char) { return 0; }
  /// Discard text because this fixture does not perform stream I/O.
  size_t print(const char*) { return 0; }
  /// Discard the line break because this fixture does not perform stream I/O.
  size_t println() { return 0; }
  /// Return zero because this fixture has no stream input.
  size_t readBytes(uint8_t*, size_t) { return 0; }
};
