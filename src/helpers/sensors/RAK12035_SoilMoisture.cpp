/*----------------------------------------------------------------------*
 * RAK12035_SoilMoistureSensor.cpp - Arduino library for the Sensor     *
 * version of I2C Soil Moisture Sensor version from Chrirp              *
 * (https://github.com/Miceuz/i2c-moisture-sensor).                     *
 *                                                                      *
 * Ingo Fischer 11Nov2015                                               *
 * https://github.com/Apollon77/I2CSoilMoistureSensor                   *
 *                                                                      *    
 * Ken Privitt 8Feb2026                                                 *
 * Adapted for MeshCore Firmware Stack                                  *
 *                                                                      *                        
 * MIT license                                                          *
 *                                                                      *
 * This file contains a collection of routines to access the            *
 * RAK12035 Soil Moisture Sensor via I2C. The sensor provides           *
 * Soil Temperature and capacitance-based Soil Moisture Readings.       *
 *                                                                      *
 *----------------------------------------------------------------------*/

#include "RAK12035_SoilMoisture.h"
#include "MeshCore.h"
#include <Wire.h>

RAK12035_SoilMoisture::RAK12035_SoilMoisture(uint8_t addr)
{
    _addr = addr;   // Save the sensor's I2C address
    _i2c = nullptr;
}

void RAK12035_SoilMoisture::setup(TwoWire &i2c)

{
    _i2c = &i2c;                  // assigns the bus pointer
    _i2c->begin();                // Initialize the bus to Wire or Wire1
}

bool RAK12035_SoilMoisture::begin(uint8_t addr)
{
    if (_i2c == nullptr) {
        MESH_DEBUG_PRINTLN("RAK12035 ERROR: I2C bus not set!");
        return false;
}

    uint16_t _dry_cal = 200;
    uint16_t _wet_cal = 600;
    uint8_t _version = 0;
    uint8_t _addr;

#if ENABLE_RAK12035_CALIBRATION 
    // Calibration builds seed both limits. Telemetry queries then track the dry maximum and wet minimum.
    uint16_t _wet = 2000;
     set_humidity_full(_wet);

   uint16_t _dry = 50;
   set_humidity_zero(_dry);
#endif

       if (query_sensor()) {
             MESH_DEBUG_PRINTLN("begin() - Sensor responded with valid version");
             return true;
    }
    else {
        MESH_DEBUG_PRINTLN("begin() - Sensor version FAIL");
        return false;
    }
}

uint16_t RAK12035_SoilMoisture::get_sensor_capacitance()            //Command 01 - (r) 2 byte
{
    uint8_t buf[2] = {0};
    if (!read_rak12035(SOILMOISTURESENSOR_GET_CAPACITANCE, buf, 2)) {
        MESH_DEBUG_PRINTLN("Function 1: get_capacitance() FAIL: Bad data returned = %02X %02X", buf[0], buf[1]);
        return (buf[0] << 8) | buf[1];   // return raw for debugging
    }
    uint16_t cap = (buf[0] << 8) | buf[1];
    MESH_DEBUG_PRINTLN("Function 1: get_capacitance() SUCCESS: Capacitance = %d", cap);
    return cap;
}


uint8_t RAK12035_SoilMoisture::get_I2C_address()                     //Command 02 - (r) 1 byte
{
    uint8_t addr = 0;
    if (!read_rak12035(SOILMOISTURESENSOR_GET_I2C_ADDR, &addr, 1)) {
        MESH_DEBUG_PRINTLN("Function 2: get_I2C_address() FAIL: Bad data returned = %02X", addr);
        return addr;   // return raw for debugging
    }
    MESH_DEBUG_PRINTLN("Function 2: get_I2C_address() SUCCESS: I2C Address = %02X", addr);
    return addr;
}


