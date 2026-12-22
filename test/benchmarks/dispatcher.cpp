#include "Dispatcher.h"
#include "helpers/StaticPoolPacketManager.h"
#include "helpers/radiolib/RadioLibWrappers.h"
#include <cstdio>

struct Clock : mesh::MillisecondClock {
  unsigned long ms = 10000;
  unsigned long getMillis() override { return ms; }
};

struct Board : mesh::MainBoard {
  uint16_t getBattMilliVolts() override { return 0; }
  const char* getManufacturerName() const override { return "benchmark"; }
  uint8_t getStartupReason() const override { return BD_STARTUP_NORMAL; }
  void reboot() override {}
};

struct Radio : RadioLibWrapper {
  using RadioLibWrapper::RadioLibWrapper;

  int cadCalls = 0;
  mutable int snrCalls = 0, rssiCalls = 0;
  bool pendingReceive = false;
  int recvRaw(uint8_t* bytes, int) override {
    if (!pendingReceive) return 0;
    pendingReceive = false;
    bytes[0] = ROUTE_TYPE_DIRECT | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT);
    bytes[1] = 0;
    bytes[2] = 1;
    return 3;
  }
  bool applyParams(float, float, uint8_t, uint8_t) override { return true; }
  bool isReceivingPacket() override { return false; }
  float getCurrentRSSI() override { return -110; }
  bool isInRecvMode() const override { return true; }
  bool isReceiving() override { ++cadCalls; return true; }
  float getLastRSSI() const override { ++rssiCalls; return -90; }
  float getLastSNR() const override { ++snrCalls; return 5; }
};

struct Dispatch : mesh::Dispatcher {
  Dispatch(Radio& radio, Clock& clock, mesh::PacketManager& manager) : Dispatcher(radio, clock, manager) {}
  mesh::DispatcherAction onRecvPacket(mesh::Packet*) override { return ACTION_RELEASE; }
};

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
