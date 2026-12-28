#pragma once

#include <Mesh.h>
#include <helpers/SensorManager.h>
#include <helpers/sensors/LocationProvider.h>

/// Discover environmental sensors and collect permitted telemetry alongside optional GPS data.
class EnvironmentSensorManager : public SensorManager {
protected:
  static const int MAX_ACTIVE_SENSORS = 16;

  /// Associate a telemetry callback with one output of a detected sensor.
  struct ActiveSensor {
    /// Append readings for the selected sensor output to the assigned telemetry channel.
    void    (*query)(uint8_t channel, uint8_t sub_channel, CayenneLPP& telemetry);
    uint8_t   sub_channel;
  };

  ActiveSensor _active_sensors[MAX_ACTIVE_SENSORS];
  int          _active_sensor_count = 0;
  uint8_t      next_available_channel = TELEM_CHANNEL_SELF + 1;

  #if ENV_INCLUDE_GPS
  bool gps_detected = false;
  uint32_t gps_update_interval_sec = 0;
  uint64_t next_gps_update = 0;
  LocationProvider* _location;
  /// Run provider detection and retain its result for the GPS setting.
  void initBasicGPS();
  #endif

public:
  #if ENV_INCLUDE_GPS
  /// Borrow the location provider for detection, settings and telemetry.
  EnvironmentSensorManager(LocationProvider &location): _location(&location){};
  /// Return the configured provider, even before detection succeeds.
  LocationProvider* getLocationProvider() override { return _location; }
  /// Report the result of the last GPS detection attempt.
  bool isGPSDetected() const override { return gps_detected; }
  /// Set the time between coordinate updates. Zero uses the one-second default.
  void setGpsUpdateInterval(uint32_t seconds) {
    gps_update_interval_sec = seconds;
    next_gps_update = 0;
  }
  #else
  /// Create a sensor manager without a location provider.
  EnvironmentSensorManager(){};
  #endif
  /// Probe configured I2C addresses and register active outputs in table order.
  bool begin() override;
  /// Append only the location and environmental channels allowed by the requester.
  bool querySensors(uint8_t requester_permissions, CayenneLPP& telemetry) override;
  #if ENV_INCLUDE_GPS || defined(ENV_INCLUDE_BME680_BSEC)
  /// Service active sensors and refresh the node position at the configured interval.
  void loop() override;
  #endif
  /// Return the number of settings exposed by detected hardware.
  int getNumSettings() const override;
  /// Return the setting name at this index or null if absent.
  const char* getSettingName(int i) const override;
  /// Return the current setting as text or null if the index is unavailable.
  const char* getSettingValue(int i) const override;
  /// Apply a GPS update interval and report whether it was recognized.
  bool setSettingValue(const char* name, const char* value) override;
};
