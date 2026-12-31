#pragma once

#include <helpers/MonotonicMillis.h>
#include <MeshCore.h>
#include <RTClib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef GPS_GUARD_MIN_SATS
  #define GPS_GUARD_MIN_SATS        4
#endif
#ifndef GPS_GUARD_MAX_HDOP10
  #define GPS_GUARD_MAX_HDOP10      40      // HDOP 4.0
#endif
#ifndef GPS_GUARD_FENCE_M
  #define GPS_GUARD_FENCE_M         1000    // max distance from the reference position (0 = off)
#endif
#ifndef GPS_GUARD_STABLE_FIXES
  #define GPS_GUARD_STABLE_FIXES    5       // consecutive consistent fixes (one per GPS second)
#endif
#ifndef GPS_GUARD_STABLE_M
  #define GPS_GUARD_STABLE_M        100
#endif
#ifndef GPS_GUARD_MAX_SPEED_KMH
  #define GPS_GUARD_MAX_SPEED_KMH   250     // jump limit relative to the last trusted fix
#endif
#ifndef GPS_GUARD_TIME_MAX_STEP
  #define GPS_GUARD_TIME_MAX_STEP   600     // max GPS-vs-clock correction (s) once the clock is valid
#endif
#ifndef GPS_GUARD_TIME_DRIFT_BASE
  #define GPS_GUARD_TIME_DRIFT_BASE 5       // after the first sync: fixed allowance (s) ...
#endif
#ifndef GPS_GUARD_TIME_DRIFT_PPM
  #define GPS_GUARD_TIME_DRIFT_PPM  100     // ... plus clock drift since that sync (~8.6 s/day)
#endif
#ifndef GPS_GUARD_ALERT_MIN
  #define GPS_GUARD_ALERT_MIN       60      // alert after GPS disagrees with the clock this long ...
#endif
#ifndef GPS_GUARD_ALERT_TOLERANCE
  #define GPS_GUARD_ALERT_TOLERANCE 60      // ... by an offset that stays within this many seconds
#endif
#ifndef GPS_GUARD_TRUSTED_MS
  #define GPS_GUARD_TRUSTED_MS      5000    // a trusted fix is "current" for this long
#endif

/// Check fix consistency and limit GPS clock corrections when the guard is enabled.
class GpsGuard {
  bool     _enabled = true;               // off: every fix and GPS time passes, as without GPS_GUARD
  double   _ref_lat = 0, _ref_lon = 0;    // 0,0 = no reference position
  uint32_t _fence_m = GPS_GUARD_FENCE_M;

  bool     _have_trusted = false;
  uint64_t _last_trusted_ms = 0;
  double   _last_trusted_lat = 0, _last_trusted_lon = 0;
  double   _cand_lat = 0, _cand_lon = 0;
  uint32_t _cand_time = 0;                // GPS second of the last counted candidate
  uint32_t _rej_log_time = 0;             // GPS second of the last logged rejection
  uint8_t  _stable_count = 0;
  char     _fix_status[24] = "no fix";

  char     _time_status[24] = "-";
  bool     _time_accepted = false;        // a GPS time sync was accepted (drift budget anchor)
  uint64_t _last_time_accept_ms = 0;
  bool     _time_disagree = false;
  long     _time_disagree_offset = 0;     // GPS minus clock, seconds
  uint64_t _time_disagree_since_ms = 0;
  bool     _time_alert = false;

  /// Return the great-circle distance in metres between two positions in degrees.
  static double distanceM(double lat1, double lon1, double lat2, double lon2) {
    const double R = 6371000.0, D2R = 0.017453292519943295;
    double dlat = (lat2 - lat1) * D2R, dlon = (lon2 - lon1) * D2R;
    double a = sin(dlat / 2) * sin(dlat / 2) +
               cos(lat1 * D2R) * cos(lat2 * D2R) * sin(dlon / 2) * sin(dlon / 2);
    return 2 * R * atan2(sqrt(a), sqrt(1 - a));
  }

