
#define RADIOLIB_STATIC_ONLY 1
#include <helpers/MonotonicMillis.h>
#include "RadioLibWrappers.h"
#include <Arduino.h>

namespace {
/// Track the radio operation that owns the shared completion interrupt.
enum class Mode { Idle, Rx, Tx };
Mode mode = Mode::Idle;
volatile bool irq_ready = false;
volatile bool repliesEnabled = false;
volatile bool localCompletion = true;
bool rxRepliesArmed = false;
bool txCompletionConsumed = false;

constexpr unsigned NoiseFloorSamples = 64;
constexpr int NoiseFloorThreshold = 14;
constexpr uint32_t RxRetryIntervalMs = 100;
}

/// Latch a completion and whether replies were disabled when the interrupt fired.
static
#ifdef ESP32
  IRAM_ATTR
#endif
void setFlag() {
  if (!irq_ready) localCompletion = !repliesEnabled;
  irq_ready = true;
}

/// Preserve a completed receive before an operation can clear its radio flag.
static void latchRxCompletion(PhysicalLayer* radio) {
  if (mode == Mode::Idle) {
    if (irq_ready && radio->checkIrq(RADIOLIB_IRQ_RX_DONE) != 1) irq_ready = false;
    return;
  }
  if (mode != Mode::Rx || (!irq_ready && digitalRead(radio->getMod()->getIrq()) != HIGH)) return;
  if (radio->checkIrq(RADIOLIB_IRQ_RX_DONE) == 1) {
    const bool missedCallback = !irq_ready;
    irq_ready = true;
    if (missedCallback) localCompletion = !rxRepliesArmed || !repliesEnabled;
  } else {
    irq_ready = false;
  }
}

void RadioLibWrapper::disableTx() {
  repliesEnabled = false;
  rxRepliesArmed = false;
  if (irq_ready) localCompletion = true;
  restorePending = false;
  setTxAllowed(false);
}

bool RadioLibWrapper::authorize(const LoRaProfile& p) {
  if (!ready(p)) return false;
  latchRxCompletion(_radio);
  setTxAllowed(true);
  repliesEnabled = txAllowed();
  return repliesEnabled;
}

void RadioLibWrapper::begin() {
  disableTx();
  paramsValid = powerValid = paramsPending = powerPending = false;
  mode = Mode::Idle;
  localCompletion = true;
  rxRepliesArmed = false;
  txCompletionConsumed = false;
  irq_ready = _board->getStartupReason() == BD_STARTUP_RX_PACKET;
  _rx_start_failed = false;
  _radio->setPacketReceivedAction(setFlag);
  updatePreamble(getSpreadingFactor());

  _noise_floor = 0;
  _threshold = 0;
  _cad_enabled = false;
  beginNoiseFloorCalibration(0);
}

void RadioLibWrapper::recordInitFailure() {
  pendingRecovery = Recovery::Startup;
  ++failedRecoveries;
}

void RadioLibWrapper::recordRecoverySuccess() {
  if (pendingRecovery == Recovery::None) return;
  ++recoveries;
  lastRecovery = pendingRecovery;
  pendingRecovery = Recovery::None;
}

void RadioLibWrapper::recordInitSuccess() { recordRecoverySuccess(); }

uint32_t RadioLibWrapper::receiverAgeSeconds(uint64_t now) const {
  if (!hasValidRx) return 0;
  const uint64_t seconds = (now >= lastValidRxMs ? now - lastValidRxMs : 0) / 1000;
  return seconds > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(seconds);
}

void RadioLibWrapper::formatReceiverHealth(char* out, size_t size) const {
  const char* reason = "none";
  if (lastRecovery == Recovery::Startup) reason = "startup";
  else if (lastRecovery == Recovery::ReceiveStart) reason = "rx-start";
  else if (lastRecovery == Recovery::Header) reason = "header";
  char age[12];
  if (hasValidRx) snprintf(age, sizeof(age), "%lu", static_cast<unsigned long>(receiverAgeSeconds(arduinoUptimeMillis())));
  else strcpy(age, "never");
  snprintf(out, size, "> rx:%lu age_s:%s rec:%lu last:%s fail:%lu",
           static_cast<unsigned long>(validRx), age, static_cast<unsigned long>(recoveries),
           reason, static_cast<unsigned long>(failedRecoveries));
}