bool RAK12035_SoilMoisture::set_sensor_addr(uint8_t addr)           //Command 03 - (w) 1 byte
{
    if (!write_rak12035(SOILMOISTURESENSOR_SET_I2C_ADDR, &addr, 1)) {
        MESH_DEBUG_PRINTLN("Function 3: set_I2C_address() FAIL: Could not set new address %02X", addr);
        return false;
    }
    MESH_DEBUG_PRINTLN("Function 3: set_I2C_address() SUCCESS: New address = %02X", addr);
    return true;
}


uint8_t RAK12035_SoilMoisture::get_sensor_version()                 // Command 04 - 1 byte
{
    uint8_t v = 0;

    read_rak12035(SOILMOISTURESENSOR_GET_VERSION, &v, 1);
    if (!read_rak12035(SOILMOISTURESENSOR_GET_VERSION, &v, 1)) {
    MESH_DEBUG_PRINTLN("Function 4: get_sensor_version() FAIL: Bad data returned = %02X", v);
        return v;
    }
    MESH_DEBUG_PRINTLN("Function 4: get_sensor_version() SUCCESS: Version = %02X", v);
    return v;
}


float RAK12035_SoilMoisture::get_sensor_temperature()               //Command 05 - (r) 2 bytes
{
    uint8_t buf[2] = {0};
    if (!read_rak12035(SOILMOISTURESENSOR_GET_TEMPERATURE, buf, 2)) {
        MESH_DEBUG_PRINTLN("Function 5: get_temperature() FAIL: Bad data returned = %02X %02X", buf[0], buf[1]);
        return (buf[0] << 8) | buf[1];   // raw data returned for debugging 0XFFFF is error
    }
    // Sensor returns a 16-bit signed integer (°C * 10)
    int16_t raw = (buf[0] << 8) | buf[1];
    float tempC = raw / 10.0f;
    MESH_DEBUG_PRINTLN("Function 5: get_temperature() SUCCESS: Raw=%04X  Temp=%.1f C", raw, tempC);
    return tempC;
}


bool RAK12035_SoilMoisture::sensor_sleep()                          //Command 06 - (w) 1 byte
{
    uint8_t tmp = 0;
    if (!write_rak12035(SOILMOISTURESENSOR_SET_SLEEP, &tmp, 1)) {
        MESH_DEBUG_PRINTLN("Function 6: sensor_sleep() FAIL: Could not send sleep command");
        return false;
    }
    MESH_DEBUG_PRINTLN("Function 6: sensor_sleep() SUCCESS: Sensor acknowledged sleep command");

    return true;
}


bool RAK12035_SoilMoisture::set_humidity_full(uint16_t full)           //Command 07 - (w) 2 bytes
{
    uint8_t buf[2];
    buf[0] = (full >> 8) & 0xFF;   // High byte
    buf[1] = full & 0xFF;          // Low byte

    if (!write_rak12035(SOILMOISTURESENSOR_SET_WET_CAL, buf, 2)) {
        MESH_DEBUG_PRINTLN("Function 7: set_humidity_full() FAIL: Could not set wet calibration value"
        );
        return false;
    }
    MESH_DEBUG_PRINTLN("Function 7: set_humidity_full() SUCCESS: New Full = %04X", full);
    return true;
}


bool RAK12035_SoilMoisture::set_humidity_zero(uint16_t zero)          //Command 08 - (w) 2 bytes
{
    uint8_t buf[2];
    buf[0] = (zero >> 8) & 0xFF;   // High byte
    buf[1] = zero & 0xFF;          // Low byte

    if (!write_rak12035(SOILMOISTURESENSOR_SET_DRY_CAL, buf, 2)) {
        MESH_DEBUG_PRINTLN("Function 8: set_humidity_zero() FAIL: Could not set dry calibration value");
        return false;
    }
    MESH_DEBUG_PRINTLN("Function 8: set_humidity_zero() SUCCESS: New Zero = %04X", zero);
    return true;
}


