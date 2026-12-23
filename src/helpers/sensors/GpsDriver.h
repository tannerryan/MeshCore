#pragma once

#include <stdint.h>

/// Control receiver power, detection and an optional hardware switch.
class GpsDriver {
public:
    /// Allow destruction through the common receiver interface.
    virtual ~GpsDriver() = default;

    /// Start communication with the receiver.
    virtual void begin() = 0;
    /// Reset the active receiver when the hardware supports it.
    virtual void reset() = 0;
    /// Stop acquisition and release any claimed supply.
    virtual void stop() = 0;
    /// Report whether the receiver is running and enabled.
    virtual bool isActive() const = 0;
    /// Report whether a physical enable input can be sampled.
    virtual bool hasHardwareEnableState() const { return false; }
    /// Read the enable input, defaulting to enabled when absent.
    virtual bool isHardwareEnabled() const { return true; }
    /// Poll for a switch transition that requests GPS in software.
    virtual bool pollGpsSwitch() { return false; }
    /// Probe for a receiver with a driver-specific timeout in milliseconds.
    virtual bool detect(uint32_t timeout_ms) = 0;
};