uint32_t RadioLibWrapper::getRngSeed() {
  return _radio->random(0x7FFFFFFF);
}

void RadioLibWrapper::configure(const LoRaProfile& p, bool restore) {
  disableTx();
  if (!p.valid()) return;
  setParams(p.freq, p.bw, p.sf, p.cr);
  setTxPower(p.power);
  restorePending = restore;
  finishRestore();
}

void RadioLibWrapper::finishRestore() {
  if (!restorePending || paramsPending || powerPending) return;
  restorePending = false;
  authorize(applied);
}

bool RadioLibWrapper::setTxPower(int8_t dbm) {
  if (dbm != applied.power) disableTx();
  if (mode == Mode::Tx) {
    pendingPower = dbm;
    powerPending = true;
    return true;
  }
  powerValid = _radio->setOutputPower(dbm) == RADIOLIB_ERR_NONE;
  if (powerValid) applied.power = dbm;
  else disableTx();
  finishRestore();
  return powerValid;
}

bool RadioLibWrapper::setParams(float freq, float bw, uint8_t sf, uint8_t cr) {
  LoRaProfile next{freq, bw, sf, cr, applied.power};
  checkProfile(next);
  latchRxCompletion(_radio);
  // Standby can complete a pending RX interrupt while the bus is busy.
  if (mode != Mode::Tx && !irq_ready) {
    _radio->standby();
    latchRxCompletion(_radio);
  }
  if (mode == Mode::Tx || irq_ready) {
    pendingParams = {freq, bw, sf, cr};
    paramsPending = true;
    return true;
  }
  mode = Mode::Idle;
  _rx_start_failed = false;
  paramsPending = false;
  paramsValid = LoRaProfile::validParams(freq, bw, sf, cr) && applyParams(freq, bw, sf, cr);
  if (paramsValid) applied = next;
  else disableTx();
  finishRestore();
  max_packet_airtime_ms = 0;
  return paramsValid;
}

bool RadioLibWrapper::updatePreamble(uint8_t sf) {
  _preamble_sf = sf;
  max_packet_airtime_ms = 0;
  if (_radio->setPreambleLength(preambleLengthForSF(sf)) == RADIOLIB_ERR_NONE) return true;
  paramsValid = false;
  disableTx();
  return false;
}

void RadioLibWrapper::recoverHeaderError() {
  latchRxCompletion(_radio);
  if (mode != Mode::Rx || irq_ready) return;
  _radio->standby();
  latchRxCompletion(_radio);
  if (irq_ready) return;
  ++n_recv_errors;
  mode = Mode::Idle;
  pendingRecovery = Recovery::Header;
  startRecv();
}

void RadioLibWrapper::idle() {
  _radio->standby();
  mode = Mode::Idle;
  irq_ready = false;
  _rx_start_failed = false;
}

void RadioLibWrapper::beginNoiseFloorCalibration(int floor) {
  _floor_sample_limit = floor + NoiseFloorThreshold;
  _num_floor_samples = 0;
#ifndef NRF52_PLATFORM
  _floor_probes = 0;
#endif
  _floor_sample_sum = 0;
}

void RadioLibWrapper::triggerNoiseFloorCalibrate(int threshold) {
  _threshold = threshold;
#ifndef NRF52_PLATFORM
  _floor_probes = 0;
#endif
  if (_num_floor_samples >= NoiseFloorSamples && _floor_sample_sum == 0) {
    beginNoiseFloorCalibration(_noise_floor);
  }
}

bool RadioLibWrapper::doResetAGC() {
  _radio->sleep();  // warm sleep to reset analog frontend
  return true;
}

