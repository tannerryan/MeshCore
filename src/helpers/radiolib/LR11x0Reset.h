#pragma once

#include <RadioLib.h>

/// Recalibrate the LR11x0 around its operating frequency in MHz and reapply receive gain.
inline void lr11x0ResetAGC(LR11x0* radio, float freqMHz, bool rx_boost_gain) {
  radio->sleep(true, 0);
  radio->standby(RADIOLIB_LR11X0_STANDBY_RC, true);

  radio->calibrate(RADIOLIB_LR11X0_CALIBRATE_ALL);

  radio->calibrateImageRejection(freqMHz - 4.0f, freqMHz + 4.0f);

  radio->setRxBoostedGainMode(rx_boost_gain);
}
