#pragma once

#include <stddef.h>
#include <stdint.h>

struct MinMaxAvg {
  float _min, _max, _avg;
  uint8_t _lpp_type, _channel;
};

class TimeSeriesData {
public:
  struct Sample {
    uint32_t time_ms;
    float value;
  };

  TimeSeriesData(Sample* samples, size_t capacity, uint32_t interval_ms)
    : _samples(samples), _capacity(capacity), _interval_ms(interval_ms) {}

  void recordData(uint32_t now_ms, float value);
  void calcMinMaxAvg(uint32_t now_ms, uint32_t start_secs_ago, uint32_t end_secs_ago,
                     MinMaxAvg* dest, uint8_t channel, uint8_t lpp_type) const;

private:
  Sample* _samples;
  size_t _capacity;
  uint32_t _interval_ms;
  size_t _next = 0;
  size_t _count = 0;
  uint32_t _last_sample_ms = 0;
};
