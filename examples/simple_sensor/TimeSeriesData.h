#pragma once

#include <stddef.h>
#include <stdint.h>

/// Summarize a telemetry channel and type.
struct MinMaxAvg {
  float _min, _max, _avg;
  uint8_t _lpp_type, _channel;
};

/// Keep a circular history with a minimum interval between samples.
class TimeSeriesData {
public:
  /// Pair a measurement with its local millisecond timestamp.
  struct Sample {
    uint32_t time_ms;
    float value;
  };

  /// Borrow the sample array and set the minimum time between accepted samples.
  TimeSeriesData(Sample* samples, size_t capacity, uint32_t interval_ms)
    : _samples(samples), _capacity(capacity), _interval_ms(interval_ms) {}

  /// Record a finite sample when due, overwriting the oldest entry at capacity.
  void recordData(uint32_t now_ms, float value);
  /// Summarize sample ages from end_secs_ago inclusive to start_secs_ago exclusive.
  /// Return false when there is no finite summary to send.
  bool calcMinMaxAvg(uint32_t now_ms, uint32_t start_secs_ago, uint32_t end_secs_ago,
                     MinMaxAvg* dest, uint8_t channel, uint8_t lpp_type) const;

private:
  Sample* _samples;
  size_t _capacity;
  uint32_t _interval_ms;
  size_t _next = 0;
  size_t _count = 0;
  uint32_t _last_sample_ms = 0;
};
