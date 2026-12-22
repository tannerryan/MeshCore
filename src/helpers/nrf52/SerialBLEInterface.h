#pragma once

#include "../BaseSerialInterface.h"
#include <bluefruit.h>
#include <FreeRTOS.h>
#include <task.h>

#ifndef BLE_TX_POWER
#define BLE_TX_POWER 4
#endif

class SerialBLEInterface : public BaseSerialInterface {
  static constexpr uint8_t QUEUE_SIZE = 12;

  BLEDfu bledfu;
  BLEUart bleuart;

  struct Session {
    uint32_t generation = 0;
    uint16_t handle = BLE_CONN_HANDLE_INVALID;
    bool enabled = false;
    bool secured = false;

    bool connected() const { return enabled && secured; }
  };
  Session session;

  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
  };

  // The BLE task and Arduino loop protect the receive queue and session together.
  Frame recv_queue[QUEUE_SIZE];
  uint8_t recv_queue_head = 0;
  uint8_t recv_queue_len = 0;

  // Only the Arduino loop accesses the send queue and its retry state.
  Frame send_queue[QUEUE_SIZE];
  uint8_t send_queue_head = 0;
  uint8_t send_queue_len = 0;
  uint32_t send_generation = 0;
  unsigned long _last_health_check = 0;
  unsigned long _last_retry_attempt = 0;

  Session getSession() const;
  void resetReceiveQueue();
  void resetSendQueue(uint32_t generation);
  void sendQueuedFrame(const Session& current);
  bool isAdvertising() const;
  void handleBLEEvent(const ble_evt_t& evt);
  void handleSecured(uint16_t connection_handle);
  void handlePairingComplete(uint16_t connection_handle, uint8_t auth_status);
  static bool onPairingPasskey(uint16_t connection_handle, uint8_t const passkey[6], bool match_request);
  static void onBLEEvent(ble_evt_t* evt);
  static void onBleUartRX(uint16_t conn_handle);

public:
  /**
   * init the BLE interface.
   * @param prefix   a prefix for the device name
   * @param name  IN/OUT - a name for the device (combined with prefix). If "@@MAC", is modified and returned
   * @param pin_code   the BLE security pin
   */
  void begin(const char* prefix, char* name, uint32_t pin_code);

  void enable() override;
  void disable() override;
  bool isEnabled() const override { return getSession().enabled; }
  bool isConnected() const override;
  uint32_t connectionGeneration() const override { return getSession().generation; }
  bool isWriteBusy() const override;
  size_t writeFrame(const uint8_t src[], size_t len) override;
  size_t checkRecvFrame(uint8_t dest[]) override;
};

#if BLE_DEBUG_LOGGING && ARDUINO
  #include <Arduino.h>
  #define BLE_DEBUG_PRINT(F, ...) Serial.printf("BLE: " F, ##__VA_ARGS__)
  #define BLE_DEBUG_PRINTLN(F, ...) Serial.printf("BLE: " F "\n", ##__VA_ARGS__)
#else
  #define BLE_DEBUG_PRINT(...) {}
  #define BLE_DEBUG_PRINTLN(...) {}
#endif
