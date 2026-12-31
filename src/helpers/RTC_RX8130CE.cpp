#include "RTC_RX8130CE.h"
#include "RTClib.h"


bool RTC_RX8130CE::writeControl(uint8_t reg, uint8_t value) {
    uint8_t command[] = {reg, value};
    return i2c_dev->write(command, sizeof(command));
}

bool RTC_RX8130CE::begin(TwoWire *wire) {
    if (i2c_dev) {
       delete i2c_dev;
    }

    i2c_dev = new Adafruit_I2CDevice(this->_addr, wire);
    if (!i2c_dev->begin()) {
       return false;
    }

    // Leave the voltage-low flag intact until the calendar is set.
    return writeControl(0x30, 0) && writeControl(0x1C, 0) &&
           writeControl(0x1E, 0) && writeControl(0x1F, 0) &&
           writeControl(0x1E, 0) && writeControl(0x28, 0) &&
           writeControl(0x26, 0);
}

bool RTC_RX8130CE::setTime(struct tm *t) {
    if (!t || t->tm_wday < 0 || t->tm_wday > 6) return false;
    uint8_t buf[8];
    buf[0] = 0x10;
    buf[1] = bin2bcd(t->tm_sec) & 0x7F;
    buf[2] = bin2bcd(t->tm_min) & 0x7F;
    buf[3] = bin2bcd(t->tm_hour) & 0x3F;
    buf[4] = 1U << t->tm_wday;
    buf[5] = bin2bcd(t->tm_mday) & 0x3F;
    buf[6] = bin2bcd(t->tm_mon + 1) & 0x1F;
    buf[7] = bin2bcd((t->tm_year - 100));

    if (!writeControl(0x1E, 0x40)) return false;  // Stop the clock.
    const bool written = i2c_dev->write(buf, sizeof(buf));
    return writeControl(0x1E, 0) && written;  // Restart even if the write failed.
}

bool RTC_RX8130CE::adjust(DateTime dt) {
   struct tm *atv;
   time_t utime;

   utime = (time_t)dt.unixtime();
   atv = gmtime(&utime);

   return setTime(atv);
}

DateTime RTC_RX8130CE::now() {
   return DateTime(unixtime());
}

uint32_t RTC_RX8130CE::unixtime() {
   struct tm atv{};
   return getTime(&atv) ? (uint32_t)mktime(&atv) : 0;
}

bool RTC_RX8130CE::getTime(struct tm *t) {
    uint8_t buff[7];

    buff[0] = 0x10;

    if (!t || !i2c_dev->write_then_read(buff, 1, buff, 7)) return false;
    const uint8_t day = buff[3] & 0x7F;
    if (!day || (day & (day - 1))) return false;

    t->tm_sec =  bcd2bin(buff[0] & 0x7F);
    t->tm_min =  bcd2bin(buff[1] & 0x7F);
    t->tm_hour = bcd2bin(buff[2] & 0x3F);
    t->tm_wday = 0;
    while ((1U << t->tm_wday) != day) ++t->tm_wday;
    t->tm_mday = bcd2bin(buff[4] & 0x3F);
    t->tm_mon =  bcd2bin(buff[5] & 0x1F) - 1;
    t->tm_year = bcd2bin(buff[6]) + 100;

    return true;
}

bool RTC_RX8130CE::writeRAM(uint8_t address, uint8_t value) {
    return this->writeRAM(address, &value, 1);
}

size_t RTC_RX8130CE::writeRAM(uint8_t address, uint8_t *value, size_t len) {
    if (address >= 4 || !value || !len) return 0;
    if (len > 4U - address) len = 4U - address;

    uint8_t buf[5];
    buf[0] = 0x20 + address;
    for (size_t i = 0; i < len; ++i) buf[i + 1] = value[i];
    return i2c_dev->write(buf, len + 1) ? len : 0;
}

bool RTC_RX8130CE::readRAM(uint8_t address, uint8_t *value, size_t len) {
    if (address >= 4 || !value || !len) return false;
    if (len > 4U - address) len = 4U - address;
    uint8_t real_address = 0x20 + address;
    return i2c_dev->write_then_read(&real_address, 1, value, len);
}

uint8_t RTC_RX8130CE::readRAM(uint8_t address) {
    uint8_t value = 0xFF;
    return readRAM(address, &value, 1) ? value : 0xFF;
}
