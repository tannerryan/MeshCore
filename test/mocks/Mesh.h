#pragma once

#include <cstdint>

namespace mesh {

/// Configurable radio double for host receive and send tests.
class Radio {
public:
  bool permitted = true;
  /// Return the configured radio transmit permission.
  bool txAllowed() const { return permitted; }
  /// Release radio host fixture resources.
  virtual ~Radio() = default;
  /// Return the configured receive activity state.
  virtual bool isReceiving() { return false; }
  /// Report a completed frame waiting for the host.
  virtual bool hasPendingReceive() const { return false; }
  /// Return estimated airtime for the requested length.
  virtual uint32_t getEstAirtimeFor(uint16_t) { return 10; }
  /// Accept a send without producing RF output.
  virtual bool startSendRaw(const uint8_t*, uint16_t) { return true; }
  /// Report whether the simulated send completed.
  virtual bool isSendComplete() { return true; }
  /// Ignore send completion in this base radio stub.
  virtual void onSendFinished() {}
  /// Return the configured noise floor.
  virtual int16_t getNoiseFloor() { return -120; }
  /// Ignore AGC reset requests in this base radio stub.
  virtual void resetAGC() {}
};

/// Minimal board double for native tests.
class MainBoard {
public:
  /// Release main board host fixture resources.
  virtual ~MainBoard() = default;
  /// Return the fixture battery voltage in millivolts.
  virtual uint16_t getBattMilliVolts() { return 4200; }
  /// Return the fixture MCU temperature.
  virtual float getMCUTemperature() { return 25.0f; }
  /// Return the synthetic board manufacturer.
  virtual const char* getManufacturerName() { return "mock-board"; }
  /// Ignore reboot requests in this board stub.
  virtual void reboot() {}
  /// Reject board commands not implemented by this stub.
  virtual bool handleCommand(const char*, uint32_t, char*) { return false; }
};

}
