#pragma once

#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "Stream.h"

inline uint32_t g_mock_millis = 0;
inline bool g_mock_irq_high = false;
constexpr int HIGH = 1;

/// Return the synthetic radio interrupt level.
inline int digitalRead(uint32_t) { return g_mock_irq_high ? HIGH : 0; }

using std::isnan;

/// Return the synthetic monotonic millisecond clock.
inline uint32_t millis() {
  return g_mock_millis;
}

/// Advance the synthetic millisecond clock.
inline void delay(uint32_t ms) {
  g_mock_millis += ms;
}

/// Advance time while the synthetic radio waits for an interrupt.
inline void yield() { delay(1); }

/// Clamp a value between the supplied limits.
template<class T>
constexpr T constrain(T value, T lower, T upper) {
  return value < lower ? lower : value > upper ? upper : value;
}

/// Format an integer using the requested radix.
inline char* ltoa(long value, char* text, int base) {
  if (base != 10) std::abort();
  std::sprintf(text, "%ld", value);
  return text;
}
