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

        /// Write the clock stop control. The return value does not verify the bus transaction.
        bool stop(bool stop);

    protected:

    public:
        /// Probe address 0x32 and initialize clock registers if the device responds.
        bool begin(TwoWire *wire);
        /// Write calendar fields in BCD while the clock is stopped. Bus errors are not reported.
        bool setTime(struct tm *t);
        /// Read calendar fields into the supplied tm without checking I2C status.
        bool getTime(struct tm *t);
        /// Convert a DateTime to UTC calendar fields and write them to the clock.
        void adjust(DateTime t);
        
        /// Convert the clock calendar through mktime and return a DateTime.
        DateTime now();
        /// Return seconds obtained by interpreting the clock calendar with mktime.
        uint32_t unixtime();

        /// Request a single-byte RAM write and report whether the requested length was nonzero after clipping.
        bool writeRAM(uint8_t address, uint8_t value);
        /// Request a RAM write and return the clipped length independently of I2C status.
        size_t writeRAM(uint8_t address, uint8_t *value, size_t len);
        /// Read RAM up to the driver limit. False indicates an out-of-range starting address.
        bool readRAM(uint8_t address, uint8_t *value, size_t len);
        /// Read one RAM byte, leaving the default 0xFF if no data is returned.
        uint8_t readRAM(uint8_t address);

};

#endif