uint8_t RAK12035_SoilMoisture::get_sensor_moisture()                    //Command 09 - (r) 1 byte
{
// Load calibration values from sensor 
    _wet_cal = get_humidity_full();
    _dry_cal = get_humidity_zero();

    MESH_DEBUG_PRINTLN("Function 9: get_moisture() - Read from sensor or calculate from capacitance");

    // Read sensor version
    uint8_t v = get_sensor_version();

    // If version > 2, read moisture directly from the sensor
    if (v > 2) {
        MESH_DEBUG_PRINTLN("Version > 02 - Reading moisture directly from sensor");
        uint8_t moisture = get_sensor_humid();
        MESH_DEBUG_PRINTLN("get_moisture() Direct Read = %d%%", moisture);
        return moisture;
    }
    // Otherwise calculate moisture from capacitance
    MESH_DEBUG_PRINTLN("Calculating moisture from capacitance");

    uint16_t cap = get_sensor_capacitance();

    // Clamp capacitance between calibration points
    if (_dry_cal < _wet_cal) {
        if (cap <= _dry_cal) cap = _dry_cal;
        if (cap >= _wet_cal) cap = _wet_cal;

        float pct = (_wet_cal - cap) * 100.0f / (_wet_cal - _dry_cal);
        if (pct > 100.0f) pct = 100.0f;

        MESH_DEBUG_PRINTLN("get_moisture Case 1() Calculated = %d%%", (uint8_t)pct);
        return (uint8_t)pct;
    } else {
        if (cap >= _dry_cal) cap = _dry_cal;
        if (cap <= _wet_cal) cap = _wet_cal;

        float pct = (_dry_cal - cap) * 100.0f / (_dry_cal - _wet_cal);
        if (pct > 100.0f) pct = 100.0f;

        MESH_DEBUG_PRINTLN("get_moisture Case 2() Calculated = %d%%", (uint8_t)pct);
        return (uint8_t)pct;
    }
}


uint8_t RAK12035_SoilMoisture::get_sensor_humid()                   //Command 09 - (r) 1 byte
{
    uint8_t moisture = 0;

    if (!read_rak12035(SOILMOISTURESENSOR_GET_MOISTURE, &moisture, 1)) {
        MESH_DEBUG_PRINTLN("Function 9: get_sensor_humid() FAIL: Bad data returned = %02X", moisture);
        return moisture; // raw fallback
    }
    MESH_DEBUG_PRINTLN("Function 9: get_sensor_humid() SUCCESS: Moisture = %d%%",moisture);
    return moisture;
}


uint16_t RAK12035_SoilMoisture::get_humidity_full()                 //Command 0A - (r) 2 bytes
{
    uint8_t buf[2] = {0};

    if (!read_rak12035(SOILMOISTURESENSOR_GET_WET_CAL, buf, 2)) {
        MESH_DEBUG_PRINTLN("Function A: get_humidity_full() FAIL: Bad data returned = %02X%02X", buf[0], buf[1]);
        return 0xFFFF;   // error indicator
    }

    uint16_t full = (buf[0] << 8) | buf[1];

    MESH_DEBUG_PRINTLN("Function A: get_humidity_full() SUCCESS: Full = %04X = %d", full, full);
    return full;
}


uint16_t RAK12035_SoilMoisture::get_humidity_zero()                 //Command 0B - 2 bytes
{
    uint8_t buf[2] = {0};

    if (!read_rak12035(SOILMOISTURESENSOR_GET_DRY_CAL, buf, 2)) {
        MESH_DEBUG_PRINTLN("Function B: get_humidity_zero() FAIL: Bad data returned = %02X%02X", buf[0], buf[1]);
        return 0xFFFF;   // error indicator
    }

    uint16_t zero = (buf[0] << 8) | buf[1];

    MESH_DEBUG_PRINTLN("Function B: get_humidity_zero() SUCCESS: Zero = %04X = %d", zero, zero);
    return zero;
}


