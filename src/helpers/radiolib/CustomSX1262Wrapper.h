#pragma once

#include "CustomSX1262.h"
#include "RadioLibWrappers.h"
#include "SX126xReset.h"

#ifndef USE_SX1262
#define USE_SX1262
#endif

/// Adapt SX1262 timing, signal measurements and gain control to the mesh radio interface.
class CustomSX1262Wrapper : public RadioLibWrapper {
public:
  /// Borrow the SX1262 and board for the lifetime of this adapter.
  CustomSX1262Wrapper(CustomSX1262& radio, mesh::MainBoard& board) : RadioLibWrapper(radio, board) { }

protected:
  /// Apply modulation and preamble settings, then refresh both receive deadlines on success.
  bool applyParams(float freq, float bw, uint8_t sf, uint8_t cr) override {
    auto* radio = static_cast<CustomSX1262*>(_radio);
    if (radio->setFrequency(freq) != RADIOLIB_ERR_NONE ||
        radio->setSpreadingFactor(sf) != RADIOLIB_ERR_NONE ||
        radio->setBandwidth(bw) != RADIOLIB_ERR_NONE ||
        radio->setCodingRate(cr) != RADIOLIB_ERR_NONE || !updatePreamble(sf)) return false;
    PacketMillis pm = calcMaxPacketMillis(sf, bw, cr, preambleLengthForSF(sf));
    ((CustomSX1262 *)_radio)->setPreambleMillis(pm.preambleMillis);
    ((CustomSX1262 *)_radio)->setMaxPayloadMillis(pm.payloadMillis);
    return true;
  }

public:
  /// Read the last header CRC flag, defaulting to present if the driver leaves it unchanged.
  bool lastRxHadCRC() override {
    bool crc = true;
    ((CustomSX1262 *)_radio)->getLoRaRxHeaderInfo(NULL, &crc);
    return crc;
  }
  /// Check for an unexpired SX1262 preamble or valid header.
  bool isReceivingPacket() override { 
    return ((CustomSX1262 *)_radio)->isReceiving();
  }
  /// Read the current channel RSSI in dBm.
  float getCurrentRSSI() override {
    return ((CustomSX1262 *)_radio)->getRSSI(false);
  }
  /// Return the last packet RSSI in dBm.
  float getLastRSSI() const override { return ((CustomSX1262 *)_radio)->getRSSI(); }
  /// Return the last packet signal-to-noise ratio in dB.
  float getLastSNR() const override { return ((CustomSX1262 *)_radio)->getSNR(); }

  /// Score a packet using the spreading factor at reception, including across a retune.
  float packetScore(float snr, int packet_len) override {
    int sf = receiveScoreSF(((CustomSX1262 *)_radio)->spreadingFactor);
    return packetScoreInt(snr, sf, packet_len);
  }
  /// Return the active SX1262 spreading factor.
  uint8_t getSpreadingFactor() const override { return ((CustomSX1262 *)_radio)->spreadingFactor; }
  /// Request SX1262 sleep without retaining the radio configuration.
  virtual void powerOff() override {
    ((CustomSX1262 *)_radio)->sleep(false);
  }

  /// Advertise hardware support for boosted reception.
  bool supportsRxBoostedGain() const override { return true; }
  /// Change SX1262 receive gain and report driver success.
  bool setRxBoostedGainMode(bool en) override {
    return ((CustomSX1262 *)_radio)->setRxBoostedGainMode(en) == RADIOLIB_ERR_NONE;
  }
  /// Check the SX1262 receive gain register.
  bool getRxBoostedGainMode() const override {
    return ((CustomSX1262 *)_radio)->getRxBoostedGainMode();
  }

  /// Recalibrate the SX1262 and reapply the current receive gain.
  void doResetAGC() override { sx126xResetAGC((SX126x *)_radio, getRxBoostedGainMode()); }
};