void RadioLibWrapper::resetAGC() {
  latchRxCompletion(_radio);
  if (mode == Mode::Tx || irq_ready) return;
  // A completion during the activity query must be read before sleep clears it.
  if (isReceivingPacket()) return;
  latchRxCompletion(_radio);
  if (irq_ready) return;

  if (!doResetAGC()) return;
  max_packet_airtime_ms = 0;
  mode = Mode::Idle;
  _rx_start_failed = false;

  // Keep the last estimate for interference checks, but let samples recover from a stuck low floor.
  beginNoiseFloorCalibration(0);
}

void RadioLibWrapper::loop() {
  if (mode == Mode::Rx && !irq_ready && _num_floor_samples < NoiseFloorSamples) {
#ifndef NRF52_PLATFORM
    // Bound idle polling between calibration requests without losing accepted samples.
    if (_floor_probes >= NoiseFloorSamples) return;
#endif
    if (isReceivingPacket() || irq_ready) return;
#ifndef NRF52_PLATFORM
    ++_floor_probes;
#endif
    const int rssi = getCurrentRSSI();
    if (rssi < _floor_sample_limit) {
      ++_num_floor_samples;
      _floor_sample_sum += rssi;
    }
  } else if (_num_floor_samples >= NoiseFloorSamples && _floor_sample_sum != 0) {
    const int average = _floor_sample_sum / static_cast<int32_t>(NoiseFloorSamples);
    _noise_floor = average < -120 ? -120 : average;
    _floor_sample_sum = 0;

    #ifdef MESH_DEBUG_NOISE_FLOOR
    MESH_DEBUG_PRINTLN("RadioLibWrapper: noise_floor = %d", (int)_noise_floor);
    #endif
  }
}

void RadioLibWrapper::startRecv() {
  if (_rx_start_failed && static_cast<uint32_t>(arduinoMonotonicMillis() - _last_rx_failure_ms) < RxRetryIntervalMs) return;

  // Clear the old completion flag before arming the radio. Its next IRQ can
  // arrive before startReceive returns.
  irq_ready = false;
  mode = Mode::Rx;
  rxRepliesArmed = repliesEnabled;
  const int err = _radio->startReceive();
  _rx_start_failed = err != RADIOLIB_ERR_NONE;
  if (_rx_start_failed) {
    if (pendingRecovery == Recovery::None) pendingRecovery = Recovery::ReceiveStart;
    ++failedRecoveries;
    mode = Mode::Idle;
    irq_ready = false;
    rxRepliesArmed = false;
    max_packet_airtime_ms = 0;
    _last_rx_failure_ms = arduinoMonotonicMillis();
    MESH_DEBUG_PRINTLN("RadioLibWrapper: error: startReceive(%d)", err);
  } else recordRecoverySuccess();
}

bool RadioLibWrapper::isInRecvMode() const {
  return mode == Mode::Rx;
}

int RadioLibWrapper::recvRaw(uint8_t* bytes, int sz) {
  if (mode == Mode::Tx) return 0;

  // A latched RX_DONE also covers a missed callback without probing a quiet radio.
  latchRxCompletion(_radio);

  int len = 0;
  if (irq_ready) {
    rxLocalOnly = localCompletion;
    irq_ready = false;
    len = _radio->getPacketLength();
    if (len > 0) {
      const bool complete = len <= sz;
      if (!complete) len = sz;
      int err = _radio->readData(bytes, len);
      if (err == RADIOLIB_ERR_NONE && !lastRxHadCRC()) {
        err = RADIOLIB_ERR_LORA_HEADER_DAMAGED;  // header says no CRC, so the payload was never checked
      }
      if (err != RADIOLIB_ERR_NONE) {
        MESH_DEBUG_PRINTLN("RadioLibWrapper: error: readData(%d)", err);
        len = 0;
        n_recv_errors++;
      } else {
#ifdef WITH_MQTT_OBSERVER
        completed = applied;
#endif
        n_recv++;
        if (complete) {
          ++validRx;
          lastValidRxMs = arduinoUptimeMillis();
          hasValidRx = true;
        }
      }
    }
    mode = Mode::Idle;
  }

  retunedAfterRx = len > 0 && paramsPending;
  if (retunedAfterRx) {
    previousRxTime = getEstAirtimeFor(len);
    previousRxSF = applied.sf;
  }
  if (mode == Mode::Idle && paramsPending) {
    setParams(pendingParams.frequency, pendingParams.bandwidth, pendingParams.sf, pendingParams.cr);
  }
  if (mode == Mode::Idle && !irq_ready) startRecv();
  return len;
}

