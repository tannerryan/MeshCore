#pragma once

#include "ConfigSerializer.h"
#include "SettingsValidation.h"

/// Radio fields shared by companion, repeater, room and sensor nodes.
struct RadioSettings {
  float freq = 0;  // MHz
  float bw = 0;    // kHz
  float airtime_factor = 0;
  float rx_delay_base = 0;
  float tx_delay_factor = 0;
  float direct_tx_delay_factor = 0;
  uint8_t sf = 0;
  uint8_t cr = 0;
  int8_t tx_power_dbm = 0;
  uint8_t cad_enabled = 0;
  uint8_t interference_threshold = 0;  // dB above the noise floor, zero disables the check
#ifdef RX_BOOSTED_GAIN
  uint8_t rx_boosted_gain = RX_BOOSTED_GAIN;
#else
  uint8_t rx_boosted_gain = 0;
#endif
  uint8_t agc_reset_interval = settings::DefaultAgcResetSeconds / 4;
  uint8_t path_hash_mode = 1;  // 0, 1 and 2 encode one, two and three bytes per hop
  uint8_t multi_acks = 0;
};

/// Serialize the node's radio fields and track pending CLI edits.
class CommonRadioPrefs : public ConfigSerializer {
  RadioSettings* _parent;

protected:
  /// Bind radio fields to their serialized keys.
  void structure() override {
    def("freq", _parent->freq, 6);
    def("bw", _parent->bw, 6);
    def("sf", _parent->sf);
    def("cr", _parent->cr);
    def("cad", _parent->cad_enabled);
    defRange("int_thr", _parent->interference_threshold, 255);
    def("rxgain", _parent->rx_boosted_gain);
    def("tx", _parent->tx_power_dbm);
    def("airtime_factor", _parent->airtime_factor, 6);
    defRange("rxdelay", _parent->rx_delay_base, 0, settings::MaxRxDelay);
    def("f_txdelay", _parent->tx_delay_factor);
    def("d_txdelay", _parent->direct_tx_delay_factor);
    def("agc_int", _parent->agc_reset_interval);
    defOrDefault("hash_mode", _parent->path_hash_mode, 2, 1);
    defRange("multi_ack", _parent->multi_acks, 1);
  }

public:
  /// Borrow the enclosing node's radio settings.
  explicit CommonRadioPrefs(RadioSettings* parent) : _parent(parent) { }

  float getFreq() const { return _parent->freq; }
  void setFreq(float f) { _parent->freq = f; markDirty(); }
  float getBandwidth() const { return _parent->bw; }
  void setBandwidth(float bw) { _parent->bw = bw; markDirty(); }
  uint8_t getSpreadFactor() const { return _parent->sf; }
  void setSpreadFactor(uint8_t sf) { _parent->sf = sf; markDirty(); }
  uint8_t getCodingRate() const { return _parent->cr; }
  void setCodingRate(uint8_t cr) { _parent->cr = cr; markDirty(); }
  float getAirtimeFactor() const { return _parent->airtime_factor; }
  void setAirtimeFactor(float af) { _parent->airtime_factor = af; markDirty(); }
  bool isCadEnabled() const { return _parent->cad_enabled; }
  void setCadEnabled(bool en) { _parent->cad_enabled = en; markDirty(); }
  uint8_t getIntThresh() const { return _parent->interference_threshold; }
  void setIntThresh(uint8_t t) { _parent->interference_threshold = t; markDirty(); }
  uint8_t getRxGain() const { return _parent->rx_boosted_gain; }
  void setRxGain(uint8_t g) { _parent->rx_boosted_gain = g; markDirty(); }
  int8_t getTxPower() const { return _parent->tx_power_dbm; }
  void setTxPower(int8_t dbm) { _parent->tx_power_dbm = dbm; markDirty(); }
  float getRxDelay() const { return _parent->rx_delay_base; }
  void setRxDelay(float d) { _parent->rx_delay_base = d; markDirty(); }
  uint16_t getAgcResetInt() const { return _parent->agc_reset_interval * 4; }
  /// Store AGC interval rounded down to four-second steps.
  void setAgcResetInt(uint16_t secs) { _parent->agc_reset_interval = secs / 4; markDirty(); }
  uint8_t getHashMode() const { return _parent->path_hash_mode; }
  void setHashMode(uint8_t m) { _parent->path_hash_mode = m; markDirty(); }
  uint8_t getMultiAcks() const { return _parent->multi_acks; }
  void setMultiAcks(uint8_t m) { _parent->multi_acks = m; markDirty(); }
  float getFloodTxDelay() const { return _parent->tx_delay_factor; }
  void setFloodTxDelay(float d) { _parent->tx_delay_factor = d; markDirty(); }
  float getDirectTxDelay() const { return _parent->direct_tx_delay_factor; }
  void setDirectTxDelay(float d) { _parent->direct_tx_delay_factor = d; markDirty(); }

  /// Handle a recognized radio CLI command and write its response.
  bool handleCommand(const char* command, uint32_t sender_timestamp, char* reply);
};