  /// Check whether a trusted fix falls within the configured freshness interval.
  bool trustedFixIsCurrent() const {
    return _have_trusted && (arduinoUptimeMillis() - _last_trusted_ms) <= GPS_GUARD_TRUSTED_MS;
  }

  /// Raise an alert when a rejected clock offset stays consistent for long enough.
  void trackTimeDisagreement(long offset) {
    const uint64_t now = arduinoUptimeMillis();
    if (!_time_disagree || labs(offset - _time_disagree_offset) > GPS_GUARD_ALERT_TOLERANCE) {
      _time_disagree = true;
      _time_disagree_offset = offset;
      _time_disagree_since_ms = now;
      _time_alert = false;
      return;
    }
    if (!_time_alert && (now - _time_disagree_since_ms) >= GPS_GUARD_ALERT_MIN * 60000UL) {
      _time_alert = true;
      MESH_DEBUG_PRINTLN("GPS TIME ALERT: GPS differs from clock by %lds for %u min", offset, GPS_GUARD_ALERT_MIN);
    }
  }

public:
  /// Convert UTC fields from 2020 through 2099 to Unix seconds, or return zero on invalid input.
  static uint32_t epochFromFields(uint16_t year, uint8_t month, uint8_t day,
                                  uint8_t hour, uint8_t minute, uint8_t second) {
    static const uint8_t days_in_month[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    // Validate the month before either date table is indexed.
    if (year < 2020 || year > 2099 || month < 1 || month > 12) return 0;
    uint8_t mdays = days_in_month[month - 1];
    if (month == 2 && year % 4 == 0) mdays = 29;   // 2020..2099: every fourth year is a leap year
    if (day < 1 || day > mdays || hour > 23 || minute > 59 || second > 60) return 0;   // 60: leap second
    return DateTime(year, month, day, hour, minute, second).unixtime();
  }

  /// Return the earliest allowed Unix time, one day before the build timestamp.
  static uint32_t minEpoch() {
    static const uint32_t min_epoch = DateTime(__DATE__, __TIME__).unixtime() - 86400;
    return min_epoch;
  }
  /// Return the latest allowed Unix time, 3650 days after the lower bound.
  static uint32_t maxEpoch() { return minEpoch() + 10UL * 365 * 86400; }

  /// Bound an automatic forward correction once the clock is plausible.
  static bool automaticTimeStepAllowed(uint32_t gps_time, uint32_t clock_time) {
    if (gps_time <= clock_time) return false;
    if (clock_time < minEpoch()) return true;
    return gps_time - clock_time <= GPS_GUARD_TIME_MAX_STEP;
  }

  /// Set the reference in degrees. A zero latitude and longitude disable the reference.
  void setReference(double lat, double lon) { _ref_lat = lat; _ref_lon = lon; }
  /// Return the reference latitude in degrees.
  double getRefLat() const { return _ref_lat; }
  /// Return the reference longitude in degrees.
  double getRefLon() const { return _ref_lon; }
  /// Set the fence radius in metres. Zero disables the distance check.
  void setFence(uint32_t metres) { _fence_m = metres; }
  /// Return the configured fence radius in metres.
  uint32_t getFence() const { return _fence_m; }
  /// Report whether a trusted fix has been recorded, regardless of its age.
  bool hasTrustedFix() const { return _have_trusted; }
  /// Report whether position and time checks are active.
  bool isEnabled() const { return _enabled; }
  /// Enable or bypass checks, clearing trust and alerts on a state change.
  void setEnabled(bool enabled) {
    if (enabled == _enabled) return;
    _enabled = enabled;
    _have_trusted = false;
    _stable_count = 0;
    _time_accepted = false;
    _time_disagree = false;
    _time_alert = false;
    strcpy(_fix_status, "no fix");
    strcpy(_time_status, "-");
  }
  /// Report a sustained disagreement between the receiver and local clock.
  bool isTimeAlert() const { return _time_alert; }

  /// Check position in microdegrees, satellite count, HDOP in tenths and stability across GPS seconds.
  bool acceptFix(long lat_e6, long lon_e6, long sats, uint8_t hdop10, uint32_t gps_time) {
    const double lat = lat_e6 / 1000000.0;
    const double lon = lon_e6 / 1000000.0;
    const uint64_t now = arduinoUptimeMillis();
    if (!_enabled) return true;

    const char* why = NULL;
    double dist = 0;
    if (sats < GPS_GUARD_MIN_SATS) {
      why = "sats";
    } else if (hdop10 == 255 || hdop10 > GPS_GUARD_MAX_HDOP10) {
      why = "hdop";
    }
#if defined(GPS_GUARD_LAT_MIN) && defined(GPS_GUARD_LAT_MAX) && defined(GPS_GUARD_LON_MIN) && defined(GPS_GUARD_LON_MAX)
    else if (lat < GPS_GUARD_LAT_MIN || lat > GPS_GUARD_LAT_MAX || lon < GPS_GUARD_LON_MIN || lon > GPS_GUARD_LON_MAX) {
      why = "region";
    }
#endif
    else if (_fence_m > 0 && (_ref_lat != 0 || _ref_lon != 0) &&
             (dist = distanceM(_ref_lat, _ref_lon, lat, lon)) > _fence_m) {
      why = "fence";
    } else if (_have_trusted) {
      dist = distanceM(_last_trusted_lat, _last_trusted_lon, lat, lon);
      double secs = (now - _last_trusted_ms) / 1000.0;
      if (secs < 1) secs = 1;
      if (dist / secs > GPS_GUARD_MAX_SPEED_KMH / 3.6) why = "jump";
    }

    if (why) {
      _stable_count = 0;
      if (dist > 0) {
        snprintf(_fix_status, sizeof(_fix_status), "rej %s %.1fkm", why, dist / 1000.0);
      } else {
        snprintf(_fix_status, sizeof(_fix_status), "rej %s", why);
      }
      if (gps_time == 0 || gps_time != _rej_log_time) {  // GGA and RMC report the same second: log it once
        _rej_log_time = gps_time;
        MESH_DEBUG_PRINTLN("GPS fix rejected (%s): %f,%f sats=%ld hdop=%u", why, lat, lon, sats, hdop10);
      }
      return false;
    }

    if (!_have_trusted || _stable_count < GPS_GUARD_STABLE_FIXES) {
      // Require several consecutive, mutually consistent fixes. GGA and RMC report the
      // same GPS second: count each second once.
      if (_stable_count > 0 && distanceM(_cand_lat, _cand_lon, lat, lon) > GPS_GUARD_STABLE_M) {
        _stable_count = 0;
      }
      if (_stable_count == 0 || gps_time != _cand_time) {
        if (_stable_count < 255) _stable_count++;
      }
      _cand_lat = lat;
      _cand_lon = lon;
      _cand_time = gps_time;
      if (_stable_count < GPS_GUARD_STABLE_FIXES) {
        snprintf(_fix_status, sizeof(_fix_status), "settle %u/%u", _stable_count, GPS_GUARD_STABLE_FIXES);
        return false;
      }
    }

    if (!_have_trusted) {
      MESH_DEBUG_PRINTLN("GPS fix trusted: %f,%f sats=%ld hdop=%u", lat, lon, sats, hdop10);
    }
    _have_trusted = true;
    _last_trusted_ms = now;
    _last_trusted_lat = lat;
    _last_trusted_lon = lon;
    snprintf(_fix_status, sizeof(_fix_status), "ok %ldsat", sats);
    return true;
  }

  /// Restart the stability count after losing a fix and record the visible satellite count.
  void noFix(long sats) {
    _stable_count = 0;
    snprintf(_fix_status, sizeof(_fix_status), "no fix %ldsat", sats);
  }

  /// Check trusted fix age, Unix time range and clock drift before accepting a time update.
  bool acceptTime(uint32_t gps_time, uint32_t clock_time) {
    if (!_enabled) return automaticTimeStepAllowed(gps_time, clock_time);
    const char* why = NULL;
    long step = 0;
    if (!trustedFixIsCurrent()) {
      why = "nofix";
    } else if (gps_time < minEpoch() || gps_time > maxEpoch()) {
      why = "range";
    } else if (clock_time >= minEpoch() && clock_time <= maxEpoch()) {
      // The clock already holds a plausible time. A clock outside that window (e.g. a
      // bogus 2080 date at boot) is treated like an unset one, so GPS can correct it.
      step = (long)gps_time - (long)clock_time;
      long limit = GPS_GUARD_TIME_MAX_STEP;
      if (_time_accepted) {
        // Limit subsequent corrections to the fixed allowance plus elapsed clock drift.
        uint32_t elapsed_s = (arduinoUptimeMillis() - _last_time_accept_ms) / 1000;
        limit = GPS_GUARD_TIME_DRIFT_BASE + (long)((uint64_t)elapsed_s * GPS_GUARD_TIME_DRIFT_PPM / 1000000UL);
        if (limit > GPS_GUARD_TIME_MAX_STEP) limit = GPS_GUARD_TIME_MAX_STEP;
      }
      if (labs(step) > limit) why = "step";
    }

    if (why) {
      if (step != 0) {
        snprintf(_time_status, sizeof(_time_status), "rej %s %lds", why, step);
        trackTimeDisagreement(step);
      } else {
        snprintf(_time_status, sizeof(_time_status), "rej %s", why);
      }
      return false;
    }
    if (!automaticTimeStepAllowed(gps_time, clock_time)) return false;
    snprintf(_time_status, sizeof(_time_status), "ok %+lds", (long)((int64_t)gps_time - clock_time));
    // Each accepted sync starts a new drift interval.
    _time_disagree = false;
    _time_alert = false;
    _time_accepted = true;
    _last_time_accept_ms = arduinoUptimeMillis();
    return true;
  }

  /// Clear the drift reference and any alert after a manual clock change.
  void clockSetManually() {
    _time_accepted = false;
    _time_disagree = false;
    _time_alert = false;
  }

  /// Accept an operator-confirmed correction if the trusted fix, offset and Unix time still qualify.
  bool acceptAlertedTime(long offset, uint32_t gps_time) {
    if (!_time_alert || !trustedFixIsCurrent()) return false;
    if (labs(offset - _time_disagree_offset) > GPS_GUARD_ALERT_TOLERANCE) return false;  // not the alerted offset
    if (gps_time < minEpoch() || gps_time > maxEpoch()) return false;
    _time_accepted = true;
    _last_time_accept_ms = arduinoUptimeMillis();
    _time_disagree = false;
    _time_alert = false;
    snprintf(_time_status, sizeof(_time_status), "ok manual");
    return true;
  }

  /// Write fix and clock status with any sustained offset and its duration.
  void formatStatus(char* out, size_t out_size) const {
    if (!_enabled) {
      snprintf(out, out_size, "off");
      return;
    }
    // The time status is only refreshed when a sync is due. Without a current trusted fix
    // (e.g. GPS asleep between periodic fixes) an old "ok" is not shown as current: the last
    // check passed and the next one waits for a trusted fix.
    const char* time_status = (_time_status[0] == 'o' && !trustedFixIsCurrent()) ? "wait" : _time_status;
    if (_time_alert) {
      snprintf(out, out_size, "%s time %s ALERT gps-clk %+lds %lum", _fix_status, time_status,
               _time_disagree_offset, (unsigned long)((arduinoUptimeMillis() - _time_disagree_since_ms) / 60000));
    } else {
      snprintf(out, out_size, "%s time %s", _fix_status, time_status);
    }
  }
};