uint32_t RadioLibWrapper::getEstAirtimeFor(int len_bytes) {
  if (len_bytes == MAX_TRANS_UNIT && max_packet_airtime_ms != 0) return max_packet_airtime_ms;

  // The maximum-frame estimate is a fallback when the queued frame cannot be estimated.
  // RadioLib can query the packet type over SPI to compute this estimate.
  const uint32_t airtime_us = _radio->getTimeOnAir(len_bytes);
  // RadioLib returns negative errors through its unsigned duration type.
  if (!airtime_us || airtime_us >= 0x80000000UL) return 0;
  const uint32_t airtime_ms = (airtime_us + 999) / 1000;
  if (len_bytes == MAX_TRANS_UNIT && !_rx_start_failed) {
    max_packet_airtime_ms = airtime_ms;
  }
  return airtime_ms;
}

bool RadioLibWrapper::startSendRaw(const uint8_t* bytes, int len) {
  if (!txAllowed() || paramsPending || powerPending || mode == Mode::Tx) return false;
  latchRxCompletion(_radio);
  if (irq_ready) return false;
  _board->onBeforeTransmit();
  latchRxCompletion(_radio);
  if (irq_ready) {
    _board->onAfterTransmit();
    return false;
  }
  irq_ready = false;
  mode = Mode::Tx;
  txCompletionConsumed = false;
  const int err = _radio->startTransmit((uint8_t *) bytes, len);
  if (err == RADIOLIB_ERR_NONE) return true;
  MESH_DEBUG_PRINTLN("RadioLibWrapper: error: startTransmit(%d)", err);
  idle();   // trigger another startRecv()
  _board->onAfterTransmit();
  return false;
}

bool RadioLibWrapper::isSendComplete() {
  if (mode == Mode::Tx && !txCompletionConsumed &&
      (irq_ready || digitalRead(_radio->getMod()->getIrq()) == HIGH)) {
    if (_radio->checkIrq(RADIOLIB_IRQ_TX_DONE) != 1) {
      irq_ready = false;
      return false;
    }
    irq_ready = false;
    txCompletionConsumed = true;
#ifdef WITH_MQTT_OBSERVER
    completed = applied;
#endif
    n_sent++;
    return true;
  }
  return false;
}

void RadioLibWrapper::onSendFinished() {
  _radio->finishTransmit();
  _board->onAfterTransmit();
  mode = Mode::Idle;
  irq_ready = false;
  _rx_start_failed = false;
  if (paramsPending) {
    paramsPending = false;
    setParams(pendingParams.frequency, pendingParams.bandwidth, pendingParams.sf, pendingParams.cr);
  }
  if (powerPending) {
    powerPending = false;
    setTxPower(pendingPower);
  }
}

bool RadioLibWrapper::isChannelActive() {
  // int.thresh: RSSI-based interference detection (relative to noise floor)
  if (_threshold != 0 && getCurrentRSSI() > _noise_floor + _threshold) return true;
  latchRxCompletion(_radio);
  if (irq_ready) return true;

  if (_cad_enabled) {
    if (!paramsValid) return true;
    // RadioLib scans four symbols on SX1262 and two on LR1110. Allow
    // another four plus scheduling margin without delaying a normal IRQ.
    const uint32_t timeout = 100 + static_cast<uint32_t>((8U << applied.sf) / applied.bw);
    bool free = false;
    if (_radio->startChannelScan() == RADIOLIB_ERR_NONE) {
      const uint32_t start = arduinoMonotonicMillis();
      const auto irq = _radio->getMod()->getIrq();
      while (digitalRead(irq) != HIGH && arduinoMonotonicMillis() - start < timeout) yield();
      if (digitalRead(irq) == HIGH) free = _radio->getChannelScanResult() == RADIOLIB_CHANNEL_FREE;
      else _radio->standby();
    }
    // Discard the CAD completion IRQ before restarting RX.
    mode = Mode::Idle;
    irq_ready = false;
    startRecv();
    if (irq_ready || !free) return true;
  }

  return false;
}

