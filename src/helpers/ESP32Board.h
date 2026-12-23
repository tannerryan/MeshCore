#pragma once

#include <MeshCore.h>
#include <Arduino.h>

#ifndef USER_BTN_PRESSED
#define USER_BTN_PRESSED LOW
#endif

#if defined(ESP_PLATFORM)

#include <rom/rtc.h>
#include <sys/time.h>
#include <Wire.h>
#include "soc/rtc.h"
#include "esp_system.h"
#include <driver/rtc_io.h>
#include <helpers/KeyValueStore.h>

/// Provide ESP32 board initialization, sleep, reset diagnostics and optional battery sensing.
class ESP32Board : public mesh::MainBoard {
protected:
  uint8_t startup_reason;
  bool inhibit_sleep = false;
  static inline portMUX_TYPE sleepMux = portMUX_INITIALIZER_UNLOCKED;

public:
  /// Initialize the configured CPU, battery input, transmit LED and I2C bus.
  void begin() {
    startup_reason = BD_STARTUP_NORMAL;    

  #ifdef ESP32_CPU_FREQ
    setCpuFrequencyMhz(ESP32_CPU_FREQ);
  #endif

  #ifdef PIN_VBAT_READ
    pinMode(PIN_VBAT_READ, INPUT);
    adcAttachPin(PIN_VBAT_READ);
  #endif

  #ifdef P_LORA_TX_LED
    pinMode(P_LORA_TX_LED, OUTPUT);
    digitalWrite(P_LORA_TX_LED, HIGH);
  #endif

  #if defined(PIN_BOARD_SDA) && defined(PIN_BOARD_SCL)
   #if PIN_BOARD_SDA >= 0 && PIN_BOARD_SCL >= 0
    Wire.begin(PIN_BOARD_SDA, PIN_BOARD_SCL);
   #endif
  #else
    Wire.begin();
  #endif    
  }

  /// Accept the common preferences hook without retaining a board-specific reference.
  void attachDynamicPrefs(KeyValueStore* prefs) { }

  /// Return the mean of four MCU temperature readings in degrees Celsius.
  float getMCUTemperature() override {
    float raw = 0;

    for (int i = 0; i < 4; i++) {
      raw += temperatureRead();
    }

    return raw / 4.0f;
  }

  /// Stop peripherals and enter deep sleep without a wake timer.
  virtual void powerOff() override;
  /// Disable existing wake sources and enter deep sleep with an optional timeout in seconds.
  void enterDeepSleep(uint32_t secs);

#ifdef P_LORA_DIO_1
  /// Return the radio interrupt GPIO used to wake from light sleep.
  uint32_t getIRQGpio() override {
    return P_LORA_DIO_1;
  }
#endif

  /// Attempt light sleep until a radio interrupt or optional timeout in seconds.
  void sleep(uint32_t secs) override {
    if (inhibit_sleep) {
      delay(1);
      return;
    }

    gpio_num_t wakeupPin = (gpio_num_t)getIRQGpio();    
    if (wakeupPin == GPIO_NUM_NC) {  // no radio IRQ pin to wake on
      delay(1);
      return;
    }

    if (secs > 0) {
      esp_sleep_enable_timer_wakeup(secs * 1000000ULL); // Wake up periodically to do scheduled jobs
    }

    portENTER_CRITICAL(&sleepMux);

    // Skip sleep if there is a LoRa packet
    if (gpio_get_level(wakeupPin) == HIGH) {
      portEXIT_CRITICAL(&sleepMux);
      delay(1);
      return;
    }

    esp_sleep_enable_gpio_wakeup();
    gpio_wakeup_enable((gpio_num_t)wakeupPin, GPIO_INTR_HIGH_LEVEL); // Wake up when receiving a LoRa packet

    esp_light_sleep_start();

    // Avoid ISR flood during wakeup due to HIGH LEVEL interrupt
    gpio_wakeup_disable(wakeupPin);
    gpio_set_intr_type(wakeupPin, GPIO_INTR_POSEDGE);

    portEXIT_CRITICAL(&sleepMux);
  }

  /// Return the board startup classification used by the radio driver.
  uint8_t getStartupReason() const override { return startup_reason; }

#if defined(P_LORA_TX_LED)
  /// Turn on the active-low transmit indicator.
  void onBeforeTransmit() override {
    digitalWrite(P_LORA_TX_LED, LOW);
  }
  /// Turn off the transmit indicator after a send attempt.
  void onAfterTransmit() override {
    digitalWrite(P_LORA_TX_LED, HIGH);
  }
#endif

