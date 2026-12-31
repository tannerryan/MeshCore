#pragma once

#include <Dispatcher.h>
#include <helpers/LoRaProfile.h>
#include <RadioLib.h>

/// Deadlines in milliseconds for the preamble and payload phases of reception.
struct PacketMillis {
  uint32_t preambleMillis;  // preamble-detect -> header-valid deadline
  uint32_t payloadMillis;   // header-valid   -> rx-done deadline
};

/// Coordinate the mesh radio with RadioLib interrupts, profile changes and receiver recovery.
class RadioLibWrapper : public mesh::Radio {
  /// Identify the event that started a pending or completed receiver recovery.
  enum class Recovery : uint8_t { None, Startup, ReceiveStart, Header };
  LoRaProfile applied{};
#ifdef WITH_MQTT_OBSERVER
  LoRaProfile completed{};
#endif
  bool paramsValid = false, powerValid = false;
  bool restorePending = false;
  /// Attempt to restore transmission permission once deferred settings have settled.
  void finishRestore();
  /// Hold a deferred retune with frequency in MHz and bandwidth in kHz.
  struct RadioParams {
    float frequency;
    float bandwidth;
    uint8_t sf;
    uint8_t cr;
  };
  RadioParams pendingParams{};
  bool paramsPending = false;
  int8_t pendingPower = 0;
  bool powerPending = false;
  uint32_t previousRxTime = 0;
  uint8_t previousRxSF = 0;
  bool retunedAfterRx = false;
  uint32_t max_packet_airtime_ms = 0;
  uint64_t lastValidRxMs = 0;
  uint32_t validRx = 0, recoveries = 0, failedRecoveries = 0;
  Recovery pendingRecovery = Recovery::None, lastRecovery = Recovery::None;
  bool hasValidRx = false;
  /// Count a pending recovery once and retain its reason until the next success or reset.
  void recordRecoverySuccess();

protected:
  PhysicalLayer* _radio;
  mesh::MainBoard* _board;
  uint32_t n_recv, n_sent, n_recv_errors;
  int16_t _noise_floor = 0, _threshold, _floor_sample_limit;
  bool _cad_enabled;
  uint8_t _num_floor_samples;
  int32_t _floor_sample_sum;
  uint32_t _last_rx_failure_ms;
  bool _rx_start_failed;
  uint8_t _preamble_sf;
#ifndef NRF52_PLATFORM
  uint8_t _floor_probes;
#endif

  /// Start a fresh sample block using the supplied floor for filtering.
  void beginNoiseFloorCalibration(int floor);
  /// Enter standby and clear pending interrupt and receive retry flags.
  void idle();
  /// Restart reception after a damaged header unless a completion arrived during standby.
  void recoverHeaderError();
  /// Arm reception, spacing retries after a failed start by at least 100 ms.
  void startRecv();
  /// Score a packet from zero to one using SNR, spreading factor and byte length.
  float packetScoreInt(float snr, int sf, int packet_len);
  /// Check chip-specific preamble and header activity before disturbing reception.
  virtual bool isReceivingPacket() =0;
  /// Report whether the last header indicated a payload CRC. The base assumes one.
  virtual bool lastRxHadCRC() { return true; }
  /// Return false if recalibration was skipped and RX is still active.
  virtual bool doResetAGC();
  /// Apply the modulation settings and report whether all required changes succeeded.
  virtual bool applyParams(float freq, float bw, uint8_t sf, uint8_t cr) = 0;

public:
  /// Borrow the physical radio and board for the lifetime of the adapter.
  RadioLibWrapper(PhysicalLayer& radio, mesh::MainBoard& board)
    : _radio(&radio), _board(&board), _preamble_sf(0) {
    n_recv = n_sent = n_recv_errors = 0;
  }

  /// Disable transmission, register the shared completion interrupt and begin noise sampling.
  void begin() override;
  /// Count a failed initialization attempt and mark startup recovery pending.
  void recordInitFailure();
  /// Record startup recovery only if an earlier attempt failed.
  void recordInitSuccess();
  /// Format complete receptions, age in seconds or never, recovery counts and last success reason.
  void formatReceiverHealth(char* out, size_t size) const;
  /// Convert uptime in milliseconds to saturated seconds since the last complete read, or zero if unseen.
  uint32_t receiverAgeSeconds(uint64_t now) const;
  /// Count complete reads that fit the buffer and pass the adapter CRC check.
  uint32_t getValidReceptions() const { return validRx; }
  /// Return the number of completed recoveries since the last statistics reset.
  uint32_t getRecoveries() const { return recoveries; }
  /// Count failed initialization and receive-start attempts, including repeated failures.
  uint32_t getFailedRecoveries() const { return failedRecoveries; }
  /// Request sleep from the underlying radio.
  virtual void powerOff() { _radio->sleep(); }
  /// Return bytes read up to the buffer size, or zero if idle or rejected, then resume reception when possible.
  int recvRaw(uint8_t* bytes, int sz) override;
  /// Estimate airtime in milliseconds, returning zero for an invalid RadioLib duration.
  uint32_t getEstAirtimeFor(int len_bytes) override;
  /// Use the original receive airtime if a deferred retune followed the read.
  uint32_t receivedAirtime(int len) override { return retunedAfterRx ? previousRxTime : getEstAirtimeFor(len); }
  /// Start an authorized transmission only when no retune, power change or send is pending.
  bool startSendRaw(const uint8_t* bytes, int len) override;
  /// Consume a transmit completion interrupt and count the sent packet once.
  bool isSendComplete() override;
  /// Finish transmission, notify the board and apply deferred modulation and power changes.
  void onSendFinished() override;
  /// Check whether reception is armed.
  bool isInRecvMode() const override;
  /// Check interference, pending completion and optional hardware channel detection.
  bool isChannelActive();

