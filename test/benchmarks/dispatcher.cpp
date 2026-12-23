#include "Dispatcher.h"
#include "helpers/StaticPoolPacketManager.h"
#include "helpers/radiolib/RadioLibWrappers.h"
#include <cstdio>

/// Deterministic millisecond clock for timing tests.
struct Clock : mesh::MillisecondClock {
  unsigned long ms = 10000;
  /// Return the fixture monotonic clock in milliseconds.
  unsigned long getMillis() override { return ms; }
};

/// Host board stub for dispatcher measurements.
struct Board : mesh::MainBoard {
  /// Return the fixture battery voltage in millivolts.
  uint16_t getBattMilliVolts() override { return 0; }
  /// Return the synthetic board manufacturer.
  const char* getManufacturerName() const override { return "benchmark"; }
  /// Return the fixture startup reason.
  uint8_t getStartupReason() const override { return BD_STARTUP_NORMAL; }
  /// Ignore reboot requests in the host benchmark.
  void reboot() override {}
};

/// Controllable radio workload for dispatcher timing measurements.
struct Radio : RadioLibWrapper {
  using RadioLibWrapper::RadioLibWrapper;

  int cadCalls = 0;
  mutable int snrCalls = 0, rssiCalls = 0;
  bool pendingReceive = false;
  /// Copy a simulated RF frame into the receive buffer.
  int recvRaw(uint8_t* bytes, int) override {
    if (!pendingReceive) return 0;
    pendingReceive = false;
    bytes[0] = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
    bytes[1] = 0;
    bytes[2] = 1;
    return 3;
  }
  /// Accept radio parameters without changing hardware.
  bool applyParams(float, float, uint8_t, uint8_t) override { return true; }
  /// Return the configured in-progress packet state.
  bool isReceivingPacket() override { return false; }
  /// Return the current fixture RSSI value.
  float getCurrentRSSI() override { return -110; }
  /// Return the configured radio receive mode.
  bool isInRecvMode() const override { return true; }
  /// Count CAD probes and report the radio as busy.
  bool isReceiving() override { ++cadCalls; return true; }
  /// Count RSSI reads and return the fixed fixture value.
  float getLastRSSI() const override { ++rssiCalls; return -90; }
  /// Count SNR reads and return the fixed fixture value.
  float getLastSNR() const override { ++snrCalls; return 5; }
};

/// Dispatcher fixture that records receive decisions.
struct Dispatch : mesh::Dispatcher {
  /// Bind the benchmark radio and clock.
  Dispatch(Radio& radio, Clock& clock, mesh::PacketManager& manager) : Dispatcher(radio, clock, manager) {}
  /// Release each received packet in the timing benchmark.
  mesh::DispatcherAction onRecvPacket(mesh::Packet*) override { return ACTION_RELEASE; }
};

/// Measure dispatcher workload on the host.
int main() {
  PhysicalLayer physicalRadio;
  Board board;
  Radio radio(physicalRadio, board);
  Clock clock;
  StaticPoolPacketManager manager(32);
  Dispatch dispatcher(radio, clock, manager);
  dispatcher.begin();
  radio.configure({800, 125, 7, 5, 4}, true);
  ++clock.ms;
  auto* packet = dispatcher.obtainNewPacket();
  packet->header = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
  packet->payload_len = 1;
  packet->payload[0] = 1;
  dispatcher.sendPacket(packet, 0);
  for (int i = 0; i < 1000; ++i) dispatcher.loop();
  std::printf("1000 dispatcher iterations inside one CAD holdoff: %u RadioLib airtime calls, %d CAD calls\n", physicalRadio.airtimeCalls, radio.cadCalls);
  radio.pendingReceive = true;
  dispatcher.loop();
  std::printf("One valid RX frame with no logging: %d SNR calls, %d RSSI calls\n", radio.snrCalls, radio.rssiCalls);
}
