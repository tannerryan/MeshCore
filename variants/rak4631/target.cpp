#include <Arduino.h>
#include <Adafruit_nRFCrypto.h>
#include "target.h"
#include <helpers/ArduinoHelpers.h>

RAK4631Board board;

#ifndef PIN_USER_BTN
  #define PIN_USER_BTN (-1)
#endif

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
  MomentaryButton user_btn(PIN_USER_BTN, 1000, true, true);

  #if defined(PIN_USER_BTN_ANA)
  MomentaryButton analog_btn(PIN_USER_BTN_ANA, 1000, 20);
  #endif
  UITask ui_task(&board, &display);
#endif

RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY, SPI);

WRAPPER_CLASS radio_driver(radio, board);

VolatileRTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);

#if ENV_INCLUDE_GPS
  #include <helpers/sensors/RakLocationProvider.h>
  #ifdef GPS_RAIL_POWER_CONTROL
  #ifdef ETHERNET_ENABLED
    #error "GPS_RAIL_POWER_CONTROL would cut the RAK13800's power, which also comes from WB_IO2"
  #endif
  // WB_IO2 switches the 3V3_S rail shared by the serial GPS and other modules.
  RefCountedDigitalPin gps_rail(WB_IO2);
  RakI2cGpsDriver gps_driver(Wire, &gps_rail);
  RakLocationProvider location(gps_driver, &rtc_clock, Serial1, &gps_rail);
  #else
  RakI2cGpsDriver gps_driver;
  RakLocationProvider location(gps_driver, &rtc_clock);
  #endif
  EnvironmentSensorManager sensors(location);
#else
  EnvironmentSensorManager sensors;
#endif

void radio_init() {
  rtc_clock.begin(Wire);
  while (!radio.std_init(&SPI)) {
    radio_driver.recordInitFailure();
    delay(30000);
  }
  radio_driver.recordInitSuccess();
}

mesh::LocalIdentity radio_new_identity() {
  /// Adapt the Nordic random generator to the mesh identity constructor.
  struct HardwareRandom final : mesh::RNG {
    /// Fill the requested bytes or halt after three failed attempts.
    void random(uint8_t* dest, size_t size) override {
      for (int attempt = 0; attempt < 3; ++attempt) {
        if (nRFCrypto.Random.generate(dest, static_cast<uint16_t>(size))) return;
        delay(10);
      }
      Serial.println("Identity generation failed: hardware entropy unavailable");
      for (;;) delay(1000);
    }
  } rng;
  return mesh::LocalIdentity(&rng);
}