  /// Treat transmission, a pending interrupt, packet reception or channel activity as busy.
  bool isReceiving() override;
  bool isReceivingFrame() override;
  /// Report an unread receive completion without probing the radio again.
  bool hasPendingReceive() const override;

#ifdef WITH_MQTT_OBSERVER
  /// Borrow the active modulation profile. Its requested power may still be pending.
  const LoRaProfile& appliedProfile() const { return applied; }
  /// Borrow the profile snapshot at packet completion. Copy it before the next completion.
  const LoRaProfile& completedProfile() const { return completed; }
  /// Score a received packet using the spreading factor at completion.
  float receptionScore(float snr, int length) { return packetScoreInt(snr, completed.sf, length); }
#endif
  /// Check whether a retune or power change is waiting for a safe transition.
  bool applyPending() const { return paramsPending || powerPending; }
  /// Report whether the requested output power is waiting for TX completion.
  bool powerApplyPending() const { return powerPending; }
  /// Report whether this power is already active and verified.
  bool powerApplied(int8_t dbm) const { return powerValid && !powerPending && applied.power == dbm; }
  /// Require a valid matching profile, successful settings and no deferred changes.
  bool ready(const LoRaProfile& p) const {
    return paramsValid && powerValid && !paramsPending && !powerPending && applied == p && p.valid();
  }
  /// Revoke transmission, cancel restoration and keep any pending reception local.
  void disableTx();
  /// Revoke transmission if the requested profile differs from the recorded one.
  void checkProfile(const LoRaProfile& p) {
    if (!(applied == p)) disableTx();
  }
  /// Return false for an unready profile. Otherwise request and report transmission permission.
  bool authorize(const LoRaProfile& p);
  /// Disable transmission, configure a valid profile and optionally restore permission when ready.
  void configure(const LoRaProfile& p, bool restore);
  /// Return whether the requested modulation applied or was deferred.
  bool setParams(float freq, float bw, uint8_t sf, uint8_t cr);
  /// Obtain a seed from the radio for the mesh scheduling generator.
  uint32_t getRngSeed();
  /// Return whether the requested output power applied or was deferred.
  bool setTxPower(int8_t dbm);

  /// Read instantaneous received power in dBm.
  virtual float getCurrentRSSI() =0;
  /// Return the configured spreading factor, defaulting to the build setting.
  virtual uint8_t getSpreadingFactor() const { return LORA_SF; }
  /// Choose 32 preamble symbols through SF8 and 16 above it.
  static uint16_t preambleLengthForSF(uint8_t sf) { return sf <= 8 ? 32 : 16; }
  /// Set the preamble for this spreading factor and revoke transmission if it fails.
  bool updatePreamble(uint8_t sf);
  /// Estimate preamble and maximum payload deadlines in milliseconds for the selected LoRa settings.
  PacketMillis calcMaxPacketMillis(uint8_t sf, float bw, uint8_t cr, uint8_t preambleSymbols);
  /// Return the estimated noise floor in dBm, initially zero.
  int getNoiseFloor() const override { return _noise_floor; }
  /// Set the interference threshold above the noise floor and restart a completed calibration.
  void triggerNoiseFloorCalibrate(int threshold) override;
  /// Enable or bypass hardware channel activity detection.
  void setCADEnabled(bool enable) override { _cad_enabled = enable; }
  /// Check whether CAD or the interference threshold needs updating.
  bool channelSettingsPending(bool cad, int threshold) const override {
    return cad != _cad_enabled || threshold != _threshold;
  }
  /// Reset gain and noise sampling only when no send, reception or completion is active.
  void resetAGC() override;

  /// Sample idle receive power and update the noise floor after 64 accepted samples.
  void loop() override;

  /// Count successful packet reads, including reads clipped to the supplied buffer.
  uint32_t getPacketsRecv() const { return n_recv; }
  /// Count failed reads, missing CRCs and header errors handled by the recovery path.
  uint32_t getPacketsRecvErrors() const { return n_recv_errors; }
  /// Count transmit completions consumed by the dispatcher.
  uint32_t getPacketsSent() const { return n_sent; }
  /// Clear packet and recovery counters, reception age and pending and completed recovery reasons.
  void resetStats() {
    n_recv = n_sent = n_recv_errors = validRx = recoveries = failedRecoveries = 0;
    hasValidRx = false;
    pendingRecovery = lastRecovery = Recovery::None;
  }

  /// Return the last packet RSSI in dBm.
  virtual float getLastRSSI() const override;
  /// Return the last packet signal-to-noise ratio in dB.
  virtual float getLastSNR() const override;

  /// Score a packet using the spreading factor at reception, including across a retune.
  float packetScore(float snr, int packet_len) override {
    const uint8_t sf = retunedAfterRx ? previousRxSF : getSpreadingFactor();
    return packetScoreInt(snr, sf, packet_len);
  }

  /// Report whether this adapter supports boosted receive gain.
  virtual bool supportsRxBoostedGain() const { return false; }
  /// Request boosted receive gain, returning false when unsupported.
  virtual bool setRxBoostedGainMode(bool) { return false; }
  /// Report whether boosted receive gain is enabled.
  virtual bool getRxBoostedGainMode() const { return false; }
  
};
