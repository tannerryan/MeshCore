#pragma once

#include "CustomLR1110.h"
#include "RadioLibWrappers.h"
#include "LR11x0Reset.h"

/// Adapt LR1110 receive recovery, measurements and airtime to the mesh radio interface.
class CustomLR1110Wrapper : public RadioLibWrapper {
public:
  /// Borrow the LR1110 and board for the lifetime of this adapter.
  CustomLR1110Wrapper(CustomLR1110& radio, mesh::MainBoard& board) : RadioLibWrapper(radio, board) { }

protected:
  /// Apply modulation and preamble settings, then refresh both receive deadlines on success.
  bool applyParams(float freq, float bw, uint8_t sf, uint8_t cr) override {
    auto* radio = static_cast<CustomLR1110*>(_radio);
    if (radio->setFrequency(freq) != RADIOLIB_ERR_NONE ||
        radio->setSpreadingFactor(sf) != RADIOLIB_ERR_NONE ||
        radio->setBandwidth(bw) != RADIOLIB_ERR_NONE ||
        radio->setCodingRate(cr) != RADIOLIB_ERR_NONE || !updatePreamble(sf)) return false;
    PacketMillis pm = calcMaxPacketMillis(sf, bw, cr, preambleLengthForSF(sf));
    ((CustomLR1110 *)_radio)->setPreambleMillis(pm.preambleMillis);
    ((CustomLR1110 *)_radio)->setMaxPayloadMillis(pm.payloadMillis);
    return true;
  }

public:
  /// Read the last header CRC flag, defaulting to present if the driver leaves it unchanged.
  bool lastRxHadCRC() override {
    bool crc = true;
    ((CustomLR1110 *)_radio)->getLoRaRxHeaderInfo(NULL, &crc);
    return crc;
  }
  /// Report receive activity and keep the channel busy during damaged header recovery.
  bool isReceivingPacket() override {
    bool damaged = false;
    const bool busy = static_cast<CustomLR1110*>(_radio)->isReceiving(damaged);
    if (damaged) {
      recoverHeaderError();
      return true;
    }
    return busy;
  }
  /// Read instantaneous RSSI in dBm with an initial fallback of -110.
  float getCurrentRSSI() override {
    float rssi = -110;
    ((CustomLR1110 *)_radio)->getRssiInst(&rssi);
    return rssi;
  }

  /// Clamp nonzero airtime estimates to a minimum of 200 ms.
  uint32_t getEstAirtimeFor(int len_bytes) override {
    auto airtime = RadioLibWrapper::getEstAirtimeFor(len_bytes);
    return airtime && airtime < 200 ? 200 : airtime;
  }

  /// Finish transmission and reapply the preamble for the active spreading factor.
  void onSendFinished() override {
    RadioLibWrapper::onSendFinished();
    updatePreamble(getSpreadingFactor());
  }

  /// Return the last packet RSSI in dBm.
  float getLastRSSI() const override { return ((CustomLR1110 *)_radio)->getRSSI(); }
  /// Return the last packet signal-to-noise ratio in dB.
  float getLastSNR() const override { return ((CustomLR1110 *)_radio)->getSNR(); }

  /// Return the active LR1110 spreading factor.
  uint8_t getSpreadingFactor() const override { return ((CustomLR1110 *)_radio)->getSpreadingFactor(); }
  
  /// Advertise hardware support for boosted reception.
  bool supportsRxBoostedGain() const override { return true; }
  /// Change LR1110 receive gain and report driver success.
  bool setRxBoostedGainMode(bool en) override {
    return ((CustomLR1110 *)_radio)->setRxBoostedGainMode(en) == RADIOLIB_ERR_NONE;
  }
  /// Return the last gain setting accepted by the LR1110.
  bool getRxBoostedGainMode() const override {
    return ((CustomLR1110 *)_radio)->getRxBoostedGainMode();
  }

  /// Recalibrate at the current frequency and restore the cached receive gain.
  bool doResetAGC() override {
    lr11x0ResetAGC((LR11x0 *)_radio, ((CustomLR1110 *)_radio)->getFreqMHz(), getRxBoostedGainMode());
    return true;
  }
};
