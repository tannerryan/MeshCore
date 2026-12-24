#include <cmath>
#include <gtest/gtest.h>
#include "../../examples/simple_sensor/TimeSeriesData.h"

/// Verify sensor history empty storage and missed intervals do not create samples.
TEST(SensorHistory, EmptyStorageAndMissedIntervalsDoNotCreateSamples) {
  TimeSeriesData::Sample samples[5];
  TimeSeriesData history(samples, 5, 1000);
  MinMaxAvg result;

  history.calcMinMaxAvg(0, 10, 0, &result, 2, 3);
  EXPECT_TRUE(std::isnan(result._avg));
  EXPECT_EQ(result._channel, 2);
  EXPECT_EQ(result._lpp_type, 3);

  history.recordData(0, 3.5f);
  history.recordData(500, 2.0f);
  history.recordData(4000, 4.0f);

  history.calcMinMaxAvg(5000, 4, 2, &result, 2, 3);
  EXPECT_TRUE(std::isnan(result._avg));

  history.calcMinMaxAvg(5000, 6, 0, &result, 2, 3);
  EXPECT_FLOAT_EQ(result._min, 3.5f);
  EXPECT_FLOAT_EQ(result._max, 4.0f);
  EXPECT_FLOAT_EQ(result._avg, 3.75f);
}

/// Verify sensor history replaces old samples and handles millisecond rollover.
TEST(SensorHistory, ReplacesOldSamplesAndHandlesMillisecondRollover) {
  TimeSeriesData::Sample samples[2];
  TimeSeriesData history(samples, 2, 1000);
  MinMaxAvg result;

  history.recordData(UINT32_MAX - 1500, 9.0f);
  history.recordData(UINT32_MAX - 500, 3.0f);
  history.recordData(700, 4.0f);
  history.recordData(1800, NAN);

  history.calcMinMaxAvg(2000, 5, 0, &result, 0, 0);
  EXPECT_FLOAT_EQ(result._min, 3.0f);
  EXPECT_FLOAT_EQ(result._max, 4.0f);
  EXPECT_FLOAT_EQ(result._avg, 3.5f);
}

/// Run sample retention and clock rollover checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
