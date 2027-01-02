#pragma once

#include <Stream.h>
#include <deque>
#include <vector>

/// In-memory UART for testing the production bridge without a serial port.
class HardwareSerial : public Stream {
public:
  std::deque<uint8_t> input;
  std::vector<uint8_t> output;
  uint32_t baud = 0;
  size_t maxWrite = SIZE_MAX;

  /// Accept the compile-time bridge pin assignment.
  void setPins(int, int) {}
  /// Record the speed applied to this fixture.
  void begin(uint32_t speed) { baud = speed; }
  /// Stop the simulated UART.
  void end() { baud = 0; }
  /// Report how many bytes await the bridge parser.
  int available() override { return static_cast<int>(input.size()); }
  /// Remove and return one simulated RX byte.
  int read() override {
    if (input.empty()) return -1;
    const uint8_t byte = input.front();
    input.pop_front();
    return byte;
  }
  /// Copy the accepted part of a TX request into the fixture.
  size_t write(const uint8_t *data, size_t length) override {
    if (length > maxWrite) length = maxWrite;
    output.insert(output.end(), data, data + length);
    return length;
  }
};

/// Use the same simulated UART for the nRF52 driver interface.
using Uart = HardwareSerial;
