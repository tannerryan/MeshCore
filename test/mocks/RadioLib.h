#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

using std::max;
using std::min;

constexpr int RADIOLIB_ERR_NONE = 0;
constexpr int RADIOLIB_ERR_LORA_HEADER_DAMAGED = -1;
constexpr int RADIOLIB_CHANNEL_FREE = 0;

class PhysicalLayer {
public:
  void (*onPacket)() = nullptr;
  unsigned rxStarts = 0;
  unsigned airtimeCalls = 0;
  uint32_t airtimePerByteUs = 1000;
  int16_t airtimeError = RADIOLIB_ERR_NONE;
  int16_t rxError = RADIOLIB_ERR_NONE;
  int16_t readError = RADIOLIB_ERR_NONE;
  bool completeOnRxStart = false;
  bool completeOnTxStart = false;
  size_t packetLength = 0;

  void setPacketReceivedAction(void (*action)()) { onPacket = action; }
  unsigned txStarts = 0;
  int16_t setPreambleLength(uint16_t) { return 0; }
  uint32_t random(uint32_t) { return 0; }
  int16_t setOutputPower(int8_t) { return 0; }
  bool completeInStandby = false;
  void standby() {
    if (completeInStandby && onPacket) {
      completeInStandby = false;
      onPacket();
    }
  }
  void sleep() {}
  int16_t startReceive() {
    ++rxStarts;
    if (completeOnRxStart && onPacket) onPacket();
    return rxError;
  }
  size_t getPacketLength() { return packetLength; }
  int16_t readData(uint8_t* bytes, size_t len) {
    std::memset(bytes, 0, len);
    return readError;
  }
  uint32_t getTimeOnAir(int len) {
    ++airtimeCalls;
    if (airtimeError != RADIOLIB_ERR_NONE) return airtimeError;
    return len * airtimePerByteUs;
  }
  int16_t startTransmit(const uint8_t*, size_t) {
    ++txStarts;
    if (completeOnTxStart && onPacket) onPacket();
    return RADIOLIB_ERR_NONE;
  }
  void finishTransmit() {}
  int16_t scanChannel() { return RADIOLIB_CHANNEL_FREE; }
  float getRSSI() const { return 0; }
  float getSNR() const { return 0; }
};
