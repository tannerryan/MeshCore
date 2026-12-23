#pragma once

#include <stdint.h>
#include <time.h>

namespace observer {

/// Result of checking a certificate validity interval against UTC.
enum class CertificateTime { Valid, Future, Expired, NoClock };

/// Pack UTC calendar fields into an order-preserving integer.
inline uint64_t calendarOrder(int year, int month, int day, int hour, int minute, int second) {
  const uint64_t date = static_cast<uint64_t>(year) * 10000 + month * 100 + day;
  return date * 1000000 + hour * 10000 + minute * 100 + second;
}

template <typename CertificateDate>
/// Compare the current UTC time with certificate dates. Reject an unavailable clock.
CertificateTime certificateTime(time_t now, const CertificateDate& start, const CertificateDate& end) {
  struct tm utc {};
  if (now <= 0 || !gmtime_r(&now, &utc)) return CertificateTime::NoClock;
  const uint64_t current = calendarOrder(utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                                         utc.tm_hour, utc.tm_min, utc.tm_sec);
  if (current < calendarOrder(start.year, start.mon, start.day, start.hour, start.min, start.sec)) {
    return CertificateTime::Future;
  }
  if (current > calendarOrder(end.year, end.mon, end.day, end.hour, end.min, end.sec)) {
    return CertificateTime::Expired;
  }
  return CertificateTime::Valid;
}

}
