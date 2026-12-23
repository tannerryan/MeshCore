#pragma once

#include <Arduino.h>
#include <MeshCore.h>
#include <helpers/KeyValueStore.h>

#if defined(NRF52_PLATFORM)

#ifdef NRF52_POWER_MANAGEMENT
// Shutdown reason codes are stored in GPREGRET2 before System OFF.
#define SHUTDOWN_REASON_NONE          0x00
#define SHUTDOWN_REASON_LOW_VOLTAGE   0x4C  // 'L' - Runtime low voltage threshold
#define SHUTDOWN_REASON_USER          0x55  // 'U' - User requested powerOff()
#define SHUTDOWN_REASON_BOOT_PROTECT  0x42  // 'B' - Boot voltage protection

/// Select the battery input, comparator reference and minimum boot voltage for this board.
struct PowerMgtConfig {
  // LPCOMP wake configuration (for voltage recovery from SYSTEMOFF)
  uint8_t lpcomp_ain_channel;       // AIN0-7 for voltage sensing pin
  uint8_t lpcomp_refsel;            // REFSEL value: 0-6=1/8..7/8, 7=ARef, 8-15=1/16..15/16

  // Boot protection voltage threshold (millivolts)
  // Set to 0 to disable boot protection
  uint16_t voltage_bootlock;
};
#endif

/// Provide nRF52 startup, power management and Bluetooth update support.
class NRF52Board : public mesh::MainBoard {
private:
  bool pwrmgt_initialised = false;

protected:
  uint8_t startup_reason;
  char *ota_name;

#ifdef NRF52_POWER_MANAGEMENT
  /// Cache the early reset and shutdown reasons and clear their hardware registers once.
  void pwrmgtInit();
  uint32_t reset_reason;              // RESETREAS register value
  uint8_t shutdown_reason;
  uint16_t boot_voltage_mv;           // Battery voltage at boot (millivolts)

  /// Check battery millivolts at boot and request protective shutdown below the enabled threshold.
  bool checkBootVoltage(const PowerMgtConfig* config);
  /// Save the shutdown reason in GPREGRET2, flush serial and enter System OFF.
  void enterSystemOff(uint8_t reason);
  /// Arm a rising voltage event on the selected analog input and comparator reference.
  void configureVoltageWake(uint8_t ain_channel, uint8_t refsel);
  /// Enable USB supply detection through the SoftDevice or power registers.
  void pwrmgtWakeArmVbus();
  /// Let the board prepare wake sources before entering System OFF.
  virtual void initiateShutdown(uint8_t reason);
#endif

public:
  /// Borrow the BLE device name used for firmware updates.
  NRF52Board(char *otaname) : ota_name(otaname) {}
  /// Set the startup state and initialize the optional Nordic hardware random source.
  virtual void begin();
  /// Return the startup classification used by the mesh.
  virtual uint8_t getStartupReason() const override { return startup_reason; }
  /// Read die temperature in degrees Celsius, returning NaN on failure or timeout.
  virtual float getMCUTemperature() override;
  /// Request a system reset through the interrupt controller.
  virtual void reboot() override { NVIC_SystemReset(); }
  /// Stop the display, radio, GPS and optional hardware random source before shutdown.
  virtual void shutdownPeripherals();
  /// Shut down peripherals and request System OFF.
  virtual void powerOff() override;
  /// Copy the detected UF2 version into a nonempty buffer and report whether a version was found.
  virtual bool getBootloaderVersion(char* version, size_t max_len) override;
  /// Start a two-minute BLE DFU advertising window and return the device address in reply.
  virtual bool startOTAUpdate(const char *id, char reply[]) override;
  /// Wait for an event or interrupt. The requested duration is ignored on nRF52.
  virtual void sleep(uint32_t secs) override;
  /// Report whether the nRF52 detects USB VBUS.
  bool isExternalPowered() override;

  /// Accept the common preferences hook without storing a board-specific reference.
  void attachDynamicPrefs(KeyValueStore* prefs) { }

#ifdef NRF52_POWER_MANAGEMENT
  /// Return the startup battery reading in millivolts, or zero before measurement.
  uint16_t getBootVoltage() override { return boot_voltage_mv; }
  /// Return the reset flags captured during early startup.
  virtual uint32_t getResetReason() const override { return reset_reason; }
  /// Return the previous shutdown code read from GPREGRET2.
  uint8_t getShutdownReason() const override { return shutdown_reason; }
  /// Describe an nRF52 reset register value for diagnostics.
  const char* getResetReasonString(uint32_t reason) override;
  /// Describe a saved System OFF reason for diagnostics.
  const char* getShutdownReasonString(uint8_t reason) override;
  /// Report whether the board has captured and cleared the reset state.
  bool isPwrMgtInitialised() const override { return pwrmgt_initialised; }
  #ifdef PWRMGT_LPCOMP_AIN
    /// Indicate that this variant defines a comparator input for voltage wakeup.
    bool getWakeLpcompSupported() const override { return true; }
  #endif
#endif
};

/// Enable the nRF52 DC/DC regulator on boards fitted with the required external components.
class NRF52BoardDCDC : virtual public NRF52Board {
public:
  /// Leave virtual base initialization to the concrete board.
  NRF52BoardDCDC() {}
  /// Run common startup and enable DC/DC through the SoftDevice or the power register.
  virtual void begin() override;
};
#endif