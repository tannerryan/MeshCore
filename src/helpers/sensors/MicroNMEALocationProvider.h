#pragma once

#include "NmeaGpsDriver.h"
#include "LocationProvider.h"
#include <MicroNMEA.h>
#include <RTClib.h>
#include <string.h>
#include "GpsGuard.h"   // epochFromFields is used even when GPS_GUARD is off.

#ifndef GPS_PERIODIC_ACQUISITION_TIMEOUT_MS
    #define GPS_PERIODIC_ACQUISITION_TIMEOUT_MS 300000UL
#endif
// Default for `gps firstfix` when a periodic search starts without a valid fix.
#ifndef GPS_FIRST_FIX_TIMEOUT_MS
    #define GPS_FIRST_FIX_TIMEOUT_MS 300000UL
#endif

// in periodic mode, keep reading after the first valid fix until enough satellites
// are used or the settle time has elapsed
#ifndef GPS_MIN_SATS_FOR_FIX
    #define GPS_MIN_SATS_FOR_FIX 5
#endif
#ifndef GPS_FIX_SETTLE_MS
    #define GPS_FIX_SETTLE_MS 10000UL
#endif

// a 2D fix does not replace a 3D fix younger than this (it is less precise)
#ifndef GPS_3D_FIX_PREFERRED_MS
    #define GPS_3D_FIX_PREFERRED_MS 300000UL
#endif

/// Parse serial NMEA fixes and manage periodic acquisition and clock updates.
class MicroNMEALocationProvider : public LocationProvider {
    // MicroNMEA never writes past the length it is given, but its fixed-width field
    // skips can read a few bytes past the end of a malformed sentence. The zeroed tail
    // lets those reads stop on NUL bytes instead of reading the members that follow.
    static constexpr size_t NMEA_BUFFER_LEN = 100;
    static constexpr size_t NMEA_BUFFER_TAIL = 16;
    char _nmeaBuffer[NMEA_BUFFER_LEN + NMEA_BUFFER_TAIL] = {};
    MicroNMEA nmea;
    mesh::RTCClock* _clock;
    NmeaGpsDriver* _driver;
    uint8_t time_valid = 0;
    uint32_t datedEpoch = 0;
    uint64_t datedAt = 0;
    uint64_t _last_time_sync = 0;
    uint32_t _gpsPeriodSeconds = 0;
    uint32_t _firstFixTimeoutSeconds = GPS_FIRST_FIX_TIMEOUT_MS / 1000UL;
    uint64_t _nextAcquisition = 0;
    uint64_t _acquisitionStarted = 0;
    uint64_t _firstFixInWindow = 0;
    bool _goodFixInWindow = false;   // a fix that lets the GPS sleep (3D, or fix mode unknown)
    bool _acquiringPeriodically = false;
    bool _hadFixAtAcquisitionStart = false;
    uint64_t _onceDeadline = 0;
    static const unsigned long TIME_SYNC_INTERVAL = 1800000;

    uint32_t _uart_bytes = 0;
    uint32_t _nmea_checksum_ok = 0;
    uint32_t _nmea_checksum_bad = 0;
    uint32_t _begin_calls = 0;
    uint32_t _stop_calls = 0;
    uint64_t _last_uart_ms = 0;
    uint64_t _last_nmea_ms = 0;
    bool _uart_seen = false;
    bool _nmea_seen = false;
    uint8_t _gsa_fix_mode = 0;      // fix mode from the last GSA: 1 = none, 2 = 2D, 3 = 3D
    uint64_t _gsa_ms = 0;

    /// Recognize a GSA sentence regardless of the talker prefix.
    static bool isGsa(const char* id) {
        const size_t n = strlen(id);
        return n >= 3 && strcmp(id + n - 3, "GSA") == 0;
    }
    /// Record the fix mode and arrival time from the second GSA field.
    void parseGsa(const char* s) {
        s = strchr(s, ',');
        if (s != NULL) s = strchr(s + 1, ',');
        if (s != NULL && s[1] >= '1' && s[1] <= '3') {
            _gsa_fix_mode = s[1] - '0';
            _gsa_ms = arduinoUptimeMillis();
        }
    }
    /// Return the latest GSA mode, or zero if missing or older than two seconds.
    uint8_t currentFixMode() const {
        return (_gsa_fix_mode != 0 && (arduinoUptimeMillis() - _gsa_ms) <= 2000) ? _gsa_fix_mode : 0;
    }
#ifdef GPS_GUARD
    GpsGuard _guard;
#endif

