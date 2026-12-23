#pragma once

#include "ConfigSerializer.h"
#include "SensorManager.h"

/// Stores GPS operating preferences and applies them to a sensor manager.
class CommonGpsPrefs : public ConfigSerializer {
protected:
  /// Restricts construction to concrete preference stores.
  CommonGpsPrefs() = default;

public:
  /// Returns whether GPS operation is configured on.
  virtual bool isGpsEnabled() const = 0;
  /// Stores the requested GPS on or off state.
  virtual void setGpsEnabled(bool enabled) = 0;
  /// Returns the sampling period in seconds, or zero for continuous use.
  virtual uint32_t getGpsPeriod() const = 0;
  /// Stores the sampling period in seconds.
  virtual void setGpsPeriod(uint32_t seconds) = 0;
  /// Reads the first-fix timeout in seconds, or returns false if unset.
  virtual bool getFirstFixTimeout(uint32_t& seconds) const { return false; }
  /// Stores the first-fix timeout in seconds.
  virtual void setFirstFixTimeout(uint32_t seconds) { }

  /// Reads the guard reference in degrees, or returns false if unset.
  virtual bool getGuardReference(double& lat, double& lon) const { return false; }
  /// Reads the guard fence in metres, or returns false if unset.
  virtual bool getGuardFence(uint32_t& metres) const { return false; }
  /// Stores the guard fence in metres.
  virtual void setGuardFence(uint32_t metres) { }
  /// Reads guard enablement, or returns false if unset.
  virtual bool getGuardEnabled(bool& enabled) const { return false; }
  /// Stores guard enablement.
  virtual void setGuardEnabled(bool enabled) { }

  /// Applies and stores GPS enablement, or fails without a location provider.
  bool setGpsEnabled(SensorManager& sensors, bool enabled);
  /// Applies saved guard reference, fence and enablement where supported.
  void applyGuardReference(SensorManager& sensors) const;
  /// Invalidates the guard's GPS time anchor after a manual clock change.
  static void onClockSetManually(SensorManager& sensors);
  /// Applies and stores a GPS sampling period in seconds.
  bool setGpsPeriod(SensorManager& sensors, uint32_t seconds);
  /// Applies all saved settings, or fails without a location provider.
  bool apply(SensorManager& sensors) const;
  /// Handles a GPS command and writes a response when recognized.
  bool handleCommand(const char* command, SensorManager& sensors, char* reply);
};
