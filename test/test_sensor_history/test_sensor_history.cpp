#include <cmath>
#include <gtest/gtest.h>
#include "../../examples/simple_sensor/TimeSeriesData.h"
#include "helpers/sensors/LPPDataHelpers.h"

/// Verify sensor history empty storage and missed intervals do not create samples.
TEST(SensorHistory, EmptyStorageAndMissedIntervalsDoNotCreateSamples) {
  TimeSeriesData::Sample samples[5];
  TimeSeriesData history(samples, 5, 1000);
  MinMaxAvg result;

  EXPECT_FALSE(history.calcMinMaxAvg(0, 10, 0, &result, 2, 3));
  EXPECT_EQ(result._channel, 2);
  EXPECT_EQ(result._lpp_type, 3);

  history.recordData(0, 3.5f);
  history.recordData(500, 2.0f);
  history.recordData(4000, 4.0f);

  EXPECT_FALSE(history.calcMinMaxAvg(5000, 4, 2, &result, 2, 3));

  ASSERT_TRUE(history.calcMinMaxAvg(5000, 6, 0, &result, 2, 3));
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

  ASSERT_TRUE(history.calcMinMaxAvg(2000, 5, 0, &result, 0, 0));
  EXPECT_FLOAT_EQ(result._min, 3.0f);
  EXPECT_FLOAT_EQ(result._max, 4.0f);
  EXPECT_FLOAT_EQ(result._avg, 3.5f);
}

/// Subscription thresholds must fit the record budget and use a supported field type.
TEST(SensorHistory, RejectsIncompleteAndOversizedSubscriptionDeltas) {
  bool hasGPS = false;
  const uint8_t scalar[] = {1, LPP_TEMPERATURE, 0, 1};
  EXPECT_TRUE(LPPData::validDeltaRecords(scalar, sizeof(scalar), 14, hasGPS));
  EXPECT_FALSE(hasGPS);
  EXPECT_FALSE(LPPData::validDeltaRecords(scalar, sizeof(scalar) - 1, 14, hasGPS));

  const uint8_t overflow[] = {1, 0, 0, 2, 0, 0, 3, 0, 0, 4, LPP_GPS, 0, 0, 0};
  EXPECT_FALSE(LPPData::validDeltaRecords(overflow, sizeof(overflow), 14, hasGPS));
  const uint8_t vector[] = {1, LPP_ACCELEROMETER, 0, 0, 0, 0, 0, 0};
  EXPECT_FALSE(LPPData::validDeltaRecords(vector, sizeof(vector), 14, hasGPS));
}

/// A distance threshold occupies all 11 bytes of a GPS record, including the header.
TEST(SensorHistory, MovementThresholdUsesACompleteGpsSlot) {
  bool hasGPS = false;
  const uint8_t fields[] = {1, LPP_GPS, 0, 0, 0x04, 0xE2, 0, 0, 0, 0, 0, 2, 0, 1};
  for (size_t n = 1; n < 11; ++n) {
    EXPECT_FALSE(LPPData::validDeltaRecords(fields, n, 14, hasGPS));
  }
  ASSERT_TRUE(LPPData::validDeltaRecords(fields, 11, 14, hasGPS));
  EXPECT_TRUE(hasGPS);
  EXPECT_FLOAT_EQ(LPPData::getFloat(fields + 2, LPPData::getDataSize(LPP_DISTANCE),
                                    LPPData::getMultiplier(LPP_DISTANCE), false), 1.25f);
  EXPECT_FALSE(LPPData::validDeltaRecords(fields, 13, 14, hasGPS));
  EXPECT_FALSE(LPPData::validDeltaRecords(fields, 14, 13, hasGPS));
  EXPECT_TRUE(LPPData::validDeltaRecords(fields, 14, 14, hasGPS));
  EXPECT_TRUE(hasGPS);
  const uint8_t last[] = {2, 0, 1, 1, LPP_GPS, 0, 0, 0x04, 0xE2, 0, 0, 0, 0, 0};
  EXPECT_TRUE(LPPData::validDeltaRecords(last, sizeof(last), 14, hasGPS));
  EXPECT_TRUE(hasGPS);
}

/// Humidity samples use one byte in half-percent units and deltas use two in tenths.
TEST(SensorHistory, HumiditySamplesAndSubscriptionDeltasUseTheirWireWidths) {
  const uint8_t sample[] = {1, LPP_RELATIVE_HUMIDITY, 100, 2, LPP_TEMPERATURE, 0, 215};
  const uint8_t type = sample[1];
  EXPECT_FLOAT_EQ(LPPData::getFloat(sample + 2, LPPData::getDataSize(type),
                                    LPPData::getMultiplier(type), false), 50.0f);
  LPPReader reader(sample, sizeof(sample));
  uint8_t channel, field;
  ASSERT_TRUE(reader.readHeader(channel, field));
  reader.skipData(field);
  ASSERT_TRUE(reader.readHeader(channel, field));
  EXPECT_EQ(channel, 2);
  EXPECT_EQ(field, LPP_TEMPERATURE);

  const uint8_t delta[] = {1, LPP_RELATIVE_HUMIDITY, 0, 15};
  bool gps;
  EXPECT_TRUE(LPPData::validDeltaRecords(delta, sizeof(delta), 14, gps));
  EXPECT_FALSE(LPPData::validDeltaRecords(delta, sizeof(delta) - 1, 14, gps));
  EXPECT_FLOAT_EQ(LPPData::getFloat(delta + 2, LPPData::getDeltaSize(type),
                                    LPPData::getDeltaMultiplier(type), false), 1.5f);
}

/// Run sample retention and clock rollover checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