    /// End a partial line when the next NMEA sentence starts.
    bool feedParser(char c) {
        if (c == '$' && nmea.process('\n')) {
            if (MicroNMEA::testChecksum(nmea.getSentence())) ++_nmea_checksum_ok;
            else ++_nmea_checksum_bad;
        }
        return nmea.process(c);
    }

    /// Compute elapsed milliseconds across a timer rollover.
    static uint32_t ageMs(uint64_t timestamp) {
        const auto age = arduinoUptimeMillis() - timestamp;
        return age > UINT32_MAX ? UINT32_MAX : age;
    }

    /// Write the elapsed milliseconds or "never" for an unseen event.
    static void formatAge(char* out, size_t out_size, bool seen, uint64_t timestamp) {
        if (!seen) {
            snprintf(out, out_size, "never");
        } else {
            snprintf(out, out_size, "%lu", (unsigned long)ageMs(timestamp));
        }
    }

    /// Start a fresh periodic search with an empty parser and reset receiver.
    void startPeriodicAcquisition() {
        nmea.clear();
        time_valid = 0;
        _driver->begin();
        _driver->reset();
        _acquiringPeriodically = true;
        _hadFixAtAcquisitionStart = _lastFix.valid;
        _acquisitionStarted = arduinoUptimeMillis();
        _firstFixInWindow = 0;
        _goodFixInWindow = false;
    }

    /// Count any missed fix, stop the receiver and schedule the next search.
    void finishPeriodicAcquisition() {
        if (_firstFixInWindow == 0) fixStatsMiss();
        if (_onceDeadline) {
            setGpsOn(false);
            return;
        }
        _driver->stop();
        nmea.clear();      // the parser keeps the last time as valid otherwise
        time_valid = 0;
        _acquiringPeriodically = false;
        _nextAcquisition = arduinoUptimeMillis() + _gpsPeriodSeconds * 1000ULL;
    }

    /// Accept a coherent fix, retaining a recent 3D position over a newer 2D fix.
    bool saveFix() {
        if (nmea.getNumSatellites() == 0) return false;
#ifdef GPS_GUARD
        // only plausible, stable fixes become the last fix (position, telemetry, time sync)
        if (!_guard.acceptFix(nmea.getLatitude(), nmea.getLongitude(), nmea.getNumSatellites(),
                              nmea.getHDOP(), getTimestamp())) return false;
#endif
        const uint8_t mode = currentFixMode();
        // a 2D fix is valid but less precise: keep a recent 3D fix instead
        if (mode == 2 && _lastFix.valid && _lastFix.fixMode == 3 &&
            (arduinoUptimeMillis() - _lastFix.acquiredAt) < GPS_3D_FIX_PREFERRED_MS) return true;

        LastFix fix;
        fix.latitude = nmea.getLatitude();
        fix.longitude = nmea.getLongitude();
        // altitude comes from GGA only: keep the previous one if not available
        if (!nmea.getAltitude(fix.altitude)) {
            fix.altitude = _lastFix.valid ? _lastFix.altitude : 0;
        }
        fix.satellites = nmea.getNumSatellites();
        fix.timestamp = getTimestamp();
        fix.acquiredAt = arduinoUptimeMillis();
        fix.fixMode = mode;
        fix.valid = true;
        _lastFix = fix;
        return true;
    }

    /// Count advancing dated RMC fixes. Duplicate UTC cannot renew the sample.
    void updateTime() {
        const uint32_t epoch = currentEpoch();
        if (!epoch || epoch < datedEpoch) time_valid = 0;
        if (epoch == datedEpoch) return;
        const uint64_t now = arduinoUptimeMillis();
        if (now - datedAt > 2000) time_valid = 0;
        if (epoch && epoch > datedEpoch && time_valid < 4) ++time_valid;
        datedEpoch = epoch;
        datedAt = now;

        if (_time_sync_needed && _clock && time_valid >= 4 && timeSyncAllowed()) {
            _clock->advanceTo(datedEpoch);
            _time_sync_needed = false;
            _last_time_sync = now;
        }
    }

    /// Require recent dated samples even when unrelated sentences keep arriving.
    bool settledTime() {
        return time_valid >= 3 && isValid() && arduinoUptimeMillis() - datedAt <= 2000;
    }

    /// Check whether the current search has allowed time for a pending clock update.
    bool timeSyncSettled() const {
        return _clock == nullptr || !_time_sync_needed || time_valid > 3;
    }

