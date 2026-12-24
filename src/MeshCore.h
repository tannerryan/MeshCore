#pragma once

#include <stdint.h>
#include <stddef.h>
#include <math.h>

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "v1.0.0"
#endif
#ifndef FIRMWARE_BUILD_DATE
#define FIRMWARE_BUILD_DATE "unknown"
#endif

#define MAX_HASH_SIZE        8
#define PUB_KEY_SIZE        32
#define PRV_KEY_SIZE        64
#define SEED_SIZE           32
#define SIGNATURE_SIZE      64
#define MAX_ADVERT_DATA_SIZE  32
#define CIPHER_KEY_SIZE     16
#define CIPHER_BLOCK_SIZE   16

// V1
#define CIPHER_MAC_SIZE      2
#define PATH_HASH_SIZE       1

#define MAX_PACKET_PAYLOAD  184
#define MAX_GROUP_DATA_LENGTH  (MAX_PACKET_PAYLOAD - CIPHER_BLOCK_SIZE - 3)
#define MAX_PATH_SIZE        64
#define MAX_TRANS_UNIT      255

#if MESH_DEBUG && ARDUINO
  #include <Arduino.h>
  #define MESH_DEBUG_PRINT(F, ...) Serial.printf("DEBUG: " F, ##__VA_ARGS__)
  #define MESH_DEBUG_PRINTLN(F, ...) Serial.printf("DEBUG: " F "\n", ##__VA_ARGS__)
#else
  #define MESH_DEBUG_PRINT(...) {}
  #define MESH_DEBUG_PRINTLN(...) {}
#endif

#if BRIDGE_DEBUG && ARDUINO
#define BRIDGE_DEBUG_PRINTLN(F, ...) Serial.printf("%s BRIDGE: " F, getLogDateTime(), ##__VA_ARGS__)
#else
#define BRIDGE_DEBUG_PRINTLN(...) {}
#endif

namespace mesh {

#define  BD_STARTUP_NORMAL     0  // getStartupReason() codes
#define  BD_STARTUP_RX_PACKET  1

/// Board services used by radio, command and power-management code.
class MainBoard {
public:
  /// Return measured battery voltage in millivolts.
  virtual uint16_t getBattMilliVolts() = 0;
  /// Return MCU temperature in degrees Celsius, or NAN if unavailable.
  virtual float getMCUTemperature() { return NAN; }
  /// Apply an ADC scale factor. Returns false when the board does not support it.
  virtual bool setAdcMultiplier(float multiplier) { return false; };
  /// Return the current ADC scale factor, or zero if unsupported.
  virtual float getAdcMultiplier() const { return 0.0f; }
  /// Return a board-owned, persistent manufacturer name string.
  virtual const char* getManufacturerName() const = 0;
  /// Prepare board peripherals immediately before radio transmission.
  virtual void onBeforeTransmit() { }
  /// Restore board peripherals after radio transmission.
  virtual void onAfterTransmit() { }
  /// Restart the device.
  virtual void reboot() = 0;
  /// Shut down board power where supported.
  virtual void powerOff() { /* no op */ }
  /// Mark setup complete, allowing boards to stop boot indicators.
  virtual void onBootComplete() { /* no op */ }
  /// Return radio DIO GPIO, or UINT32_MAX when unavailable.
  virtual uint32_t getIRQGpio() { return -1; }
  /// Sleep for secs seconds where the board supports low-power sleep.
  virtual void sleep(uint32_t secs)  { /* no op */ }
  /// Read the board GPIO value mask, or zero if unsupported.
  virtual uint32_t getGpio() { return 0; }
  /// Write a board GPIO value mask where supported.
  virtual void setGpio(uint32_t values) {}
  /// Return a BD_STARTUP code.
  virtual uint8_t getStartupReason() const = 0;
  /// Write the bootloader version to version. Returns false if unavailable.
  virtual bool getBootloaderVersion(char* version, size_t max_len) { return false; }
  /// Start a board-supported OTA update and write a reply. Returns false if unsupported.
  virtual bool startOTAUpdate(const char* id, char reply[]) { return false; }

  /// Return whether the board power manager is initialized.
  virtual bool isPwrMgtInitialised() const { return false; }
  /// Return whether an external power source is detected.
  virtual bool isExternalPowered() { return false; }
  /// Return whether a battery-charging source is active.
  virtual bool isChargerActive() { return false; }

  /// Return whether USB power detection is supported.
  virtual bool hasUsbPowerDetect() const { return false; }
  /// Return whether USB power is present, if detectable.
  virtual bool isUsbPowered() { return false; }
  /// Return whether solar charger detection is supported.
  virtual bool hasSolarChargerDetect() const { return false; }
  /// Return whether the solar charger is active, if detectable.
  virtual bool isSolarChargerActive() { return false; }
  /// Return the voltage at boot in millivolts, or zero if unavailable.
  virtual uint16_t getBootVoltage() { return 0; }
  /// Return whether LPComp wake is supported.
  virtual bool getWakeLpcompSupported() const { return false; }
  /// Return a board-specific reset reason code, or zero if unavailable.
  virtual uint32_t getResetReason() const { return 0; }
  /// Return a board-owned description of a reset reason.
  virtual const char* getResetReasonString(uint32_t reason) { return "Not available"; }
  /// Return a board-specific shutdown reason code, or zero if unavailable.
  virtual uint8_t getShutdownReason() const { return 0; }
  /// Return a board-owned description of a shutdown reason.
  virtual const char* getShutdownReasonString(uint8_t reason) { return "Not available"; }

  /// Handle a board command and write reply when recognized.
  virtual bool handleCommand(const char* command, uint32_t sender_timestamp, char* reply) { return false; }

  /// Service board housekeeping, including a watchdog where implemented.
  virtual void loop() { /* no op */ }
};

/// Device clock providing Unix time in seconds.
class RTCClock {
  uint32_t last_unique;
protected:
  /// Initialize the unique-time sequence.
  RTCClock() { last_unique = 0; }

public:
  /// Return current Unix epoch time in seconds.
  virtual uint32_t getCurrentTime() = 0;

  /// Set current Unix epoch time in seconds.
  virtual void setCurrentTime(uint32_t time) = 0;

  /// Apply an automatic time correction only when it advances the clock.
  void advanceTo(uint32_t time) {
    if (time > getCurrentTime()) setCurrentTime(time);
  }

  /// Advance clock-specific state, if needed.
  virtual void tick() { /* no op */}

  /// Return a strictly increasing second value, even after a clock correction.
  uint32_t getCurrentTimeUnique() {
    uint32_t t = getCurrentTime();
    if (t <= last_unique) {
      return ++last_unique;
    }
    return last_unique = t;
  }
};

}
