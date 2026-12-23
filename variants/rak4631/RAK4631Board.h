#pragma once

#include <MeshCore.h>
#include <Arduino.h>
#include <helpers/NRF52Board.h>

#define  PIN_VBAT_READ    5  // WisBlock battery divider output on P0.05 (AIN3).
#define  ADC_MULTIPLIER   (3 * 1.73 * 1.187 * 1000)  // Nominal millivolts at full scale for the battery divider.

/// Control the RF switch, optional buttons and battery input on the RAK4631.
class RAK4631Board : public NRF52BoardDCDC {
protected:
  /// Stop the peripherals, release BLE control of the LEDs and turn both LEDs off.
  void shutdownPeripherals() override;
#ifdef NRF52_POWER_MANAGEMENT
  /// Enter System OFF and arm voltage recovery for low battery or a blocked boot.
  void initiateShutdown(uint8_t reason) override;
#endif

public:
  /// Use the RAK4631 name for over-the-air updates.
  RAK4631Board() : NRF52Board("RAK4631_OTA") {}
  /// Initialize the DC/DC regulator, inputs and I2C before enabling the RF switch.
  void begin();

  #define BATTERY_SAMPLES 8

  /// Return the battery estimate in millivolts from the mean of eight 12-bit samples.
  uint16_t getBattMilliVolts() override {
    analogReadResolution(12);

    uint32_t raw = 0;
    for (int i = 0; i < BATTERY_SAMPLES; i++) {
      raw += analogRead(PIN_VBAT_READ);
    }
    raw = raw / BATTERY_SAMPLES;

    return (ADC_MULTIPLIER * raw) / 4096;
  }

  /// Return the board label reported to clients.
  const char* getManufacturerName() const override {
    return "RAK 4631";
  }
};
