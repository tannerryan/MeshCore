/**
 * @file RAK12035_SoilMoisture.h
 * @author Bernd Giesecke (bernd.giesecke@rakwireless.com)
 * @brief Header file for Class RAK12035
 * @version 0.1
 * @date 2021-11-20
 * 
 * Updates for MeshCore integration
 * Ken Privitt
 * 2/26/2026
 * 
 * @copyright Copyright (c) 2021
 * 
 */
#ifndef RAK12035_SOILMOISTURE_H
#define RAK12035_SOILMOISTURE_H
#endif

#ifndef ENABLE_RAK12025_CALIBRATION
#define ENABLE_RAK12025_CALIBRATION = 0

#include <Arduino.h>
#include <Wire.h>

#define RAK12035_I2C_ADDR_DEFAULT   0x20
#define RAK12035_0_ADDR             0x20
#define RAK12035_1_ADDR             0x21
#define RAK12035_2_ADDR             0x22

// Command codes used by the RAK12035 firmware
#define SOILMOISTURESENSOR_GET_CAPACITANCE   0x01   // (r)   2 bytes
#define SOILMOISTURESENSOR_GET_I2C_ADDR      0x02   // (r)   1 bytes
#define SOILMOISTURESENSOR_SET_I2C_ADDR      0x03   // (w)   1 bytes
#define SOILMOISTURESENSOR_GET_VERSION       0x04   // (r)   1 bytes
#define SOILMOISTURESENSOR_GET_TEMPERATURE   0x05   // (r)   2 bytes
#define SOILMOISTURESENSOR_SET_SLEEP         0x06   // (w)   1 bytes
#define SOILMOISTURESENSOR_SET_WET_CAL       0x07   // (w)   2 bytes
#define SOILMOISTURESENSOR_SET_DRY_CAL       0x08   // (w)   2 bytes
#define SOILMOISTURESENSOR_GET_MOISTURE      0x09   // (r)   1 bytes
#define SOILMOISTURESENSOR_GET_WET_CAL       0x0A   // (r)   2 bytes
#define SOILMOISTURESENSOR_GET_DRY_CAL       0x0B   // (r)   2 bytes

/// Read one RAK12035 probe and manage its wet and dry calibration values over I2C.
class RAK12035_SoilMoisture
{
public:
    /// Remember the device address and leave the I2C bus unassigned until setup().
    RAK12035_SoilMoisture(uint8_t addr = RAK12035_I2C_ADDR_DEFAULT);

    /// Borrow and initialize the selected I2C bus before calling begin().
    void setup(TwoWire& i2c);
    /// Probe the constructor address after optional calibration setup. The address argument is unused.
    bool begin(uint8_t addr);
    /// Write moisture percentage and whole degrees Celsius, returning false for detected error markers.
    bool getEvent(uint8_t *humidity, uint16_t *temperature);
   
    /// Read the raw two-byte capacitance value.
    uint16_t get_sensor_capacitance();
    /// Read the address reported by the probe.
    uint8_t get_I2C_address();
    /// Request an address change on the probe without changing the address held by this driver.
    bool set_sensor_addr(uint8_t addr);
    /// Read the sensor firmware version byte.
    uint8_t get_sensor_version();
    /// Return temperature in degrees Celsius on success or the raw word on read failure.
    float get_sensor_temperature();
    /// Send the sleep command without switching the shared slot supply.
    bool sensor_sleep();
    /// Store the raw capacitance corresponding to fully wet soil.
    bool set_humidity_full(uint16_t hundred_val);
    /// Store the raw capacitance corresponding to dry soil.
    bool set_humidity_zero(uint16_t zero_val);
    /// Read moisture percentage directly on firmware above version 2 or calculate it from capacitance.
    uint8_t get_sensor_moisture();
    /// Read the moisture percentage byte directly from the sensor.
    uint8_t get_sensor_humid();
    /// Return the wet calibration word or 0xFFFF if the read fails.
    uint16_t get_humidity_full();
    /// Return the dry calibration word or 0xFFFF if the read fails.
    uint16_t get_humidity_zero();

    /// Send a command and require the full requested response after a 20 ms delay.
    bool read_rak12035(uint8_t cmd, uint8_t *data, uint8_t length);
    /// Send the command and data together and wait 20 ms after a successful transfer.
    bool write_rak12035(uint8_t cmd, uint8_t *data, uint8_t length);

    /// Accept a sensor version other than 0x00 or 0xFF as a response.
    bool query_sensor(); 
    /// Poll an already powered sensor. Timeout returns false and the success path has no return value.
    bool sensor_on();
    /// Poll for a valid version with a 500 ms timeout, leaving the reset pin untouched.
    bool reset();

    uint16_t _dry_cal;
    uint16_t _wet_cal;

private:
    /// Declare a register read hook with no implementation in this driver.
    bool read_reg(uint8_t reg, uint8_t *data, uint8_t len);
    /// Declare a register write hook with no implementation in this driver.
    bool write_reg(uint8_t reg, uint8_t *data, uint8_t len);

    TwoWire *_i2c = &Wire;
    uint8_t _addr;

    uint16_t default_dry_cal = 2000;
    uint16_t default_wet_cal = 50;
    uint8_t _capacitance = 0;
    uint16_t _temperature = 0;
    uint8_t _moisture = 0;
};
#endif
