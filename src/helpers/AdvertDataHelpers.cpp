#include <helpers/AdvertDataHelpers.h>
#include <helpers/UTF8Helpers.h>
#include <stdio.h>
#include <string.h>

  uint8_t AdvertDataBuilder::encodeTo(uint8_t app_data[]) {
    app_data[0] = _type;
    int i = 1;
    if (_has_loc) {
      app_data[0] |= ADV_LATLON_MASK;
      memcpy(&app_data[i], &_lat, 4); i += 4;
      memcpy(&app_data[i], &_lon, 4); i += 4;
    }
    if (_extra1) {
      app_data[0] |= ADV_FEAT1_MASK;
      memcpy(&app_data[i], &_extra1, 2); i += 2;
    }
    if (_extra2) {
      app_data[0] |= ADV_FEAT2_MASK;
      memcpy(&app_data[i], &_extra2, 2); i += 2;
    }
    if (_name && *_name != 0) {
      size_t name_len = mesh::validUtf8PrefixLength(_name, MAX_ADVERT_DATA_SIZE - i);
      if (name_len > 0) {
        app_data[0] |= ADV_NAME_MASK;
        memcpy(&app_data[i], _name, name_len);
        i += name_len;
      }
    }
    return i;
  }

bool AdvertDataParser::isValidName(const char *n) {
  while (*n) {
    if (*n == '[' || *n == ']' || *n == '\\' || *n == ':' || *n == ',' || *n == '?' || *n == '*') return false;
    n++;
  }
  return true;
}

AdvertDataParser::AdvertDataParser(const uint8_t app_data[], size_t app_data_len) {
  if (!app_data || app_data_len == 0 || app_data_len > MAX_ADVERT_DATA_SIZE) return;

  const uint8_t flags = app_data[0];
  size_t name_offset = 1;
  if (flags & ADV_LATLON_MASK) name_offset += sizeof(_lat) + sizeof(_lon);
  if (flags & ADV_FEAT1_MASK) name_offset += sizeof(_extra1);
  if (flags & ADV_FEAT2_MASK) name_offset += sizeof(_extra2);
  if (name_offset > app_data_len) return;

  _flags = flags;
  size_t i = 1;
  if (_flags & ADV_LATLON_MASK) {
    memcpy(&_lat, &app_data[i], sizeof(_lat));
    i += sizeof(_lat);
    memcpy(&_lon, &app_data[i], sizeof(_lon));
    i += sizeof(_lon);
  }
  if (_flags & ADV_FEAT1_MASK) {
    memcpy(&_extra1, &app_data[i], sizeof(_extra1));
    i += sizeof(_extra1);
  }
  if (_flags & ADV_FEAT2_MASK) {
    memcpy(&_extra2, &app_data[i], sizeof(_extra2));
  }
  if (_flags & ADV_NAME_MASK) {
    const size_t name_len = app_data_len - name_offset;
    memcpy(_name, &app_data[name_offset], name_len);
  }
  _valid = true;
}

void AdvertTimeHelper::formatRelativeTimeDiff(char dest[], size_t dest_size, int32_t seconds_from_now, bool short_fmt) {
  const bool past = seconds_from_now < 0;
  const unsigned long seconds = past ? -static_cast<int64_t>(seconds_from_now) : seconds_from_now;
  const char* suffix = short_fmt ? "" : (past ? " ago" : " from now");

  unsigned long count = seconds;
  const char* unit = "secs";
  if (seconds >= 86400) {
    count = seconds / 86400;
    unit = "days";
  } else if (seconds >= 3600) {
    count = seconds / 3600;
    unit = "hours";
  } else if (seconds >= 60) {
    count = seconds / 60;
    unit = "mins";
  }
  snprintf(dest, dest_size, "%lu %s%s", count, unit, suffix);
}
