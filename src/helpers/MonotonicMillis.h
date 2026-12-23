#pragma once

#include <Arduino.h>

#if defined(ARDUINO_ARCH_ESP32)
#include <esp_timer.h>
#endif

/// Returns milliseconds since boot, independent of wall time and polling.
inline uint64_t arduinoUptimeMillis() {
#if defined(NRF52_PLATFORM)
  static_assert(sizeof(TickType_t) == sizeof(uint32_t) && configTICK_RATE_HZ == 1024,
                "Update the millisecond rollover calculation for this FreeRTOS configuration");
  TimeOut_t ticks;
  vTaskSetTimeOutState(&ticks);
  constexpr uint64_t TickCycleMs = (UINT64_C(1) << 32) * 1000 / configTICK_RATE_HZ;
  return tick2ms(ticks.xTimeOnEntering) + static_cast<uint32_t>(ticks.xOverflowCount) * TickCycleMs;
#elif defined(ARDUINO_ARCH_ESP32)
  return esp_timer_get_time() / 1000;
#else
  return millis();
#endif
}

/// Returns the low 32 bits of monotonic milliseconds since boot.
inline uint32_t arduinoMonotonicMillis() {
#if defined(NRF52_PLATFORM)
  return static_cast<uint32_t>(arduinoUptimeMillis());
#else
  return millis();
#endif
}
