#pragma once

#include "MicroNMEALocationProvider.h"
#include "NmeaGpsDriver.h"
#include "RakI2cGpsDriver.h"

/// Prefer a RAK12500 over a serial NMEA receiver when both are present.
class RakLocationProvider : public LocationProvider {
    RakI2cGpsDriver& _driver;       // RAK12500 (I2C)
    NmeaGpsDriver _nmeaDriver;      // serial NMEA module
    MicroNMEALocationProvider _nmea;
    mesh::RTCClock* _clock;
    bool _detected = false;
    bool _useI2c = false;
    uint32_t _gpsPeriodSeconds = 0;
    uint32_t _firstFixTimeoutSeconds = GPS_FIRST_FIX_TIMEOUT_MS / 1000UL;
    unsigned long _nextAcquisition = 0;
    unsigned long _acquisitionStarted = 0;
    bool _acquiringPeriodically = false;

    /// Snapshot the I2C position, time and satellite count with the local acquisition time.
    void saveRak12500Fix() {
        LastFix fix;
        fix.latitude = _driver.getLatitude();
        fix.longitude = _driver.getLongitude();
        fix.altitude = _driver.getAltitude();
        fix.satellites = _driver.getSatellites();
        fix.timestamp = _driver.getTimestamp();
        fix.acquiredAt = millis();
        fix.valid = true;
        _lastFix = fix;
    }

public:
    /// Bind both drivers and optionally share the serial receiver supply through serialPower.
    RakLocationProvider(RakI2cGpsDriver& driver, mesh::RTCClock* clock = nullptr,
                        UART_TYPE& serial = Serial1, RefCountedDigitalPin* serialPower = nullptr)
        : _driver(driver), _clock(clock), _nmeaDriver(serial, PIN_GPS_TX, PIN_GPS_RX, GPS_RESET, GPS_EN, serialPower),
          _nmea(_nmeaDriver, clock) {}

    /// Request a clock update from the selected receiver.
    void syncTime() override {
        LocationProvider::syncTime();
        if (!_useI2c) _nmea.syncTime();
    }

    /// Return the selected latitude in signed microdegrees.
    long getLatitude() override {
        return _useI2c ? _lastFix.latitude : _nmea.getLatitude();
    }

    /// Return the selected longitude in signed microdegrees.
    long getLongitude() override {
        return _useI2c ? _lastFix.longitude : _nmea.getLongitude();
    }

    /// Return altitude in millimetres from the selected receiver.
    long getAltitude() override {
        return _useI2c ? _lastFix.altitude : _nmea.getAltitude();
    }

    /// Return the satellite count for the selected position.
    long satellitesCount() override {
        return _useI2c ? _lastFix.satellites : _nmea.satellitesCount();
    }

    /// Read current fix validity from the active receiver.
    bool isValid() override {
        return _useI2c ? _driver.hasFix() : _nmea.isValid();
    }

    /// Copy acquisition statistics for the selected receiver.
    FixStats getFixStats() const override {
        return _useI2c ? _fixStats : _nmea.getFixStats();
    }

    /// Copy the most recent saved fix from the active path.
    LastFix getLastFix() const override {
        return _useI2c ? _lastFix : _nmea.getLastFix();
    }

    /// Return saved I2C or serial receiver time in Unix seconds.
    long getTimestamp() override {
        return _useI2c ? _lastFix.timestamp : _nmea.getTimestamp();
    }

    /// Return the optional NMEA guard, which applies only to serial fixes.
    GpsGuard* getGuard() override {
        return _useI2c ? nullptr : _nmea.getGuard();
    }

    /// Check the selected provider for a usable position.
    bool hasValidFix() override {
        return _useI2c ? LocationProvider::hasValidFix() : _nmea.hasValidFix();
    }

    /// Read the GPS clock offset in seconds on the serial path only.
    bool getClockOffset(long& offset) override {
        return _useI2c ? false : _nmea.getClockOffset(offset);
    }

    /// Request an immediate clock update on the serial path only.
    bool applyTimeNow() override {
        return _useI2c ? false : _nmea.applyTimeNow();
    }

    /// Pass an NMEA command to the serial receiver when selected.
    void sendSentence(const char* sentence) override {
        if (!_useI2c) _nmea.sendSentence(sentence);
    }

    /// Wait for a matching serial sentence, returning false on the I2C path.
    bool waitFor(const char* prefix, uint32_t timeout_ms) override {
        return _useI2c ? false : _nmea.waitFor(prefix, timeout_ms);
    }

    /// Discard pending serial input when the NMEA path is active.
    void drain() override {
        if (!_useI2c) _nmea.drain();
    }

    /// Reset the serial receiver when selected.
    void reset() override {
        if (!_useI2c) _nmea.reset();
    }

    /// Start the selected receiver or open the serial port ahead of detection.
    void begin() override {
        if (_detected && _useI2c) {
            _driver.begin();
            _acquiringPeriodically = _gpsPeriodSeconds > 0;
            _acquisitionStarted = millis();
        } else if (_detected) {
            _nmea.begin();
        } else {
            _nmeaDriver.begin();
        }
    }

