#pragma once

#include <RadioLib.h>

/// Recalibrate the SX126x after a verified wake and reapply its receive settings.
inline bool sx126xResetAGC(SX126x* radio, bool rx_boost_gain) {
  if (radio->sleep(true) != RADIOLIB_ERR_NONE) return false;
  // RadioLib's delay(1) may finish before one millisecond on tick-based cores.
  radio->mod->hal->delayMicroseconds(1000);
  bool awake = false;
  for (int attempt = 0; attempt < 3 && !awake; ++attempt) {
    // An NSS edge wakes the chip. Wait for BUSY to clear before the first command.
    radio->mod->SPIwriteStream(RADIOLIB_SX126X_CMD_NOP, nullptr, 0, false, false);
    for (int i = 0; i < 60; ++i) {
      if (!radio->mod->hal->digitalRead(radio->mod->getGpio())) {
        awake = true;
        break;
      }
      radio->mod->hal->delayMicroseconds(50);
    }
  }
  if (!awake || radio->standby(RADIOLIB_SX126X_STANDBY_RC, false) != RADIOLIB_ERR_NONE) return false;

  uint8_t calData = RADIOLIB_SX126X_CALIBRATE_ALL;
  radio->mod->SPIwriteStream(RADIOLIB_SX126X_CMD_CALIBRATE, &calData, 1, true, false);
  radio->mod->hal->delay(5);
  uint32_t start = millis();
  while (radio->mod->hal->digitalRead(radio->mod->getGpio())) {
    if (millis() - start > 50) return false;
    radio->mod->hal->yield();
  }

  radio->calibrateImage(radio->freqMHz);

#ifdef SX126X_DIO2_AS_RF_SWITCH
  radio->setDio2AsRfSwitch(SX126X_DIO2_AS_RF_SWITCH);
#endif
  radio->setRxBoostedGainMode(rx_boost_gain);
#ifdef SX126X_REGISTER_PATCH
  uint8_t r_data = 0;
  radio->readRegister(0x8B5, &r_data, 1);
  r_data |= 0x01;
  radio->writeRegister(0x8B5, &r_data, 1);
#endif
  return true;
}
