#pragma once

#include "GpsDriver.h"

#include <SparkFun_u-blox_GNSS_Arduino_Library.h>
#include "GpsGuard.h"   // epochFromFields()

/// Control and read a WisBlock RAK12500 receiver through the u-blox I2C interface.
class RakI2cGpsDriver : public GpsDriver {
    TwoWire& _wire;
    SFE_UBLOX_GNSS _gnss;
    uint8_t _powerPin = 0;
    bool _detected = false;
    bool _started = false;
    bool _pvtSeen = false;   // a NAV-PVT has been received since boot

    /// Probe one power pin and configure UBX output if the module responds.
    bool probeRak12500(uint8_t powerPin) {
#if defined(ETHERNET_ENABLED) && defined(RAK_BOARD)
        if (powerPin == WB_IO2) return false;
#endif

#ifndef RAK_3401
        pinMode(powerPin, OUTPUT);
        digitalWrite(powerPin, LOW);
        delay(500);
        digitalWrite(powerPin, HIGH);
#endif
        delay(500);

        if (_gnss.begin(_wire)) {
            _gnss.setI2COutput(COM_TYPE_UBX);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_GPS);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_GALILEO);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_GLONASS);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_SBAS);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_BEIDOU);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_IMES);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_QZSS);
            _gnss.setMeasurementRate(1000);
            _gnss.saveConfigSelective(VAL_CFG_SUBSEC_IOPORT);
            _powerPin = powerPin;
            return true;
        }

#ifndef RAK_3401
        if (powerPin == WB_IO2) {
            // Keep 3V3_S asserted after a failed probe so the serial GPS retains power.
            digitalWrite(powerPin, HIGH);
        } else {
            pinMode(powerPin, INPUT);
        }
#endif
        return false;
    }

public:
    /// Use the supplied I2C bus for detection and subsequent receiver reads.
    RakI2cGpsDriver(TwoWire& wire = Wire) : _wire(wire) {}

    /// Enable a receiver previously found by detect().
    void begin() override {
        if (!_detected) return;
#ifndef RAK_3401
        pinMode(_powerPin, OUTPUT);
        digitalWrite(_powerPin, HIGH);
#endif
        _started = true;
    }

    /// Leave the receiver running because this driver has no separate reset line.
    void reset() override {}

    /// Stop polling and deassert the detected power pin where supported.
    void stop() override {
        if (_detected) {
#ifndef RAK_3401
            pinMode(_powerPin, OUTPUT);
            digitalWrite(_powerPin, LOW);
#endif
        }
        _started = false;
    }

    /// Report whether the detected module is started.
    bool isActive() const override {
        return _started;
    }

    /// Probe candidate pins in order, leaving a detected module powered. The timeout is unused.
    bool detect(uint32_t) override {
        if (_detected) return true;

        if (probeRak12500(WB_IO2) || probeRak12500(WB_IO4) || probeRak12500(WB_IO5)) {
            _detected = true;
            _started = true;
        }
        return _detected;
    }

    /// Report whether any earlier probe found the receiver.
    bool isDetected() const { return _detected; }

    /// Check the fix flag only after receiving a NAV-PVT record.
    bool hasFix() {
        if (!_started) return false;
        // The library allocates its NAV-PVT record without clearing it: until the first reply has
        // arrived, the fix flag and every other field are whatever was on the heap.
        if (!_pvtSeen) {
            if (!_gnss.getPVT(8)) return false;
            _pvtSeen = true;
        }
        return _gnss.getGnssFixOk(8);
    }
    /// Convert receiver latitude to signed microdegrees.
    long getLatitude() { return _gnss.getLatitude(2) / 10; }
    /// Convert receiver longitude to signed microdegrees.
    long getLongitude() { return _gnss.getLongitude(2) / 10; }
    /// Return receiver altitude in millimetres.
    long getAltitude() { return _gnss.getAltitude(2); }
    /// Return the satellite count from the navigation solution.
    long getSatellites() { return _gnss.getSIV(2); }
    /// Validate the date and time fields before conversion to Unix seconds, returning zero on error.
    long getTimestamp() {
        return GpsGuard::epochFromFields(_gnss.getYear(2), _gnss.getMonth(2), _gnss.getDay(2),
                                         _gnss.getHour(2), _gnss.getMinute(2), _gnss.getSecond(2));
    }
};
