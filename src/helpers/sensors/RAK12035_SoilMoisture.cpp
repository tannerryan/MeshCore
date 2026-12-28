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
    _addr = addr;
    if (!_i2c || !query_sensor()) return false;
#if ENABLE_RAK12035_CALIBRATION
    // Track the dry maximum and wet minimum on the calibration channel.
    if (!set_humidity_full(2000) || !set_humidity_zero(50)) return false;
#endif
    return true;
}

uint16_t RAK12035_SoilMoisture::get_sensor_capacitance()            //Command 01 - (r) 2 byte
{
    uint8_t buf[2] = {0};
    if (!read_rak12035(SOILMOISTURESENSOR_GET_CAPACITANCE, buf, 2)) {
        MESH_DEBUG_PRINTLN("Function 1: get_capacitance() FAIL: Bad data returned = %02X %02X", buf[0], buf[1]);
        return UINT16_MAX;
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

    return read_rak12035(SOILMOISTURESENSOR_GET_VERSION, &v, 1) ? v : 0;
}

bool RAK12035_SoilMoisture::get_sensor_temperature(float& celsius)
{
    uint8_t buf[2];
    if (!read_rak12035(SOILMOISTURESENSOR_GET_TEMPERATURE, buf, 2)) return false;
    const int16_t raw = (buf[0] << 8) | buf[1];
    celsius = raw / 10.0f;
    return true;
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
    if (_version > 2) {
        uint8_t moisture;
        if (!read_rak12035(SOILMOISTURESENSOR_GET_MOISTURE, &moisture, 1) || moisture > 100)
            return UINT8_MAX;
        return moisture;
    }

    const int32_t dry = get_humidity_zero();
    const int32_t wet = get_humidity_full();
    if (dry == UINT16_MAX || wet == UINT16_MAX || dry == wet) return UINT8_MAX;
    const int32_t cap = get_sensor_capacitance();
    if (cap == UINT16_MAX) return UINT8_MAX;
    const int32_t percent = (cap - dry) * 100 / (wet - dry);
    return constrain(percent, 0, 100);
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
    _version = get_sensor_version();
    return _version != 0 && _version != UINT8_MAX;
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

    for (int i = 0; i < length; i++) {
        const int value = _i2c->read();
        if (value < 0) return false;
        data[i] = value;
    }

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
