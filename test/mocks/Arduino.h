#pragma once

#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "Stream.h"

inline uint32_t g_mock_millis = 0;

using std::isnan;

inline uint32_t millis() {
  return g_mock_millis;
}

inline void delay(uint32_t ms) {
  g_mock_millis += ms;
}

template<class T>
constexpr T constrain(T value, T lower, T upper) {
  return value < lower ? lower : value > upper ? upper : value;
}

inline char* ltoa(long value, char* text, int base) {
  if (base != 10) std::abort();
  std::sprintf(text, "%ld", value);
  return text;
}
