#pragma once

#include <stdint.h>
#include <string.h>
#include <stdlib.h>

/// Requested radio profile. Frequency is MHz, bandwidth kHz and power dBm.
struct LoRaProfile {
  float freq, bw;
  uint8_t sf, cr;
  int8_t power;

  /// Copy the serialized radio settings without applying them to hardware.
  template<class Prefs>
  static LoRaProfile from(const Prefs& p) { return {p.freq, p.bw, p.sf, p.cr, p.tx_power_dbm}; }

  /// Parse MHz,kHz,SF,CR into this object only when all fields are valid.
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

  /// Accept finite frequencies from 150 through 960 MHz.
  static bool validFrequency(float f) {
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    return (bits & 0x7f800000U) != 0x7f800000U && f >= 150 && f <= 960;
  }

  /// Check the board's discrete bandwidths and supported SF/CR range.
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

  /// Convert a supported integer bandwidth in hertz to its canonical kHz value.
  static bool bandwidthFromHz(uint32_t hz, float& khz) {
    switch (hz) {
#ifndef THINKNODE_M7
      case 7800: khz = 7.8f; return true;
      case 10400: khz = 10.4f; return true;
      case 15600: khz = 15.6f; return true;
      case 20800: khz = 20.8f; return true;
      case 31250: khz = 31.25f; return true;
      case 41700: khz = 41.7f; return true;
#endif
      case 62500: khz = 62.5f; return true;
      case 125000: khz = 125.0f; return true;
      case 250000: khz = 250.0f; return true;
      case 500000: khz = 500.0f; return true;
      default: return false;
    }
  }

  /// Check the board-specific request range in dBm.
  static bool validPower(int dbm) {
#ifdef THINKNODE_M7
    return dbm >= -17 && dbm <= 22;
#else
    return dbm >= -9 && dbm <= 22;
#endif
  }

  /// Validate all stored fields before applying or authorizing TX.
  bool valid() const { return validParams(freq, bw, sf, cr) && validPower(power); }
  /// Compare the complete requested profile for permission binding.
  bool operator==(const LoRaProfile& p) const {
    return freq == p.freq && bw == p.bw && sf == p.sf && cr == p.cr && power == p.power;
  }
};