    /// Convert the current receiver fields to Unix seconds, returning zero for invalid fields.
    uint32_t currentEpoch() {
        return GpsGuard::epochFromFields(nmea.getYear(), nmea.getMonth(), nmea.getDay(),
                                         nmea.getHour(), nmea.getMinute(), nmea.getSecond());
    }

    /// Ask the optional GPS guard whether the proposed clock change is acceptable.
    bool timeSyncAllowed() {
#ifdef GPS_GUARD
        return _guard.acceptTime(datedEpoch, _clock->getCurrentTime());
#else
        return GpsGuard::automaticTimeStepAllowed(datedEpoch, _clock->getCurrentTime());
#endif
    }

public:
    /// Borrow the serial driver and optional clock for the lifetime of the provider.
    MicroNMEALocationProvider(NmeaGpsDriver& driver, mesh::RTCClock* clock = nullptr)
        : nmea(_nmeaBuffer, NMEA_BUFFER_LEN), _clock(clock), _driver(&driver) {}

    /// Start the receiver and initialize timing for a new acquisition.
    void begin() override {
        _begin_calls++;
        _onceDeadline = 0;
        const bool wasActive = _driver->isActive();
        _driver->begin();
        if (!wasActive) {
            _acquisitionStarted = arduinoUptimeMillis();
            _firstFixInWindow = 0;
            _goodFixInWindow = false;
        }
        if (_gpsPeriodSeconds > 0 && _driver->isActive()) {
            nmea.clear();
            time_valid = 0;
            _acquiringPeriodically = true;
            _hadFixAtAcquisitionStart = _lastFix.valid;
            _acquisitionStarted = arduinoUptimeMillis();
            _firstFixInWindow = 0;
            _goodFixInWindow = false;
        }
    }

    /// Request a hardware reset from the serial driver.
    void reset() override {
        _driver->reset();
    }

    /// Cancel pending searches and clear live parser state while retaining the saved fix.
    void stop() override {
        _stop_calls++;
        _onceDeadline = 0;
        _acquiringPeriodically = false;
        _driver->stop();
        nmea.clear();
        time_valid = 0;
    }

    /// Report whether the serial receiver is running and enabled.
    bool isActive() override {
        return _driver->isActive();
    }

    /// Check whether the driver can read a physical enable switch.
    bool hasHardwareEnableState() const override {
        return _driver->hasHardwareEnableState();
    }

    /// Return the receiver switch state, defaulting to enabled when absent.
    bool isHardwareEnabled() const override {
        return _driver->isHardwareEnabled();
    }

    /// Probe the UART for receiver activity using a timeout in milliseconds.
    bool detect(uint32_t timeout_ms) override {
        return _driver->detect(timeout_ms);
    }

    /// Set the delay in seconds and make the next periodic search due immediately.
    void setGpsPeriod(uint32_t seconds) override {
        _gpsPeriodSeconds = seconds;
        _nextAcquisition = arduinoUptimeMillis();
        _acquiringPeriodically = false;
    }

    /// Return the delay in seconds, or zero for continuous acquisition.
    uint32_t getGpsPeriod() const override {
        return _gpsPeriodSeconds;
    }

    /// Set the timeout in seconds for periodic searches begun without a valid fix.
    void setFirstFixTimeout(uint32_t seconds) override {
        _firstFixTimeoutSeconds = seconds;
    }

    /// Return the first-fix timeout in seconds, or zero for no limit.
    uint32_t getFirstFixTimeout() const override {
        return _firstFixTimeoutSeconds;
    }

    /// Return seconds since the current or last search began.
    uint32_t getAcquisitionAge() const override {
        return (arduinoUptimeMillis() - _acquisitionStarted) / 1000UL;
    }

    /// Bring the next search forward or temporarily enable an idle receiver.
    bool startOnce() override {
        if (_gpsOn) { // already on, acquire now
            _nextAcquisition = arduinoUptimeMillis();
            return true;
        }
        setGpsOn(true);
        _onceDeadline = arduinoUptimeMillis() + GPS_PERIODIC_ACQUISITION_TIMEOUT_MS;
        return true;
    }

