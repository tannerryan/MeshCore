#pragma once

#include <cstdint>

/// Supply calendar fields for the bridge debug formatter.
class DateTime {
public:
  /// Accept the fixture timestamp.
  explicit DateTime(uint32_t) {}
  /// Return the fixture hour.
  int hour() const { return 0; }
  /// Return the fixture minute.
  int minute() const { return 0; }
  /// Return the fixture second.
  int second() const { return 0; }
  /// Return the fixture day.
  int day() const { return 1; }
  /// Return the fixture month.
  int month() const { return 1; }
  /// Return the fixture year.
  int year() const { return 2026; }
};
