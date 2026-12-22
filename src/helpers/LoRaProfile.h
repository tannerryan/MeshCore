#pragma once

#include <stdint.h>
#include <string.h>
#include <stdlib.h>

struct LoRaProfile {
  float freq, bw;
  uint8_t sf, cr;
  int8_t power;

  template<class Prefs>
  static LoRaProfile from(const Prefs& p) { return {p.freq, p.bw, p.sf, p.cr, p.tx_power_dbm}; }

  bool parse(const char* args) {
    char* end;
    const float f = strtof(args, &end);
    const float width = *end == ',' ? strtof(end + 1, &end) : 0;
    // Repeater Setup appends ".0" even to a fractional bandwidth.
    if (!strncmp(end, ".0,", 3)) end += 2;
    const long spread = *end == ',' ? strtol(end + 1, &end, 10) : 0;
    const long coding = *end == ',' ? strtol(end + 1, &end, 10) : 0;
    if (*end || spread < 5 || spread > 12 || coding < 5 || coding > 8 ||
        !validParams(f, width, spread, coding)) return false;
    freq = f;
    bw = width;
    sf = spread;
    cr = coding;
    return true;
  }

  static bool validFrequency(float f) {
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    return (bits & 0x7f800000U) != 0x7f800000U && f >= 150 && f <= 960;
  }

  static bool validParams(float f, float width, int spread, int coding) {
    if (!validFrequency(f) || spread < 5 || spread > 12 || coding < 5 || coding > 8) return false;
    // Compare the representation so a non-finite value cannot pass under fast-math.
    const float widths[] = {
#ifndef THINKNODE_M7
      7.8f, 10.4f, 15.6f, 20.8f, 31.25f, 41.7f,
#endif
      62.5f, 125, 250, 500
    };
    for (float w : widths) if (memcmp(&width, &w, sizeof(w)) == 0) return true;
    return false;
  }

  static bool validPower(int dbm) {
#ifdef THINKNODE_M7
    return dbm >= -17 && dbm <= 22;
#else
    return dbm >= -9 && dbm <= 22;
#endif
  }

  bool valid() const { return validParams(freq, bw, sf, cr) && validPower(power); }
  bool operator==(const LoRaProfile& p) const {
    return freq == p.freq && bw == p.bw && sf == p.sf && cr == p.cr && power == p.power;
  }
};