    /// Clear old parser data and request synchronization from fresh samples.
    void syncTime() override {
        nmea.clear();
        time_valid = 0;
        LocationProvider::syncTime();
    }

#ifdef GPS_GUARD
    /// Borrow the guard used to validate serial fixes and time updates.
    GpsGuard* getGuard() override { return &_guard; }
    /// Report whether a fix has passed the guard.
    bool hasValidFix() override { return _lastFix.valid; }
    /// Return saved latitude in microdegrees, or zero before a fix passes the guard.
    long getLatitude() override { return _lastFix.latitude; }
    /// Return saved longitude in microdegrees, or zero before a fix passes the guard.
    long getLongitude() override { return _lastFix.longitude; }
    /// Return saved altitude in millimetres, or zero before a fix passes the guard.
    long getAltitude() override { return _lastFix.altitude; }
#else
    /// Return saved latitude in microdegrees, falling back to the live parser.
    long getLatitude() override {
        if (_lastFix.valid) return _lastFix.latitude;
        return isValid() ? nmea.getLatitude() : 0;
    }
    /// Return saved longitude in microdegrees, falling back to the live parser.
    long getLongitude() override {
        if (_lastFix.valid) return _lastFix.longitude;
        return isValid() ? nmea.getLongitude() : 0;
    }
    /// Return saved or live altitude in millimetres, or zero when unavailable.
    long getAltitude() override {
        if (_lastFix.valid) return _lastFix.altitude;
        long alt = 0;
        nmea.getAltitude(alt);
        return alt;
    }
#endif

    /// Write GPS time minus local time in seconds once the receiver clock settles.
    bool getClockOffset(long& offset) override {
        if (_clock == nullptr || !settledTime()) return false;
        offset = (long)((int64_t)datedEpoch - _clock->getCurrentTime());
        return true;
    }

    /// Apply settled GPS time immediately after the caller has checked the proposed change.
    bool applyTimeNow() override {
        if (_clock == nullptr || !settledTime()) return false;
        _clock->setCurrentTime(datedEpoch);
        _time_sync_needed = false;
        _last_time_sync = arduinoUptimeMillis();
        return true;
    }
    /// Return the saved satellite count or the live count before the first saved fix.
    long satellitesCount() override {
        return _lastFix.valid ? _lastFix.satellites : nmea.getNumSatellites();
    }
    /// Require a valid receiver fix and coordinates within geographic bounds.
    bool isValid() override {
        return nmea.isValid() && validCoordinates(nmea.getLatitude(), nmea.getLongitude());
    }

    /// Return current Unix seconds or the saved timestamp if live time is unusable.
    long getTimestamp() override {
        if (!isValid()) return _lastFix.timestamp;
        uint32_t t = currentEpoch();
        return t != 0 ? t : _lastFix.timestamp;
    }

    /// Discard pending UART bytes.
    void drain() override { _driver->drain(); }
    /// Borrow the current sentence until the parser buffer changes.
    const char* getSentence() const { return nmea.getSentence(); }

    /// Forward a command to the serial driver for NMEA framing.
    void sendSentence(const char* sentence) override {
        _driver->sendNmeaSentence(sentence);
    }

    /// Parse incoming sentences until one matches the prefix or the millisecond timeout expires.
    bool waitFor(const char* prefix, uint32_t timeout_ms) override {
        const size_t prefixLength = strlen(prefix);
        const uint64_t deadline = arduinoUptimeMillis() + timeout_ms;
        while (arduinoUptimeMillis() < deadline) {
            if (_driver->available() > 0) {
                const char c = (char)_driver->read();
#ifdef GPS_NMEA_DEBUG
                Serial.print(c);
#endif
                if (feedParser(c) && strncmp(nmea.getSentence(), prefix, prefixLength) == 0) {
                    return true;
                }
            } else {
                yield();
            }
        }
        return false;
    }

