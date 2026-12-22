#pragma once

#include <stddef.h>
#include <stdint.h>

// The standalone wire fixture does not perform Arduino stream I/O.
class Stream {
public:
  size_t write(const uint8_t*, size_t) { return 0; }
  size_t print(char) { return 0; }
  size_t print(const char*) { return 0; }
  size_t println() { return 0; }
  size_t readBytes(uint8_t*, size_t) { return 0; }
};
