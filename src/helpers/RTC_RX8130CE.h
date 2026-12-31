#ifndef __RTC_RX8130CE_H__
#define __RTC_RX8130CE_H__

#include <Arduino.h>
#include <Wire.h>
#include <time.h>
#include "RTClib.h"

/// Access the RX8130CE clock and its RAM through an Arduino I2C bus.
class RTC_RX8130CE : RTC_I2C {
    private:
        const uint8_t _addr = 0x32;

        /// Write one control register and report I2C success.
        bool writeControl(uint8_t reg, uint8_t value);

    protected:

    public:
        /// Probe address 0x32 and initialize clock registers if the device responds.
        bool begin(TwoWire *wire);
        /// Write the calendar with a one-hot weekday and restart the clock.
        bool setTime(struct tm *t);
        /// Read calendar fields and validate the weekday mask.
        bool getTime(struct tm *t);
        /// Convert a DateTime to UTC calendar fields and write them to the clock.
        bool adjust(DateTime t);
        
        /// Convert the clock calendar through mktime and return a DateTime.
        DateTime now();
        /// Return seconds obtained by interpreting the clock calendar with mktime.
        uint32_t unixtime();

        /// Write one RAM byte at offset 0 through 3.
        bool writeRAM(uint8_t address, uint8_t value);
        /// Return the clipped byte count, or zero on failure.
        size_t writeRAM(uint8_t address, uint8_t *value, size_t len);
        /// Read through offset 3 at most. Report invalid input or bus failure.
        bool readRAM(uint8_t address, uint8_t *value, size_t len);
        /// Read one RAM byte, leaving the default 0xFF if no data is returned.
        uint8_t readRAM(uint8_t address);

};

#endif
