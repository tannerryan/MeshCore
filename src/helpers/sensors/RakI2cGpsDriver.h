#pragma once

#include "GpsDriver.h"
#include <helpers/RefCountedDigitalPin.h>

#include <SparkFun_u-blox_GNSS_Arduino_Library.h>
#include "GpsGuard.h"   // epochFromFields()

/// Control and read a WisBlock RAK12500 receiver through the u-blox I2C interface.
class RakI2cGpsDriver : public GpsDriver {
    TwoWire& _wire;
    SFE_UBLOX_GNSS _gnss;
    RefCountedDigitalPin* _rail;
    uint32_t _lastTow = UINT32_MAX;
    bool _detected = false;
    bool _started = false;

    /// Probe the shared supply without resetting other modules on it.
    bool probeRak12500() {
#if !defined(RAK_3401) && !defined(ETHERNET_ENABLED)
        if (!_rail) {
            digitalWrite(WB_IO2, HIGH);
            pinMode(WB_IO2, OUTPUT);
        }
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
            // Permit a second I2C check within the eight-millisecond PVT request.
            _gnss.setI2CpollingWait(2);
            if (_rail) _rail->claim();
            return true;
        }
        return false;
    }

public:
    /// Use the supplied I2C bus for detection and subsequent receiver reads.
    RakI2cGpsDriver(TwoWire& wire = Wire, RefCountedDigitalPin* rail = nullptr) : _wire(wire), _rail(rail) {}

    /// Enable a receiver previously found by detect().
    void begin() override {
        if (!_detected || _started) return;
        if (_rail) _rail->claim();
        _started = true;
    }

    /// Leave the receiver running because this driver has no separate reset line.
    void reset() override {}

    /// Release only the explicitly managed supply.
    void stop() override {
        if (_started && _rail) _rail->release();
        _started = false;
    }

    /// Report whether the detected module is started.
    bool isActive() const override {
        return _started;
    }

    /// Probe the powered module. The timeout is unused.
    bool detect(uint32_t) override {
        if (_detected) return true;

        if (probeRak12500()) {
            _detected = true;
            _started = true;
        }
        return _detected;
    }

    /// Report whether any earlier probe found the receiver.
    bool isDetected() const { return _detected; }

    /// Check the fix flag only after receiving a NAV-PVT record.
    bool hasFix() {
        // The library can return its cached flag after an unsuccessful refresh.
        if (!_started || !_gnss.getPVT(8) || !_gnss.packetUBXNAVPVT) return false;
        const auto& pvt = _gnss.packetUBXNAVPVT->data;
        if (pvt.iTOW == _lastTow) return false;
        _lastTow = pvt.iTOW;
        return pvt.flags.bits.gnssFixOK;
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
    uint32_t getTimestamp() {
        const auto& pvt = _gnss.packetUBXNAVPVT->data;
        if (!pvt.valid.bits.validDate || !pvt.valid.bits.validTime || !pvt.valid.bits.fullyResolved ||
            (pvt.flags2.bits.confirmedAvai && (!pvt.flags2.bits.confirmedDate || !pvt.flags2.bits.confirmedTime))) {
            return 0;
        }
        return GpsGuard::epochFromFields(pvt.year, pvt.month, pvt.day, pvt.hour, pvt.min, pvt.sec);
    }
};
