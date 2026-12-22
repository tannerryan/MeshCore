#include "TimeSeriesData.h"

#include <math.h>

void TimeSeriesData::recordData(uint32_t now_ms, float value) {
  if (_capacity == 0 || !isfinite(value) ||
      (_count != 0 && now_ms - _last_sample_ms < _interval_ms)) return;

  _samples[_next] = {now_ms, value};
  if (++_next == _capacity) _next = 0;
  if (_count < _capacity) ++_count;
  _last_sample_ms = now_ms;
}

void TimeSeriesData::calcMinMaxAvg(uint32_t now_ms, uint32_t start_secs_ago, uint32_t end_secs_ago,
                                   MinMaxAvg* dest, uint8_t channel, uint8_t lpp_type) const {
  dest->_channel = channel;
  dest->_lpp_type = lpp_type;
  dest->_min = dest->_max = dest->_avg = NAN;

  size_t index = _next;
  size_t count = 0;
  float total = 0.0f;
  for (size_t remaining = _count; remaining > 0; --remaining) {
    index = index == 0 ? _capacity - 1 : index - 1;
    const auto& sample = _samples[index];
    const uint32_t age_secs = (now_ms - sample.time_ms) / 1000;
    if (age_secs >= end_secs_ago && age_secs < start_secs_ago) {
      if (count == 0 || sample.value < dest->_min) dest->_min = sample.value;
      if (count == 0 || sample.value > dest->_max) dest->_max = sample.value;
      total += sample.value;
      ++count;
    }
  }
  if (count > 0) dest->_avg = total / count;
}