  /// Return battery millivolts assuming a two-to-one divider, or zero without a sense pin.
  uint16_t getBattMilliVolts() override {
    #ifdef PIN_VBAT_READ
    analogReadResolution(12);

    uint32_t raw = 0;
    for (int i = 0; i < 4; i++) {
      raw += analogReadMilliVolts(PIN_VBAT_READ);
    }
    raw = raw / 4;

    return (2 * raw);
  #else
    return 0;  // not supported
  #endif
  }

  /// Return the fallback model label for a generic ESP32 board.
  const char* getManufacturerName() const override {
    return "Generic ESP32";
  }

  /// Restart the ESP32 through the platform reset API.
  void reboot() override {
    esp_restart();
  }


  /// Prevent light sleep while another service needs the CPU awake.
  void setInhibitSleep(bool inhibit) {
    inhibit_sleep = inhibit;
  }

  /// Return the ESP-IDF reset reason code.
  uint32_t getResetReason() const override {
    return esp_reset_reason();
  }

  /// Describe a reset code, using a shared buffer for unrecognized values.
  const char* getResetReasonString(uint32_t reason) {
    switch (reason) {
      case ESP_RST_UNKNOWN:
        return "Unknown or first boot";
      case ESP_RST_POWERON:
        return "Power-on reset";
      case ESP_RST_EXT:
        return "External reset";
      case ESP_RST_SW:
        return "Software reset";
      case ESP_RST_PANIC:
        return "Panic / exception reset";
      case ESP_RST_INT_WDT:
        return "Interrupt watchdog reset";
      case ESP_RST_TASK_WDT:
        return "Task watchdog reset";
      case ESP_RST_WDT:
        return "Other watchdog reset";
      case ESP_RST_DEEPSLEEP:
        return "Wake from deep sleep";
      case ESP_RST_BROWNOUT:
        return "Brownout (low voltage)";
      case ESP_RST_SDIO:
        return "SDIO reset";
      default:
        static char buf[40];
        snprintf(buf, sizeof(buf), "Unknown reset reason (%d)", reason);
        return buf;
    }
  }
};

// The time ESP32RTCClock restores after a reset, in RTC memory that a reset does
// not clear. Defined once, in ESP32Board.cpp: the inline members below run in
// every translation unit that uses them and must all see the same backup.
extern uint32_t _rtc_backup_time;
extern uint32_t _rtc_backup_magic;
#define RTC_BACKUP_MAGIC  0xAA55CC33
#define RTC_TIME_MIN      1772323200  // 1 Mar 2026

/// Keep ESP32 system time and checkpoint valid seconds in retained RTC memory.
class ESP32RTCClock : public mesh::RTCClock {
public:
  /// Defer clock recovery until begin() can inspect the reset cause.
  ESP32RTCClock() { }
  /// Keep deep-sleep time or initialize the clock from a valid backup or minimum timestamp.
  void begin() {
    esp_reset_reason_t reason = esp_reset_reason();
    if (reason == ESP_RST_DEEPSLEEP) {
      return;  // ESP-IDF preserves system time across deep sleep
    }
    struct timeval tv;
    if (_rtc_backup_magic == RTC_BACKUP_MAGIC && _rtc_backup_time > RTC_TIME_MIN) {
      tv.tv_sec = _rtc_backup_time;
    } else {
      tv.tv_sec = RTC_TIME_MIN;
    }
    tv.tv_usec = 0;
    settimeofday(&tv, NULL);
  }
  /// Return system time in Unix seconds.
  uint32_t getCurrentTime() override {
    time_t _now;
    time(&_now);
    return _now;
  }
  /// Set system time in Unix seconds and update the RTC backup.
  void setCurrentTime(uint32_t time) override {
    struct timeval tv;
    tv.tv_sec = time;
    tv.tv_usec = 0;
    settimeofday(&tv, NULL);
    _rtc_backup_time = time;
    _rtc_backup_magic = RTC_BACKUP_MAGIC;
  }
  /// Checkpoint a changed system timestamp when it exceeds the minimum valid time.
  void tick() override {
    time_t now;
    time(&now);
    if (now > RTC_TIME_MIN && (uint32_t)now != _rtc_backup_time) {
      _rtc_backup_time = (uint32_t)now;
      _rtc_backup_magic = RTC_BACKUP_MAGIC;
    }
  }
};

#endif
