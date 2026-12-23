#pragma once

#include <CayenneLPP.h>
#include "sensors/LocationProvider.h"

#define TELEM_PERM_BASE         0x01   // 'base' permission includes battery
#define TELEM_PERM_LOCATION     0x02
#define TELEM_PERM_ENVIRONMENT  0x04   // permission to access environment sensors

#define TELEM_CHANNEL_SELF   1   // LPP data channel for 'self' device

/// Provides sensor samples, location and configurable telemetry settings.
class SensorManager {
public:
  double node_lat, node_lon;  // modify these, if you want to affect Advert location
  double node_altitude;       // altitude in meters

  /// Initializes advertised location to zero degrees and zero metres.
  SensorManager() { node_lat = 0; node_lon = 0; node_altitude = 0; }
  /// Initializes sensors and reports whether a sensor is available.
  virtual bool begin() { return false; }
  /// Writes permitted sensor data into telemetry and reports availability.
  virtual bool querySensors(uint8_t requester_permissions, CayenneLPP& telemetry) { return false; }
  /// Services sensors that require periodic work.
  virtual void loop() { }
  /// Returns the number of exposed sensor settings.
  virtual int getNumSettings() const { return 0; }
  /// Returns the name of setting i, or null when unavailable.
  virtual const char* getSettingName(int i) const { return NULL; }
  /// Returns the value of setting i, or null when unavailable.
  virtual const char* getSettingValue(int i) const { return NULL; }
  /// Applies a named setting and reports whether it was accepted.
  virtual bool setSettingValue(const char* name, const char* value) { return false; }
  /// Returns an optional location provider owned by the sensor manager.
  virtual LocationProvider* getLocationProvider() { return NULL; }
  /// Returns whether a GPS sensor was detected.
  virtual bool isGPSDetected() const { return false; }

  /// Returns a named setting value, or null when absent.
  const char* getSettingByKey(const char* key) {
    int num = getNumSettings();
    for (int i = 0; i < num; i++) {
      if (strcmp(getSettingName(i), key) == 0) {
        return getSettingValue(i);
      }
    }
    return NULL;
  }
};