bool RadioLibWrapper::isReceiving() {
  latchRxCompletion(_radio);
  if (mode == Mode::Tx || irq_ready) return true;
  return isReceivingFrame() || isChannelActive();
}

bool RadioLibWrapper::isReceivingFrame() {
  const bool receiving = mode == Mode::Rx && isReceivingPacket();
  latchRxCompletion(_radio);
  return receiving || hasPendingReceive();
}

bool RadioLibWrapper::hasPendingReceive() const {
  return irq_ready && mode != Mode::Tx;
}

float RadioLibWrapper::getLastRSSI() const {
  return _radio->getRSSI();
}
float RadioLibWrapper::getLastSNR() const {
  return _radio->getSNR();
}

// Approximate SNR threshold per SF for successful reception (based on Semtech datasheets)
static float snr_threshold[] = {
    -7.5,  // SF7 needs at least -7.5 dB SNR
    -10,   // SF8 needs at least -10 dB SNR
    -12.5, // SF9 needs at least -12.5 dB SNR
    -15,  // SF10 needs at least -15 dB SNR
    -17.5,// SF11 needs at least -17.5 dB SNR
    -20   // SF12 needs at least -20 dB SNR
};

float RadioLibWrapper::packetScoreInt(float snr, int sf, int packet_len) {
  if (sf < 7 || sf > 12) return 0.0f;

  if (snr < snr_threshold[sf - 7]) return 0.0f;

  auto success_rate_based_on_snr = (snr - snr_threshold[sf - 7]) / 10.0;
  auto collision_penalty = 1 - (packet_len / 256.0);   // Assuming max packet of 256 bytes

  return max(0.0, min(1.0, success_rate_based_on_snr * collision_penalty));
}

PacketMillis RadioLibWrapper::calcMaxPacketMillis(uint8_t sf, float bw, uint8_t cr, uint8_t preambleSymbols) {
  if (sf < 5 || sf > 12 || !(bw >= 7.8f && bw <= 500.0f)) return {4000, 4000};
  // based on RadioLib's calculateTimeOnAir()
  uint32_t tsym_us = ((uint32_t)10000 << sf) / (bw * 10);
  uint32_t sfCoeff1_x4 = (sf == 5 || sf == 6) ? 25 : 17; // 6.25 : 4.25, semtech magic numbers to account for sync word + sfd

  // preamble + syncword + sfd + header
  uint32_t preamble_us = (((preambleSymbols + 8) * 4 + sfCoeff1_x4) * tsym_us) / 4;

  // 41.7 kHz is the rounded name of the SX1262's 125/3 kHz setting.
  const uint32_t symbol_us = ceilf((1000UL << sf) / (bw == 41.7f ? 125.0f / 3 : bw));
  const uint32_t block_nibbles = sf - (symbol_us >= 16000 ? 2 : 0);
  // Bound a 255-byte frame, two CRC bytes and all five explicit header nibbles at CR 4/8.
  constexpr uint32_t frame_nibbles = 2 * (MAX_TRANS_UNIT + 2) + 5;
  const uint32_t blocks = (frame_nibbles + block_nibbles - 1) / block_nibbles;
  const uint32_t max_payload_us = blocks * 8 * symbol_us;

  // RadioLib returns errors through its unsigned duration type.
  const uint32_t total_us = _radio->getTimeOnAir(MAX_TRANS_UNIT);
  const uint32_t estimate_us = total_us > preamble_us ? total_us - preamble_us : 0;
  const uint32_t rate = cr >= 5 && cr < 8 ? cr : 8;
  const uint32_t payload_us = estimate_us && estimate_us <= max_payload_us * rate / 8
      ? estimate_us * 8 / rate : max_payload_us;

  return PacketMillis {(preamble_us + 999) / 1000, (payload_us + 999) / 1000};
}