bool RAK12035_SoilMoisture::getEvent(uint8_t *humidity, uint16_t *temp)
{
    // Read moisture (0-100%)
    uint8_t moist = get_sensor_moisture();
    if (moist == 0xFF)      //error indicator
        return false;
    MESH_DEBUG_PRINTLN("getEvent() - Humidity = %d", moist);  
    *humidity = moist;

    //Read temperature (degrees C)
    uint16_t t = get_sensor_temperature();
    if (t == 0XFFFF) // error indicator
    return false;
    
    *temp = t; 
    MESH_DEBUG_PRINTLN("getEvent() - Temperature = %d", t);   
    return true;
}

bool RAK12035_SoilMoisture::sensor_on()
{
    uint8_t data;
	uint8_t v = 0;
    uint32_t timeout = millis();
	while ((!query_sensor()))
	{
		if ((millis() - timeout) > 50){
            MESH_DEBUG_PRINTLN("reset() - Timeout, no response from I2C commands");
            return false;
        }
        else {
			delay(10);
        }
    }
}

bool RAK12035_SoilMoisture::reset()
{
    MESH_DEBUG_PRINTLN("reset() - Begin poling in 100mS intervals for a non-zero version");
    uint32_t start_time = millis();
    MESH_DEBUG_PRINTLN("reset() - Timeout, Start Time: %d milliseconds", start_time);

    const uint32_t timeout_ms = 500;    // Wait for 0.5 seconds
    uint32_t start = millis();
    
    while (true) {
        if (query_sensor()) {
            MESH_DEBUG_PRINTLN("reset() - First Pass, Sensor responded with valid version");
            uint32_t stop_time = millis();
            MESH_DEBUG_PRINTLN("reset() - Timeout, Stop Time: %d mS", stop_time);    
            MESH_DEBUG_PRINTLN("reset() - Timeout, Duration: %d mS", (stop_time - start_time));

             return true;
        }
            if (millis() - start > timeout_ms) {
                MESH_DEBUG_PRINTLN("reset() - Timeout waiting for valid sensor version");
                uint32_t stop_time = millis();
                MESH_DEBUG_PRINTLN("reset() - Timeout, Stop Time: %d mS", stop_time);    
                MESH_DEBUG_PRINTLN("reset() - Timeout, Duration: %d mS", (stop_time - start_time));
                return false;
         }
            delay(100);
    }
}

 bool RAK12035_SoilMoisture::query_sensor()
{
    uint8_t v = 0;
    v = get_sensor_version();

   // Treat 0x00 and 0xFF as invalid / bootloader / garbage
    if (v == 0x00 || v == 0xFF) {
        MESH_DEBUG_PRINTLN("query_sensor() FAIL: Version value invalid: %02X", v);
        return false;
    }
        MESH_DEBUG_PRINTLN("query_sensor() SUCCESS: Sensor Present, Version = %02X", v);
        return true;
}


bool RAK12035_SoilMoisture::read_rak12035(uint8_t cmd, uint8_t *data, uint8_t length)
{
    _i2c->beginTransmission(_addr);
    _i2c->write(cmd);                     // <-- COMMAND, not register index
    if (_i2c->endTransmission() != 0)
        return false;

    delay(20);

    int received = _i2c->requestFrom(_addr, length);
    if (received != length)
        return false;

    for (int i = 0; i < length; i++)
        data[i] = _i2c->read();

    return true;
}

bool RAK12035_SoilMoisture::write_rak12035(uint8_t cmd, uint8_t *data, uint8_t length)
{
    _i2c->beginTransmission(_addr);
    _i2c->write(cmd);          // <-- COMMAND, not register index

    for (uint8_t i = 0; i < length; i++)
        _i2c->write(data[i]);

    if (_i2c->endTransmission() != 0)
        return false;

    delay(20);
    return true;
}