    /// End periodic acquisition and stop the selected driver.
    void stop() override {
        _acquiringPeriodically = false;
        if (_useI2c) {
            _driver.stop();
        } else {
            _nmea.stop();
        }
    }

    /// Start serial input, probe I2C first and fall back to bytes already in the UART.
    bool detect(uint32_t timeout_ms) override {
        if (_detected) return true;

        _nmeaDriver.begin();
        if (_driver.detect(timeout_ms)) {
            // Keep any serial rail claim while the RAK12500 manages its own power pin.
            _useI2c = true;
        } else if (!_nmeaDriver.detect(0)) {
            _nmeaDriver.stop();
            return false;
        }
        _detected = true;

        if (_useI2c) {
            _acquiringPeriodically = _gpsPeriodSeconds > 0;
            _acquisitionStarted = millis();
        } else {
            _nmea.setGpsPeriod(_gpsPeriodSeconds);
            _nmea.begin();
        }
        return true;
    }

    /// Leave GPS running after detection when FORCE_GPS_ALIVE is set.
    bool keepEnabledAfterDetection() const override {
#ifdef FORCE_GPS_ALIVE
        return true;
#else
        return false;
#endif
    }

    /// Handle I2C acquisition and clock updates or service the serial provider.
    void loop() override {
        if (_useI2c) {
            if (_gpsOn) {
                if (_gpsPeriodSeconds > 0) {
                    if (!_acquiringPeriodically &&
                        (int32_t)((uint32_t)millis() - (uint32_t)_nextAcquisition) >= 0) {
                        _driver.begin();
                        _acquiringPeriodically = true;
                        _acquisitionStarted = millis();
                    }
                }

                const bool hasCurrentFix = _driver.hasFix();
                if (hasCurrentFix) {
                    // first fix since the start
                    if (!_lastFix.valid || (int32_t)((uint32_t)_lastFix.acquiredAt -
                                                      (uint32_t)_acquisitionStarted) < 0) {
                        fixStatsFix((uint32_t)(millis() - _acquisitionStarted));
                    }
                    saveRak12500Fix();
                    if (_time_sync_needed && _clock != nullptr && _lastFix.timestamp > 0) {
                        _clock->setCurrentTime(_lastFix.timestamp);
                        _time_sync_needed = false;
                    }
                }

                if (_gpsPeriodSeconds > 0 && _acquiringPeriodically && hasCurrentFix) {
                    _driver.stop();
                    _acquiringPeriodically = false;
                    _nextAcquisition = millis() + _gpsPeriodSeconds * 1000UL;
                } else if (_gpsPeriodSeconds > 0 && _acquiringPeriodically) {
                    const uint32_t limit = _lastFix.valid ? GPS_PERIODIC_ACQUISITION_TIMEOUT_MS
                                                          : _firstFixTimeoutSeconds * 1000UL;
                    if (limit > 0 && (uint32_t)(millis() - _acquisitionStarted) >= limit) {
                        fixStatsMiss();
                        _driver.stop();
                        _acquiringPeriodically = false;
                        _nextAcquisition = millis() + _gpsPeriodSeconds * 1000UL;
                    }
                }
            }
        } else {
            _nmea.loop();
        }
    }

    /// Check whether the selected receiver is currently running.
    bool isActive() override {
        return _useI2c ? _driver.isActive() : _nmea.isActive();
    }

    /// Set the interval in seconds and schedule the next search immediately.
    void setGpsPeriod(uint32_t seconds) override {
        _gpsPeriodSeconds = seconds;
        _nextAcquisition = millis();
        if (!_useI2c) _nmea.setGpsPeriod(seconds);
    }

    /// Return the configured interval in seconds, or zero for continuous acquisition.
    uint32_t getGpsPeriod() const override {
        return _gpsPeriodSeconds;
    }

    /// Set the first search timeout in seconds for either receiver.
    void setFirstFixTimeout(uint32_t seconds) override {
        _firstFixTimeoutSeconds = seconds;
        _nmea.setFirstFixTimeout(seconds);
    }

    /// Return the first search limit in seconds.
    uint32_t getFirstFixTimeout() const override {
        return _useI2c ? _firstFixTimeoutSeconds : _nmea.getFirstFixTimeout();
    }

    /// Format basic I2C diagnostics or detailed serial counters.
    void formatDiagnostics(char* out, size_t out_size) override {
        if (_useI2c) LocationProvider::formatDiagnostics(out, out_size);
        else _nmea.formatDiagnostics(out, out_size);
    }

    /// Read the requested GPS state from the selected provider.
    bool isGpsOn() const override {
        return _useI2c ? _gpsOn : _nmea.isGpsOn();
    }

    /// Return seconds since the selected receiver started its last search.
    uint32_t getAcquisitionAge() const override {
        return _useI2c ? (uint32_t)(millis() - _acquisitionStarted) / 1000UL : _nmea.getAcquisitionAge();
    }

    /// Request one acquisition on the serial path, returning false for I2C.
    bool startOnce() override {
        return _useI2c ? false : _nmea.startOnce();
    }

    /// Apply the requested power state to the selected provider.
    void setGpsOn(bool on) override {
        if (_useI2c) LocationProvider::setGpsOn(on);
        else { _gpsOn = on; _nmea.setGpsOn(on); }
    }
};
