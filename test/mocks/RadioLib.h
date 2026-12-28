#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <Arduino.h>

using std::max;
using std::min;

constexpr int RADIOLIB_ERR_NONE = 0;
constexpr int RADIOLIB_ERR_LORA_HEADER_DAMAGED = -1;
constexpr int RADIOLIB_CHANNEL_FREE = 0;
constexpr int RADIOLIB_IRQ_TX_DONE = 0;
constexpr int RADIOLIB_IRQ_RX_DONE = 1;

/// Provide the interrupt pin used by the physical-layer fixture.
class Module {
public:
  /// Return the synthetic DIO interrupt pin.
  uint32_t getIrq() const { return 1; }
};

/// Controllable RadioLib physical-layer double.
class PhysicalLayer {
public:
  Module module;
  /// Return the module connected to the simulated radio.
  Module* getMod() { return &module; }
  void (*onPacket)() = nullptr;
  unsigned rxStarts = 0;
  unsigned airtimeCalls = 0;
  uint32_t airtimePerByteUs = 1000;
  int16_t airtimeError = RADIOLIB_ERR_NONE;
  int16_t rxError = RADIOLIB_ERR_NONE;
  int16_t txError = RADIOLIB_ERR_NONE;
  int16_t readError = RADIOLIB_ERR_NONE;
  bool completeOnRxStart = false;
  bool completeOnTxStart = false;
  size_t packetLength = 0;
  uint8_t packetData[256]{};
  bool rxDone = false;
  bool txDone = false;
  unsigned sleeps = 0;

  /// Latch a receive completion, optionally delivering its callback.
  void completeRx(bool callback = true) {
    rxDone = true;
    g_mock_irq_high = true;
    if (callback && onPacket) onPacket();
  }
  /// Latch a transmit completion, optionally delivering its callback.
  void completeTx(bool callback = true) {
    txDone = true;
    g_mock_irq_high = true;
    if (callback && onPacket) onPacket();
  }
  /// Report the simulated chip completion flag.
  int16_t checkIrq(int irq) const {
    return irq == RADIOLIB_IRQ_RX_DONE ? rxDone : irq == RADIOLIB_IRQ_TX_DONE ? txDone : 0;
  }

  /// Install the simulated radio callback.
  void setPacketReceivedAction(void (*action)()) { onPacket = action; }
  unsigned txStarts = 0;
  uint8_t sentLastByte[8]{};
  /// Accept a simulated preamble length request.
  int16_t setPreambleLength(uint16_t) { return 0; }
  /// Return deterministic radio random data.
  uint32_t random(uint32_t) { return 0; }
  /// Accept a simulated radio power request.
  int16_t setOutputPower(int8_t) { return 0; }
  bool completeInStandby = false;
  bool standbyCallback = true;
  /// Enter simulated standby and optionally invoke a pending callback.
  void standby() {
    if (completeInStandby) {
      completeInStandby = false;
      completeRx(standbyCallback);
    }
  }
  /// Ignore radio sleep in this physical-layer stub.
  void sleep() { ++sleeps; rxDone = false; g_mock_irq_high = false; }
  /// Start simulated reception and count the attempt.
  int16_t startReceive() {
    ++rxStarts;
    rxDone = txDone = false;
    g_mock_irq_high = false;
    if (completeOnRxStart) completeRx();
    return rxError;
  }
  /// Return the simulated received packet length.
  size_t getPacketLength() { return packetLength; }
  /// Fill the receive buffer and return the configured radio result.
  int16_t readData(uint8_t* bytes, size_t len) {
    std::memcpy(bytes, packetData, len);
    rxDone = false;
    g_mock_irq_high = false;
    return readError;
  }
  /// Estimate test airtime and count the calculation.
  uint32_t getTimeOnAir(int len) {
    ++airtimeCalls;
    if (airtimeError != RADIOLIB_ERR_NONE) return airtimeError;
    return len * airtimePerByteUs;
  }
  /// Count a simulated radio send and invoke its optional callback.
  int16_t startTransmit(const uint8_t* bytes, size_t len) {
    if (txStarts < 8 && len) sentLastByte[txStarts] = bytes[len - 1];
    ++txStarts;
    rxDone = txDone = false;
    g_mock_irq_high = false;
    if (completeOnTxStart) completeTx();
    return txError;
  }
  /// Ignore transmit completion in this physical-layer stub.
  void finishTransmit() { txDone = false; g_mock_irq_high = false; }
  bool cadCompletes = true;
  /// Raise the CAD interrupt unless the test simulates a missing IRQ.
  int16_t startChannelScan() {
    g_mock_irq_high = cadCompletes;
    return RADIOLIB_ERR_NONE;
  }
  int16_t getChannelScanResult() { return RADIOLIB_CHANNEL_FREE; }
  /// Return the simulated RSSI value.
  float getRSSI() const { return 0; }
  /// Return the simulated SNR value.
  float getSNR() const { return 0; }
};
