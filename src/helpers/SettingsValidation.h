#pragma once

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace settings {

constexpr double MaxRxDelay = 20;
#ifdef RAK_4631
constexpr int DefaultAgcResetSeconds = 4;
#else
constexpr int DefaultAgcResetSeconds = 0;
#endif

/// Check the complete integer before narrowing to the storage type.
inline bool parseUnsigned(const char* text, long maximum, long& value) {
  char* end;
  errno = 0;
  const long parsed = strtol(text, &end, 10);
  if (end == text || errno == ERANGE || parsed < 0 || parsed > maximum) return false;
  while (isspace(static_cast<unsigned char>(*end))) ++end;
  if (*end) return false;
  value = parsed;
  return true;
}

/// Check IEEE-754 finiteness even on targets compiled with fast-math.
inline bool isFinite(float value) {
  uint32_t bits;
  static_assert(sizeof(value) == sizeof(bits), "settings require binary32 float");
  memcpy(&bits, &value, sizeof(bits));
  // Force an integer load. Fast-math can fold an inlined exponent test.
  const volatile uint32_t checked = bits;
  return (checked & 0x7f800000U) != 0x7f800000U;
}

/// Check whether a finite double falls within inclusive bounds.
inline bool inRange(double value, double minimum, double maximum) {
  uint64_t bits;
  static_assert(sizeof(value) == sizeof(bits), "settings require binary64 double");
  memcpy(&bits, &value, sizeof(bits));
  const volatile uint64_t checked = bits;
  return (checked & UINT64_C(0x7ff0000000000000)) != UINT64_C(0x7ff0000000000000) &&
      value >= minimum && value <= maximum;
}

/// Read a complete decimal value, with optional exponent and surrounding whitespace.
inline bool parseDecimal(const char* text, double minimum, double maximum, double& value) {
  while (isspace(static_cast<unsigned char>(*text))) ++text;
  const char* first = (*text == '+' || *text == '-') ? text + 1 : text;
  if ((!isdigit(static_cast<unsigned char>(*first)) && *first != '.') ||
      (*first == '0' && (first[1] == 'x' || first[1] == 'X'))) return false;
  char* end;
  errno = 0;
  const double parsed = strtod(text, &end);
  if (end == text || errno == ERANGE || !inRange(parsed, minimum, maximum)) return false;
  while (isspace(static_cast<unsigned char>(*end))) ++end;
  if (*end) return false;
  value = parsed;
  return true;
}

/// Check an ESP station passphrase or an exact 64-digit hexadecimal PSK.
inline bool validWifiPassword(const char* value) {
  const size_t length = strlen(value);
  if (!length) return true;
  if (length < 8 || length > 64) return false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value); *p; ++p) {
    if (length == 64 ? !isxdigit(*p) : (*p < 0x20 || *p > 0x7e)) return false;
  }
  return true;
}

}
