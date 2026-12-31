#pragma once

#include "Mesh.h"
#include <helpers/MonotonicMillis.h>
#include <stddef.h>
#include <stdio.h>


/// Optional checks for position and time updates.
class GpsGuard;

/// Provide receiver control, position snapshots and clock synchronization.
class LocationProvider {
public:
    /// Snapshot of a saved fix in microdegrees, millimetres and Unix seconds.
    struct LastFix {
        bool valid = false;
        long latitude = 0;
        long longitude = 0;
        long altitude = 0;
        long satellites = 0;
        long timestamp = 0;
        uint64_t acquiredAt = 0;   // Monotonic milliseconds since boot.
        uint8_t fixMode = 0;            // from GSA: 2 = 2D, 3 = 3D, 0 = unknown
    };

    /// Time to first fix in milliseconds and consecutive success or timeout counts.
    struct FixStats {
        uint32_t lastTtffMs = 0; //time to first fix in ms
        uint32_t maxTtffMs = 0;
        uint32_t consecutiveFixes = 0;
        uint32_t consecutiveMisses = 0;
    };

protected:
    bool _time_sync_needed = true;
    bool _gpsOn = false;
    LastFix _lastFix;
    FixStats _fixStats;

    /// Check signed microdegrees before accepting a receiver fix.
    static bool validCoordinates(long latitude, long longitude) {
        return latitude >= -90000000L && latitude <= 90000000L &&
               longitude >= -180000000L && longitude <= 180000000L;
    }

    /// Record a successful window and update the longest acquisition time.
    void fixStatsFix(uint32_t ttffMs) {
        _fixStats.lastTtffMs = ttffMs;
        if (ttffMs > _fixStats.maxTtffMs) _fixStats.maxTtffMs = ttffMs;
        _fixStats.consecutiveFixes++;
        _fixStats.consecutiveMisses = 0;
    }
    /// Count a missed window and end the run of successful fixes.
    void fixStatsMiss() {
        _fixStats.consecutiveMisses++;
        _fixStats.consecutiveFixes = 0;
    }

public:
    /// Allow destruction through the location interface.
    virtual ~LocationProvider() = default;

    /// Request a clock update when receiver time becomes usable.
    virtual void syncTime() { _time_sync_needed = true; }
    /// Report whether clock synchronization is pending.
    virtual bool waitingTimeSync() { return _time_sync_needed; }
    /// Return latitude in signed microdegrees, positive north.
    virtual long getLatitude() = 0;
    /// Return longitude in signed microdegrees, positive east.
    virtual long getLongitude() = 0;
    /// Return altitude in millimetres.
    virtual long getAltitude() = 0;
    /// Return the satellite count associated with the reported position.
    virtual long satellitesCount() = 0;
    /// Report whether the receiver currently indicates a valid fix.
    virtual bool isValid() = 0;
    /// Check for a saved or currently valid fix.
    virtual bool hasValidFix() { return getLastFix().valid || isValid(); }
    /// Copy the latest saved fix, including its validity flag.
    virtual LastFix getLastFix() const { return _lastFix; }
    /// Copy the acquisition timing and streak counters.
    virtual FixStats getFixStats() const { return _fixStats; }
    /// Return receiver time in Unix seconds, or zero if unavailable.
    virtual long getTimestamp() = 0;
    /// Send an NMEA command to a receiver that supports serial control.
    virtual void sendSentence(const char * sentence);
    /// Wait up to the specified milliseconds for a sentence matching the prefix.
    virtual bool waitFor(const char* prefix, uint32_t timeout_ms) { return false; }
    /// Discard pending receiver input.
    virtual void drain() { }
    /// Probe for receiver activity using a timeout in milliseconds.
    virtual bool detect(uint32_t timeout_ms) { return false; }
    /// Report whether successful detection should leave the receiver enabled.
    virtual bool keepEnabledAfterDetection() const { return false; }
    /// Power up, probe unless configured to skip it, then apply the board power policy.
    virtual bool autoDetect() {
        setGpsOn(true);
    #ifdef ENV_SKIP_GPS_DETECT
        bool found = true;
    #else
        bool found = detect(5000);
    #endif
    #ifdef PERSISTANT_GPS
        if (found) return true;
    #endif
        if (found && keepEnabledAfterDetection()) return true;
        setGpsOn(false);
        return found;
    }
    /// Set the delay between acquisitions in seconds. Zero selects continuous operation.
    virtual void setGpsPeriod(uint32_t seconds) { }
    /// Return the configured delay in seconds, or zero for continuous operation.
    virtual uint32_t getGpsPeriod() const { return 0; }
    /// Limit each periodic search begun without a valid fix. Zero allows an unlimited wait for a fix.
    virtual void setFirstFixTimeout(uint32_t seconds) { }
    /// Return the first-fix timeout in seconds, or zero for no limit.
    virtual uint32_t getFirstFixTimeout() const { return 0; }
    /// Return seconds since the last saved fix, or UINT32_MAX before the first.
    virtual uint32_t getLastFixAge() const {
        const LastFix f = getLastFix();
        return f.valid ? (arduinoUptimeMillis() - f.acquiredAt) / 1000 : UINT32_MAX;
    }
    /// Report whether the provider exposes a hardware switch.
    virtual bool hasHardwareEnableState() const { return false; }
    /// Read the hardware enable state, defaulting to enabled without a switch.
    virtual bool isHardwareEnabled() const { return true; }
    /// Report whether software has requested GPS, including between periodic searches.
    virtual bool isGpsOn() const { return _gpsOn; }
    /// Return seconds since the current or last acquisition started.
    virtual uint32_t getAcquisitionAge() const { return 0; }
    /// Request an immediate acquisition if the provider supports it.
    virtual bool startOnce() { return false; }
    /// Start and reset the receiver or stop it, recording the requested state.
    virtual void setGpsOn(bool on) {
        _gpsOn = on;
        if (on) {
            begin();
            reset();
        } else {
            stop();
        }
    }
    /// Reset the receiver if supported.
    virtual void reset() = 0;
    /// Start receiver communication and acquisition.
    virtual void begin() = 0;
    /// Stop acquisition and release receiver resources.
    virtual void stop() = 0;
    /// Service receiver input and pending acquisition or clock updates.
    virtual void loop() = 0;
    /// Report whether the receiver is active now.
    virtual bool isActive() = 0;

    /// Borrow the active GPS guard, or return nullptr if unavailable.
    virtual GpsGuard* getGuard() { return nullptr; }
    /// Write GPS time minus local clock time in seconds when both are usable.
    virtual bool getClockOffset(long& offset) { return false; }
    /// Apply receiver time immediately if the provider accepts the request.
    virtual bool applyTimeNow() { return false; }

    /// Write compact receiver diagnostics into the supplied buffer.
    virtual void formatDiagnostics(char* out, size_t out_size) {
        if (out_size == 0) return;
        snprintf(out, out_size, "en:%u sat:%ld fix:%u",
            isActive() ? 1U : 0U,
            satellitesCount(),
            isValid() ? 1U : 0U);
    }
};
