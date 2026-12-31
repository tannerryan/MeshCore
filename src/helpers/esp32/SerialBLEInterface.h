#pragma once

#include "../BaseSerialInterface.h"
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <atomic>

/// Exchange companion frames over an authenticated ESP32 BLE UART service.
class SerialBLEInterface : public BaseSerialInterface, BLESecurityCallbacks, BLEServerCallbacks, BLECharacteristicCallbacks {
  BLEServer *pServer;
  BLEService *pService;
  BLECharacteristic * pTxCharacteristic;
  std::atomic<bool> deviceConnected{false};
  std::atomic<bool> ownerSubscribed{false};
  std::atomic<bool> _isEnabled{false};
  std::atomic<uint16_t> owner{BLE_HS_CONN_HANDLE_NONE};
  uint32_t _pin_code;
  unsigned long _last_write;
  uint8_t sendRetries = 0;
  std::atomic<unsigned long> adv_restart_time{0};
  std::atomic<uint32_t> generation{0};

  /// Tag one pending frame with the connection generation that produced it.
  struct Frame {
    uint32_t generation;
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
  };
  portMUX_TYPE replyMux = portMUX_INITIALIZER_UNLOCKED;
  Frame lastReply{};

  #define FRAME_QUEUE_SIZE  4
  StaticQueue_t recv_queue_state;
  uint8_t recv_queue_storage[FRAME_QUEUE_SIZE * sizeof(Frame)];
  QueueHandle_t recv_queue;
  int send_queue_len;
  uint32_t polledGeneration = 0;
  // Positive while queued, zero on handoff and minus one when idle.
  int8_t roomFrameDistance = -1;
  Frame send_queue[FRAME_QUEUE_SIZE];

  /// Queue data tagged with the generation that owns it.
  size_t enqueueFrame(const uint8_t src[], size_t len, uint32_t writeGeneration);

  /// Clear both frame queues and the readable GATT transmit value.
  void clearBuffers();

protected:
  /// Return the configured pairing passkey to the BLE stack.
  uint32_t onPassKeyRequest() override;
  /// Acknowledge passkey notification through debug logging without printing the passkey.
  void onPassKeyNotify(uint32_t pass_key) override;
  /// Confirm the stack PIN prompt without requesting local input.
  bool onConfirmPIN(uint32_t pass_key) override;
  /// Accept a request to start BLE security negotiation.
  bool onSecurityRequest() override;
  /// Require an enabled interface and an encrypted, authenticated connection or disconnect.
  void onAuthenticationComplete(ble_gap_conn_desc* desc, int status) override;

  /// Remember the connection handle while authentication is pending.
  void onConnect(BLEServer* pServer, ble_gap_conn_desc *desc) override;
  /// Report the negotiated MTU through BLE debug logging.
  void onMtuChanged(BLEServer* pServer, ble_gap_conn_desc* desc, uint16_t mtu) override;
  /// Invalidate the frame generation and schedule advertising if still enabled.
  void onDisconnect(BLEServer* pServer, ble_gap_conn_desc* desc) override;

  /// Never expose the readable reply value to a second connection.
  void onRead(BLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc) override;
  /// Track notification subscription for the owning connection only.
  void onSubscribe(BLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc, uint16_t value) override;

  /// Copy an incoming characteristic write to the receive queue if connected and space permits.
  void onWrite(BLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc) override;

public:
  /// Create the static receive queue with the service initially disabled.
  SerialBLEInterface() {
    pServer = NULL;
    pService = NULL;
    deviceConnected = false;
    adv_restart_time = 0;
    _isEnabled = false;
    _last_write = 0;
    recv_queue = xQueueCreateStatic(
      FRAME_QUEUE_SIZE, sizeof(Frame), recv_queue_storage, &recv_queue_state
    );
    send_queue_len = 0;
  }

  /// Configure the BLE name and pairing PIN. The MAC placeholder expands in place.
  void begin(const char* prefix, char* name, uint32_t pin_code);

  /// Clear old data and begin advertising the UART service.
  void enable() override;
  /// Stop advertising, disconnect the client and invalidate its frame generation.
  void disable() override;
  /// Report whether the BLE interface is enabled.
  bool isEnabled() const override { return _isEnabled; }

  /// Report whether the BLE connection passed authentication.
  bool isConnected() const override;
  /// Return the generation used to discard frames from earlier connections.
  uint32_t connectionGeneration() const override { return generation.load(); }

  /// Report busy until the minimum notification interval has elapsed.
  bool isWriteBusy() const override;
  /// Queue one frame for this connection, returning its length or zero on rejection.
  size_t writeFrame(const uint8_t src[], size_t len) override;
  /// Queue a room reply, tracking output when notifications are enabled.
  RoomFrameWrite writeRoomFrame(const uint8_t src[], size_t len) override;
  /// Report a whole notification completed in the polled generation.
  bool roomFrameWritten() const override;
  /// Service notifications and advertising and return one current input frame length or zero.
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
