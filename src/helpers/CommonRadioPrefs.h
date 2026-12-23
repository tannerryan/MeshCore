#pragma once
#include "ConfigSerializer.h"
#include "KeyValueStore.h"

/// Shared radio-setting contract for CLI and serialized preferences.
class CommonRadioPrefs : public ConfigSerializer, public KeyValueStore {
protected:
  /// Construct through a concrete preferences class.
  CommonRadioPrefs() { }
public:
  /// Return radio center frequency in MHz.
  virtual float getFreq() const = 0;
  /// Set radio center frequency in MHz.
  virtual void setFreq(float f) = 0;

  /// Return radio bandwidth in kHz.
  virtual float getBandwidth() const = 0;
  /// Set radio bandwidth in kHz.
  virtual void setBandwidth(float bw) = 0;

  /// Return LoRa spreading factor.
  virtual uint8_t getSpreadFactor() const = 0;
  /// Set LoRa spreading factor.
  virtual void setSpreadFactor(uint8_t sf) = 0;

  /// Return LoRa coding-rate denominator.
  virtual uint8_t getCodingRate() const = 0;
  /// Set LoRa coding-rate denominator.
  virtual void setCodingRate(uint8_t cr) = 0;

  /// Return dimensionless airtime pacing factor.
  virtual float getAirtimeFactor() const = 0;
  /// Set dimensionless airtime pacing factor.
  virtual void setAirtimeFactor(float af) = 0;

  /// Return whether channel-activity detection is requested.
  virtual bool isCadEnabled() const = 0;
  /// Set channel-activity detection preference.
  virtual void setCadEnabled(bool en) = 0;

  /// Return raw radio interrupt threshold setting.
  virtual uint8_t getIntThresh() const = 0;
  /// Set raw radio interrupt threshold setting.
  virtual void setIntThresh(uint8_t t) = 0;

  /// Return boosted receive-gain preference.
  virtual uint8_t getRxGain() const = 0;
  /// Set boosted receive-gain preference.
  virtual void setRxGain(uint8_t g) = 0;

  /// Return requested transmit power in dBm.
  virtual int8_t getTxPower() const = 0;
  /// Set requested transmit power in dBm.
  virtual void setTxPower(int8_t dbm) = 0;

  /// Return dimensionless receive-delay base.
  virtual float getRxDelay() const = 0;
  /// Set dimensionless receive-delay base.
  virtual void setRxDelay(float d) = 0;

  /// Return the AGC-reset interval in seconds, rounded to four-second steps.
  virtual uint16_t getAgcResetInt() const = 0;
  /// Set the AGC-reset interval in seconds. Concrete preferences quantize it.
  virtual void setAgcResetInt(uint16_t secs) = 0;

  /// Return path hash mode, where 0, 1 and 2 encode one, two and three bytes.
  virtual uint8_t getHashMode() const = 0;
  /// Set path hash mode, preserving the role's validation responsibility.
  virtual void setHashMode(uint8_t m) = 0;

  /// Return the configured count of extra ACK transmissions.
  virtual uint8_t getMultiAcks() const = 0;
  /// Set the configured count of extra ACK transmissions.
  virtual void setMultiAcks(uint8_t m) = 0;

  /// Return dimensionless flood transmit-delay factor.
  virtual float getFloodTxDelay() const = 0;
  /// Set dimensionless flood transmit-delay factor.
  virtual void setFloodTxDelay(float d) = 0;

  /// Return dimensionless direct transmit-delay factor.
  virtual float getDirectTxDelay() const = 0;
  /// Set dimensionless direct transmit-delay factor.
  virtual void setDirectTxDelay(float d) = 0;

  /// Return front-end module receive-gain setting.
  virtual uint8_t getFEMRxGain() const = 0;
  /// Set front-end module receive-gain setting.
  virtual void setFEMRxGain(uint8_t g) = 0;

  /// Return front-end module transmit-gain setting.
  virtual uint8_t getFEMTxGain() const = 0;
  /// Set front-end module transmit-gain setting.
  virtual void setFEMTxGain(uint8_t g) = 0;

  /// Handle a recognized radio CLI command and write its response.
  bool handleCommand(const char* command, uint32_t sender_timestamp, char* reply);

  /// Apply a supported dynamic setting and mark preferences dirty.
  bool setByKey(const char* key, const char* value) override;
  /// Format a supported dynamic setting into value.
  bool getByKey(const char* key, char* value, size_t max_len) override;
};
