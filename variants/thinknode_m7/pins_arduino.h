#ifndef Pins_Arduino_h
#define Pins_Arduino_h

#include <stdint.h>

#define USB_VID 0x303a
#define USB_PID 0x1001  // Product ID for native USB, separate from the USB-to-UART bridge.

static const uint8_t SDA = 17;
static const uint8_t SCL = 18;

// LR1110 pins. The board firmware puts this bus on Arduino HSPI (SPI3).
static const uint8_t SS = 12;
static const uint8_t MOSI = 10;
static const uint8_t MISO = 9;
static const uint8_t SCK = 11;

#endif /* Pins_Arduino_h */