    /// Process incoming fixes, schedule receiver power changes and service clock updates.
    void loop() override {
        if (_driver->pollGpsSwitch()) _gpsOn = true;

        if (_onceDeadline != 0) {
            if (_goodFixInWindow && _onceDeadline > arduinoUptimeMillis() + GPS_FIX_SETTLE_MS) {
                _onceDeadline = arduinoUptimeMillis() + GPS_FIX_SETTLE_MS;
            }
            if (arduinoUptimeMillis() >= _onceDeadline) {
                if (_driver->isActive()) {
                    setGpsOn(false);
                } else { // do not stop twice
                    _gpsOn = false;
                    _onceDeadline = 0;
                    _acquiringPeriodically = false;
                }
            }
        }

        if (_gpsOn && _gpsPeriodSeconds > 0 && !_acquiringPeriodically &&
            arduinoUptimeMillis() >= _nextAcquisition) {
            startPeriodicAcquisition();
        }
        if (!_driver->isActive()) return;

        while (_driver->available() > 0) {
            const char c = (char)_driver->read();
            _uart_bytes++;
            _last_uart_ms = arduinoUptimeMillis();
            _uart_seen = true;
#ifdef GPS_NMEA_DEBUG
            Serial.print(c);
#endif
            const bool parsed = feedParser(c);

            if ((c == '\0' || c == '\r' || c == '\n') && nmea.getSentence()[0] != '\0') {
                if (MicroNMEA::testChecksum(nmea.getSentence())) {
                    _nmea_checksum_ok++;
                    _last_nmea_ms = arduinoUptimeMillis();
                    _nmea_seen = true;

                    const char* messageId = nmea.getMessageID();
                    if (isGsa(messageId)) parseGsa(nmea.getSentence());
                    if (parsed && !isValid()) time_valid = 0;
#ifdef GPS_GUARD
                    if (parsed && !isValid() &&
                        (strcmp(messageId, "GGA") == 0 || strcmp(messageId, "RMC") == 0)) {
                        _guard.noFix(nmea.getNumSatellites());
                    }
#endif
                    if (parsed && isValid() &&
                        (strcmp(messageId, "GGA") == 0 || strcmp(messageId, "RMC") == 0)) {
                        const bool dated = strcmp(messageId, "RMC") == 0;
                        if (dated && datedEpoch && currentEpoch() == datedEpoch) continue;
                        if (!saveFix()) continue;  // incoherent snapshot
                        if (!_time_sync_needed && _clock && arduinoUptimeMillis() - _last_time_sync > TIME_SYNC_INTERVAL) {
                            _time_sync_needed = true;
                        }
                        if (dated) updateTime();
                        if (_firstFixInWindow == 0) {
                            _firstFixInWindow = arduinoUptimeMillis();
                            fixStatsFix((uint32_t)(_firstFixInWindow - _acquisitionStarted));
                        }
                        // after a 2D fix the GPS stays on (up to the acquisition timeout)
                        // to give the receiver a chance to get a 3D fix
                        const uint8_t mode = currentFixMode();
                        if (mode == 0 || mode == 3) _goodFixInWindow = true;
                        if (_acquiringPeriodically && _goodFixInWindow) {
                            // stay on until a pending time sync has been tried, even past the settle
                            // time: after a hot start the fix can come before the time is steady, and
                            // the window would close unsynced until the next period. The acquisition
                            // timeout below still bounds it.
                            if (timeSyncSettled() &&
                                (nmea.getNumSatellites() >= GPS_MIN_SATS_FOR_FIX ||
                                 (arduinoUptimeMillis() - _firstFixInWindow) >= GPS_FIX_SETTLE_MS)) {
                                finishPeriodicAcquisition();
                                return;
                            }
                        }
                    }
                } else {
                    _nmea_checksum_bad++;
                }
            }
        }

        // Keep the chosen window after the first fix so it can settle before power-down.
        if (_acquiringPeriodically) {
            const uint32_t limit = _hadFixAtAcquisitionStart || (!_firstFixTimeoutSeconds && _lastFix.valid)
                ? GPS_PERIODIC_ACQUISITION_TIMEOUT_MS : _firstFixTimeoutSeconds * 1000UL;
            if (limit > 0 && (arduinoUptimeMillis() - _acquisitionStarted) >= limit) {
                finishPeriodicAcquisition();
                return;
            }
        }
    }

    /// Write UART counts, checksum results, sample ages and fix mode into the supplied buffer.
    void formatDiagnostics(char* out, size_t out_size) override {
        if (out_size == 0) return;

        char uart_age[11];
        char nmea_age[11];
        char fix_age[11];
        formatAge(uart_age, sizeof(uart_age), _uart_seen, _last_uart_ms);
        formatAge(nmea_age, sizeof(nmea_age), _nmea_seen, _last_nmea_ms);
        formatAge(fix_age, sizeof(fix_age), _lastFix.valid, _lastFix.acquiredAt);

        snprintf(out, out_size,
            "en:%u ub:%lu ua:%s ok:%lu bad:%lu na:%s sat:%ld fix:%u fa:%s bc:%lu sc:%lu",
            isActive() ? 1U : 0U,
            (unsigned long)_uart_bytes,
            uart_age,
            (unsigned long)_nmea_checksum_ok,
            (unsigned long)_nmea_checksum_bad,
            nmea_age,
            satellitesCount(),
            isValid() ? 1U : 0U,
            fix_age,
            (unsigned long)_begin_calls,
            (unsigned long)_stop_calls);
        // fix mode from GSA (1 none, 2 2D, 3 3D, 0 no recent GSA)
        const size_t len = strlen(out);
        if (len < out_size) snprintf(out + len, out_size - len, " fm:%u", currentFixMode());
    }
};
