#pragma once

#include "../BaseSerialInterface.h"
#include <bluefruit.h>
#include <FreeRTOS.h>
#include <task.h>

#ifndef BLE_TX_POWER
#define BLE_TX_POWER 4
#endif

/// Exchange companion frames through the Bluefruit UART service for one active BLE session.
class SerialBLEInterface : public BaseSerialInterface {
  static constexpr uint8_t SEND_QUEUE_SIZE = 12;
  static constexpr uint8_t RECV_QUEUE_SIZE = 48;  // Clients can request all 40 channels in one burst.

  BLEDfu bledfu;
  BLEUart bleuart;

  /// Track the connection handle and generation shared by BLE callbacks and the main loop.
  struct Session {
    uint32_t generation = 0;
    uint16_t handle = BLE_CONN_HANDLE_INVALID;
    bool enabled = false;
    bool secured = false;
    bool disconnecting = false;

    /// Require both an enabled interface and the session security flag.
    bool connected() const { return enabled && secured; }
  };
  Session session;

  /// Keep a queued companion frame and its byte count together.
  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
  };

  // The BLE task and Arduino loop protect the receive queue and session together.
  Frame recv_queue[RECV_QUEUE_SIZE];
  uint8_t recv_queue_head = 0;
  uint8_t recv_queue_len = 0;

  // Only the Arduino loop accesses the send queue and its retry state.
  Frame send_queue[SEND_QUEUE_SIZE];
  uint8_t send_queue_head = 0;
  uint8_t send_queue_len = 0;
  int8_t roomFramesPending = -1;
  uint32_t send_generation = 0;
  unsigned long _last_health_check = 0;
  unsigned long _last_retry_attempt = 0;
  uint8_t sendRetries = 0;

  /// Copy the current session inside a critical section.
  Session getSession() const;
  /// Discard queued input while holding the session lock.
  void resetReceiveQueue();
  /// Clear pending output and retry timing for the supplied session generation.
  void resetSendQueue(uint32_t generation);
  /// Retry a whole frame after zero progress or disconnect the failed session.
  void sendQueuedFrame(const Session& current);
  /// Check whether the SoftDevice reports an address for advertising handle zero.
  bool isAdvertising() const;
  /// Update the current session from ordered GAP events in the BLE task.
  void handleBLEEvent(const ble_evt_t& evt);
  /// Mark a matching session secured and request preferred connection timing once.
  void handleSecured(uint16_t connection_handle);
  /// Invalidate and disconnect the current session on pairing failure.
  void handlePairingComplete(uint16_t connection_handle, uint8_t auth_status);
  /// Accept the stack passkey callback without prompting for local confirmation.
  static bool onPairingPasskey(uint16_t connection_handle, uint8_t const passkey[6], bool match_request);
  /// Forward a SoftDevice event to the active UART interface.
  static void onBLEEvent(ble_evt_t* evt);
  /// Queue a complete GATT write only for the current connected session.
  static void onBleUartRX(uint16_t conn_handle);

public:
  /// Configure Bluefruit UART and DFU with the supplied PIN. The MAC placeholder may expand in place.
  void begin(const char* prefix, char* name, uint32_t pin_code);

  /// Enable the interface and restart advertising on disconnect.
  void enable() override;
  /// Stop advertising, invalidate queued frames and disconnect the active client.
  void disable() override;
  /// Report whether the interface is enabled, independently of a client connection.
  bool isEnabled() const override { return getSession().enabled; }
  /// Report the connected state of a consistent session snapshot.
  bool isConnected() const override;
  /// Return the generation used to invalidate frames after a connection change.
  uint32_t connectionGeneration() const override { return getSession().generation; }
  /// Signal backpressure when the current send queue is at least two-thirds full.
  bool isWriteBusy() const override;
  /// Queue a frame for the last polled connection and return its length, or zero if rejected.
  size_t writeFrame(const uint8_t src[], size_t len) override;
  /// Track a queued room reply until the complete frame reaches Bluefruit.
  RoomFrameWrite writeRoomFrame(const uint8_t src[], size_t len) override;
  /// Report completion only for the currently connected generation.
  bool roomFrameWritten() const override;
  /// Poll output and input and maintain advertising when idle. Returns bytes received or zero.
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
