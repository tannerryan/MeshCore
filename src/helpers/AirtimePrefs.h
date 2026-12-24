#pragma once

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace airtime {

constexpr float MinPercent = 0.1f;
constexpr float MaxFactor = 999.0f;

/// Validate the stored factor even on targets compiled with fast-math.
inline bool validFactor(float factor) {
  uint32_t bits;
  memcpy(&bits, &factor, sizeof(bits));
  return (bits & 0x7f800000U) != 0x7f800000U && factor >= 0.0f && factor <= MaxFactor;
}

/// Parse a complete duty percentage and convert it to the scheduler's factor.
inline bool parseDutyCycle(const char* text, float& factor) {
  while (isspace(static_cast<unsigned char>(*text))) ++text;
  const char* first = (*text == '+' || *text == '-') ? text + 1 : text;
  if ((!isdigit(static_cast<unsigned char>(*first)) && *first != '.') ||
      (*first == '0' && (first[1] == 'x' || first[1] == 'X'))) return false;
  char* end;
  const float parsed = strtof(text, &end);
  if (end == text) return false;
  while (isspace(static_cast<unsigned char>(*end))) ++end;
  if (*end || !validFactor(parsed) || parsed < MinPercent || parsed > 100) return false;
  factor = 100.0f / parsed - 1.0f;
  return true;
}

/// Format the actual duty cycle without requiring floating-point printf support.
inline void formatDutyCycle(char* reply, const char* prefix, float factor) {
  const unsigned scaled = static_cast<unsigned>(1000000.0 / (factor + 1.0) + 0.5);
  sprintf(reply, "%s%u.%04u", prefix, scaled / 10000, scaled % 10000);
  char* end = reply + strlen(reply);
  while (end[-1] == '0' && end[-2] != '.') --end;
  strcpy(end, "%");
}

}
