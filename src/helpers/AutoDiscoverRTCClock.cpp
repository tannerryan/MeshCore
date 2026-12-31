#include "AutoDiscoverRTCClock.h"
#include "RTClib.h"
#include <Melopero_RV3028.h>
#include "RTC_RX8130CE.h"

namespace {
RTC_DS3231 ds3231;
Melopero_RV3028 rv3028;
RTC_PCF8563 pcf8563;
RTC_RX8130CE rx8130;

enum Clock : uint8_t { DS3231, RV3028, PCF8563, RX8130 };
struct Registers {
  uint8_t address, calendar, status, invalid, day, month;
};
constexpr Registers clocks[] = {
    {0x68, 0x00, 0x0f, 0x80, 4, 5},  // DS3231 oscillator-stop flag
    {0x52, 0x00, 0x0e, 0x01, 4, 5},  // RV3028 power-on-reset flag
    {0x51, 0x02, 0x02, 0x80, 3, 5},  // PCF8563 voltage-low bit in seconds
    {0x32, 0x10, 0x1d, 0x02, 4, 5},  // RX8130 voltage-low flag
};

/// Read one coherent calendar or status register over I2C.
bool readRegisters(TwoWire& wire, uint8_t address, uint8_t reg, uint8_t* data, uint8_t size) {
  wire.beginTransmission(address);
  wire.write(reg);
  if (wire.endTransmission(false) != 0 || wire.requestFrom(address, size) != size) return false;
  for (uint8_t i = 0; i < size; ++i) data[i] = wire.read();
  return true;
}

/// Clear a loss-of-power flag after a calendar has been written and read back.
void clearInvalid(TwoWire& wire, const Registers& chip) {
  uint8_t status;
  if (!readRegisters(wire, chip.address, chip.status, &status, 1)) return;
  wire.beginTransmission(chip.address);
  wire.write(chip.status);
  wire.write(status & ~chip.invalid);
  wire.endTransmission();
}

/// Decode two BCD digits, returning an out-of-range value on malformed data.
uint8_t decimal(uint8_t bcd) {
  return (bcd & 15) < 10 && (bcd >> 4) < 10 ? 10 * (bcd >> 4) + (bcd & 15) : 255;
}

/// Return a checked Unix timestamp, or zero if the calendar is unusable.
uint32_t readClock(TwoWire& wire, uint8_t source, bool checkStatus = true) {
  const auto& chip = clocks[source];
  uint8_t data[7], status;
  if (!readRegisters(wire, chip.address, chip.calendar, data, sizeof(data))) return 0;
  if (checkStatus && (!readRegisters(wire, chip.address, chip.status, &status, 1) ||
                      (status & chip.invalid))) return 0;

  uint8_t hour = decimal(data[2] & 0x3f);
  if (source == DS3231 && (data[2] & 0x40)) {
    const uint8_t hour12 = decimal(data[2] & 0x1f);
    if (hour12 < 1 || hour12 > 12) return 0;
    hour = hour12 % 12 + ((data[2] & 0x20) ? 12 : 0);
  }
  const uint8_t year = decimal(data[6]);
  const uint8_t month = decimal(data[chip.month] & 0x1f);
  const uint8_t day = decimal(data[chip.day] & 0x3f);
  const uint8_t minute = decimal(data[1] & 0x7f);
  const uint8_t second = decimal(data[0] & 0x7f);
  if (year < 24 || year > 99 || month < 1 || month > 12 || day < 1 || day > 31 ||
      hour > 23 || minute > 59 || second > 59) return 0;
  const DateTime date(2000 + year, month, day, hour, minute, second);
  return date.isValid() ? date.unixtime() : 0;
}
}

bool AutoDiscoverRTCClock::i2c_probe(TwoWire& wire, uint8_t addr) {
  wire.beginTransmission(addr);
  return wire.endTransmission() == 0;
}

void AutoDiscoverRTCClock::begin(TwoWire& wire) {
  _wire = &wire;
  _present = 0;
  _source = NoClock;
#if !defined(DISABLE_DS3231_PROBE)
  if (i2c_probe(wire, clocks[DS3231].address) && ds3231.begin(&wire)) _present |= 1U << DS3231;
#endif
  if (i2c_probe(wire, clocks[RV3028].address)) {
    rv3028.initI2C(wire);
    rv3028.writeToRegister(0x35, 0x00);
    rv3028.writeToRegister(0x37, 0xB4);
    rv3028.set24HourMode();
    _present |= 1U << RV3028;
  }
  if (i2c_probe(wire, clocks[PCF8563].address) && pcf8563.begin(&wire)) _present |= 1U << PCF8563;
  if (i2c_probe(wire, clocks[RX8130].address) && rx8130.begin(&wire)) _present |= 1U << RX8130;
  _lastRead = millis() - 1000U;
  getCurrentTime();
}

uint32_t AutoDiscoverRTCClock::getCurrentTime() {
  if (!_present || static_cast<uint32_t>(millis() - _lastRead) < 1000) return _fallback->getCurrentTime();
  _lastRead = millis();
  for (uint8_t i = 0; i < sizeof(clocks) / sizeof(clocks[0]); ++i) {
    if (!(_present & (1U << i))) continue;
    const uint32_t time = readClock(*_wire, i);
    if (!time) continue;
    _source = i;
    if (time > _fallback->getCurrentTime()) _fallback->setCurrentTime(time);
    break;
  }
  return _fallback->getCurrentTime();
}

void AutoDiscoverRTCClock::setCurrentTime(uint32_t time) {
  _fallback->setCurrentTime(time);
  if (!_present || time < 1704067200U || time >= 4102444800U) return;
  uint8_t source = _source;
  if (source == NoClock) {
    source = 0;
    while (!(_present & (1U << source))) ++source;
  }
  const DateTime date(time);
  switch (source) {
    case DS3231: ds3231.adjust(date); break;
    case RV3028:
      rv3028.setTime(date.year(), date.month(), date.dayOfTheWeek(), date.day(), date.hour(), date.minute(), date.second());
      break;
    case PCF8563: pcf8563.adjust(date); break;
    case RX8130:
      if (!rx8130.adjust(date)) return;
      break;
  }
  if (source == RV3028 || source == RX8130) {
    const uint32_t written = readClock(*_wire, source, false);
    if (written == time || written == time + 1) clearInvalid(*_wire, clocks[source]);
  }
  _lastRead = millis();
}
