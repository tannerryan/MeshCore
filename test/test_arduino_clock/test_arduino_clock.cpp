#include <gtest/gtest.h>

namespace {
using TickType_t = uint32_t;
constexpr uint32_t configTICK_RATE_HZ = 1024;
/// Synthetic FreeRTOS timeout state for tick rollover tests.
struct TimeOut_t {
  int32_t xOverflowCount;
  TickType_t xTimeOnEntering;
};
uint64_t sdkTicks;

/// Capture the synthetic RTOS tick deadline.
void vTaskSetTimeOutState(TimeOut_t* stamp) {
  stamp->xOverflowCount = sdkTicks >> 32;
  stamp->xTimeOnEntering = sdkTicks;
}

/// Convert synthetic RTOS ticks to milliseconds.
uint64_t tick2ms(TickType_t ticks) {
  return static_cast<uint64_t>(ticks) * 1000 / configTICK_RATE_HZ;
}

}

/// Accept a seed for the deterministic random stub.
void randomSeed(long) {}
/// Fill the test buffer with deterministic random bytes.
long random(long, long) { return 0; }

#define NRF52_PLATFORM
#include "helpers/ArduinoHelpers.h"
#undef NRF52_PLATFORM

/// Verify arduino clock uptime does not depend on polling or wall time.
TEST(ArduinoClock, UptimeDoesNotDependOnPollingOrWallTime) {
  VolatileRTCClock rtc;
  for (uint32_t day : {0U, 50U, 150U, 365U, 0U}) {
    sdkTicks = uint64_t(day) * 86400 * configTICK_RATE_HZ;
    rtc.setCurrentTime(day % 2 ? 10 : 1800000000);
    EXPECT_EQ(arduinoUptimeMillis() / 1000, day * 86400U);
  }
}

/// Verify arduino clock extends native tick rollover at the real sdk boundary.
TEST(ArduinoClock, ExtendsNativeTickRolloverAtTheRealSdkBoundary) {
  VolatileRTCClock rtc;
  ArduinoMillis clock;
  sdkTicks = (UINT64_C(1) << 32) - 512;
  rtc.setCurrentTime(1800000000);
  const uint32_t before = clock.getMillis();

  sdkTicks += 1024;
  rtc.tick();
  EXPECT_EQ(static_cast<uint32_t>(clock.getMillis() - before), 1000U);
  EXPECT_EQ(rtc.getCurrentTime(), 1800000001U);
}

/// Verify arduino clock accumulates across repeated millisecond and tick rollovers.
TEST(ArduinoClock, AccumulatesAcrossRepeatedMillisecondAndTickRollovers) {
  VolatileRTCClock rtc;
  sdkTicks = 0;
  rtc.setCurrentTime(1800000000);

  for (uint32_t day = 1; day <= 1500; ++day) {
    sdkTicks += UINT64_C(86400) * configTICK_RATE_HZ;
    rtc.tick();
    ASSERT_EQ(rtc.getCurrentTime(), 1800000000U + day * 86400U);
  }
}

/// Run this host test suite and return its result.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
