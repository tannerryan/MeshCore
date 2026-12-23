#pragma once

#include <stddef.h>
#include <stdint.h>
#include <MeshCore.h>

#define ADV_TYPE_NONE         0
#define ADV_TYPE_CHAT         1
#define ADV_TYPE_REPEATER     2
#define ADV_TYPE_ROOM         3
#define ADV_TYPE_SENSOR       4
// Values 5 to 15 are reserved.

#define ADV_LATLON_MASK       0x10
#define ADV_FEAT1_MASK        0x20   // Reserved feature bit.
#define ADV_FEAT2_MASK        0x40   // Reserved feature bit.
#define ADV_NAME_MASK         0x80

/// Encodes role, name, location and feature flags for an advert.
class AdvertDataBuilder {
  uint8_t _type;
  bool _has_loc;
  const char* _name;
  int32_t _lat, _lon;
  uint16_t _extra1 = 0;
  uint16_t _extra2 = 0;
public:
  /// Creates an advert with only a role type.
  AdvertDataBuilder(uint8_t adv_type) : _type(adv_type), _name(NULL), _has_loc(false) { }
  /// Creates an advert with a role type and borrowed name.
  AdvertDataBuilder(uint8_t adv_type, const char* name) : _type(adv_type), _name(name), _has_loc(false) { }
  /// Creates an advert with a borrowed name and location in degrees.
  AdvertDataBuilder(uint8_t adv_type, const char* name, double lat, double lon) : 
      _type(adv_type), _name(name), _has_loc(true), _lat(lat * 1E6), _lon(lon * 1E6)  { }

  /// Sets the first role-specific feature value.
  void setFeat1(uint16_t extra) { _extra1 = extra; }
  /// Sets the second role-specific feature value.
  void setFeat2(uint16_t extra) { _extra2 = extra; }

  /// Encodes into a MAX_ADVERT_DATA_SIZE buffer and returns the byte count.
  uint8_t encodeTo(uint8_t app_data[]);
};

/// Validates and exposes fields from an encoded advert.
class AdvertDataParser {
  uint8_t _flags = 0;
  bool _valid = false;
  char _name[MAX_ADVERT_DATA_SIZE] = {};
  int32_t _lat = 0;
  int32_t _lon = 0;
  uint16_t _extra1 = 0;
  uint16_t _extra2 = 0;
public:
  /// Parses a borrowed advert buffer of app_data_len bytes.
  AdvertDataParser(const uint8_t app_data[], size_t app_data_len);

  /// Returns whether a name can be encoded in an advert.
  static bool isValidName(const char* name);

  /// Returns whether the advert parsed successfully.
  bool isValid() const { return _valid; }
  /// Returns the advertised role type.
  uint8_t getType() const { return _flags & 0x0F; }
  /// Returns the first role-specific feature value.
  uint16_t getFeat1() const { return _extra1; }
  /// Returns the second role-specific feature value.
  uint16_t getFeat2() const { return _extra2; }

  /// Returns whether the advert includes a name.
  bool hasName() const { return _name[0] != 0; }
  /// Returns the parser-owned, null-terminated name.
  const char* getName() const { return _name; }

  /// Returns whether the advert includes coordinates.
  bool hasLatLon() const { return (_flags & ADV_LATLON_MASK) != 0; }
  /// Returns latitude in millionths of a degree.
  int32_t getIntLat() const { return _lat; }
  /// Returns longitude in millionths of a degree.
  int32_t getIntLon() const { return _lon; }
  /// Returns latitude in degrees.
  double getLat() const { return ((double)_lat) / 1000000.0; }
  /// Returns longitude in degrees.
  double getLon() const { return ((double)_lon) / 1000000.0; }
};

/// Formats a time offset for compact advert display.
class AdvertTimeHelper {
public:
  /// Writes a relative seconds offset to dest, respecting dest_size.
  static void formatRelativeTimeDiff(char dest[], size_t dest_size, int32_t seconds_from_now, bool short_fmt);
};
