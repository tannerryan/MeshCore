#include "SerialBLEInterface.h"
#include <helpers/UTF8Helpers.h>
#include "esp_mac.h"

#define SERVICE_UUID           "6E400001-B5A3-F393-E0A9-E50E24DCCA9E" // UART service UUID
#define CHARACTERISTIC_UUID_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_TX "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

#define ADVERT_RESTART_DELAY  1000   // millis

void SerialBLEInterface::begin(const char* prefix, char* name, uint32_t pin_code) {
  _pin_code = pin_code;

  if (strcmp(name, "@@MAC") == 0) {
    uint8_t addr[8];
    memset(addr, 0, sizeof(addr));
    esp_efuse_mac_get_default(addr);
    sprintf(name, "%02X%02X%02X%02X%02X%02X",    // modify (IN-OUT param)
          addr[5], addr[4], addr[3], addr[2], addr[1], addr[0]);
  }
  char dev_name[32];
  snprintf(dev_name, sizeof(dev_name), "%s%s", prefix, name);
  dev_name[mesh::validUtf8PrefixLength(dev_name, sizeof(dev_name) - 1)] = '\0';

  BLEDevice::init(dev_name);
  BLEDevice::setSecurityCallbacks(this);
  BLEDevice::setMTU(MAX_FRAME_SIZE + 3);

  BLESecurity  sec;
  sec.setCapability(ESP_IO_CAP_OUT);
  sec.setPassKey(true, pin_code);
  sec.setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);

  pServer = BLEDevice::createServer();
  pServer->setCallbacks(this);

  pService = pServer->createService(SERVICE_UUID);

  pTxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID_TX,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY |
      BLECharacteristic::PROPERTY_READ_ENC | BLECharacteristic::PROPERTY_READ_AUTHEN);
  pTxCharacteristic->setCallbacks(this);

  BLECharacteristic * pRxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID_RX,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_ENC | BLECharacteristic::PROPERTY_WRITE_AUTHEN);
  pRxCharacteristic->setCallbacks(this);

  pService->start();
  auto* advertising = pServer->getAdvertising();
  advertising->addServiceUUID(SERVICE_UUID);
  // The 31-byte scan response needs two bytes for the name field header.
  if (strlen(dev_name) > 29) {
    dev_name[mesh::validUtf8PrefixLength(dev_name, 29)] = '\0';
    advertising->setName(dev_name);
  }
}


uint32_t SerialBLEInterface::onPassKeyRequest() {
  BLE_DEBUG_PRINTLN("onPassKeyRequest()");
  return _pin_code;
}

void SerialBLEInterface::onPassKeyNotify(uint32_t pass_key) {
  BLE_DEBUG_PRINTLN("onPassKeyNotify()");
}

bool SerialBLEInterface::onConfirmPIN(uint32_t pass_key) {
  BLE_DEBUG_PRINTLN("onConfirmPIN()");
  return true;
}

bool SerialBLEInterface::onSecurityRequest() {
  BLE_DEBUG_PRINTLN("onSecurityRequest()");
  return true;  // allow
}

void SerialBLEInterface::onAuthenticationComplete(ble_gap_conn_desc* desc, int status) {
  if (owner.load() == desc->conn_handle && status == 0 &&
      desc->sec_state.encrypted && desc->sec_state.authenticated && _isEnabled) {
    BLE_DEBUG_PRINTLN(" - SecurityCallback - Authentication Success");
    deviceConnected = true;
  } else {
    BLE_DEBUG_PRINTLN(" - SecurityCallback - Authentication Failure*");
    if (owner.load() == desc->conn_handle) deviceConnected = false;
    pServer->disconnect(desc->conn_handle);
  }
}


void SerialBLEInterface::onConnect(BLEServer* pServer, ble_gap_conn_desc *desc) {
  BLE_DEBUG_PRINTLN("onConnect(), conn_id=%d, mtu=%d", desc->conn_handle, pServer->getPeerMTU(desc->conn_handle));
  uint16_t empty = BLE_HS_CONN_HANDLE_NONE;
  if (!_isEnabled || !owner.compare_exchange_strong(empty, desc->conn_handle)) {
    pTxCharacteristic->setValue("");
    pServer->disconnect(desc->conn_handle);
    return;
  }
  ++generation;
  ownerSubscribed = false;
  portENTER_CRITICAL(&replyMux);
  lastReply.len = 0;
  portEXIT_CRITICAL(&replyMux);
  pTxCharacteristic->setValue("");
  xQueueReset(recv_queue);
  adv_restart_time = 0;
  pServer->getAdvertising()->stop();
}

void SerialBLEInterface::onMtuChanged(BLEServer* pServer, ble_gap_conn_desc* desc, uint16_t mtu) {
  BLE_DEBUG_PRINTLN("onMtuChanged(), mtu=%d", mtu);
}

void SerialBLEInterface::onDisconnect(BLEServer* pServer, ble_gap_conn_desc* desc) {
  BLE_DEBUG_PRINTLN("onDisconnect(), conn_id=%d", desc->conn_handle);
  uint16_t current = desc->conn_handle;
  if (!owner.compare_exchange_strong(current, BLE_HS_CONN_HANDLE_NONE)) return;
  deviceConnected = false;
  ownerSubscribed = false;
  ++generation;
  portENTER_CRITICAL(&replyMux);
  lastReply.len = 0;
  portEXIT_CRITICAL(&replyMux);
  pTxCharacteristic->setValue("");
  if (_isEnabled) {
    const uint32_t deadline = millis() + ADVERT_RESTART_DELAY;
    adv_restart_time = deadline ? deadline : 1;  // Zero disarms advertising.
  }
}

void SerialBLEInterface::onRead(BLECharacteristic* characteristic, ble_gap_conn_desc* desc) {
  if (characteristic != pTxCharacteristic) return;
  if (!deviceConnected || !_isEnabled || owner.load() != desc->conn_handle ||
      pServer->getConnectedCount() != 1) {
    characteristic->setValue("");
    return;
  }
  Frame reply;
  portENTER_CRITICAL(&replyMux);
  reply = lastReply;
  portEXIT_CRITICAL(&replyMux);
  if (reply.len && reply.generation == generation.load()) characteristic->setValue(reply.buf, reply.len);
  else characteristic->setValue("");
}

void SerialBLEInterface::onSubscribe(BLECharacteristic* characteristic, ble_gap_conn_desc* desc, uint16_t value) {
  if (characteristic == pTxCharacteristic && owner.load() == desc->conn_handle) {
    ownerSubscribed = (value & 1U) != 0; // NimBLE notification subscription bit.
  }
}

void SerialBLEInterface::onWrite(BLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc) {
  const uint32_t writeGeneration = generation.load();
  uint8_t* rxValue = pCharacteristic->getData();
  int len = pCharacteristic->getLength();

  if (!deviceConnected || !_isEnabled || owner.load() != desc->conn_handle || len <= 0) return;
  if (len > MAX_FRAME_SIZE) {
    BLE_DEBUG_PRINTLN("ERROR: onWrite(), frame too big, len=%d", len);
  } else {
    Frame frame = {};
    frame.generation = writeGeneration;
    frame.len = len;
    memcpy(frame.buf, rxValue, len);

    if (xQueueSend(recv_queue, &frame, 0) != pdTRUE) {
      BLE_DEBUG_PRINTLN("ERROR: onWrite(), recv_queue is full!");
    }
  }
}


void SerialBLEInterface::clearBuffers() {
  // The readable GATT value outlives the notification queue.
  pTxCharacteristic->setValue("");
  xQueueReset(recv_queue);
  send_queue_len = 0;
  roomFrameDistance = -1;
}

void SerialBLEInterface::enable() { 
  if (_isEnabled) return;

  _isEnabled = true;
  clearBuffers();

  adv_restart_time = 0;
  pServer->getAdvertising()->start();
}

void SerialBLEInterface::disable() {
  _isEnabled = false;

  BLE_DEBUG_PRINTLN("SerialBLEInterface::disable");

  pServer->getAdvertising()->stop();
  const uint16_t current = owner.exchange(BLE_HS_CONN_HANDLE_NONE);
  if (current != BLE_HS_CONN_HANDLE_NONE) pServer->disconnect(current);
  ownerSubscribed = false;
  portENTER_CRITICAL(&replyMux);
  lastReply.len = 0;
  portEXIT_CRITICAL(&replyMux);
  pTxCharacteristic->setValue("");
  deviceConnected = false;
  ++generation;
  adv_restart_time = 0;
}

size_t SerialBLEInterface::writeFrame(const uint8_t src[], size_t len) {
  return enqueueFrame(src, len, generation.load());
}

size_t SerialBLEInterface::enqueueFrame(const uint8_t src[], size_t len, uint32_t writeGeneration) {
  if (len > MAX_FRAME_SIZE) {
    BLE_DEBUG_PRINTLN("writeFrame(), frame too big, len=%d", len);
    return 0;
  }

  if (deviceConnected && _isEnabled && len > 0 && generation.load() == writeGeneration) {
    if (send_queue_len && send_queue[0].generation != writeGeneration) {
      send_queue_len = 0;
      sendRetries = 0;
    }
    if (send_queue_len >= FRAME_QUEUE_SIZE) {
      BLE_DEBUG_PRINTLN("writeFrame(), send_queue is full!");
      return 0;
    }

    send_queue[send_queue_len].generation = writeGeneration;
    send_queue[send_queue_len].len = len;
    memcpy(send_queue[send_queue_len].buf, src, len);
    send_queue_len++;

    return len;
  }
  return 0;
}

RoomFrameWrite SerialBLEInterface::writeRoomFrame(const uint8_t src[], size_t len) {
  if (roomFrameDistance > 0) return RoomFrameWrite::Refused;
  const bool notify = ownerSubscribed.load();
  if (!enqueueFrame(src, len, polledGeneration)) return RoomFrameWrite::Refused;
  // Preserve the legacy poll-only contract. It has no complete-output signal.
  if (!notify) {
    roomFrameDistance = -1;
    return RoomFrameWrite::HandedOff;
  }
  roomFrameDistance = send_queue_len;
  return RoomFrameWrite::Pending;
}

bool SerialBLEInterface::roomFrameWritten() const {
  return roomFrameDistance == 0 && _isEnabled && deviceConnected &&
         owner.load() != BLE_HS_CONN_HANDLE_NONE && generation.load() == polledGeneration;
}

#define  BLE_WRITE_MIN_INTERVAL   60

bool SerialBLEInterface::isWriteBusy() const {
  return millis() - _last_write < BLE_WRITE_MIN_INTERVAL;
}

size_t SerialBLEInterface::checkRecvFrame(uint8_t dest[]) {
  const uint32_t currentGeneration = generation.load();
  if (polledGeneration != currentGeneration) {
    polledGeneration = currentGeneration;
    roomFrameDistance = -1;
  }
  const uint16_t current = owner.load();
  const bool ownerReady = deviceConnected && _isEnabled && current != BLE_HS_CONN_HANDLE_NONE;
  const bool singleConnection = pServer->getConnectedCount() == 1;
  if (send_queue_len > 0
    && (!ownerReady || send_queue[0].generation != currentGeneration ||
        (singleConnection && !isWriteBusy()))
  ) {
    if (ownerReady && singleConnection && send_queue[0].generation == currentGeneration &&
        owner.load() == current && generation.load() == currentGeneration) {
      _last_write = millis();
      ble_gap_conn_desc desc;
      const bool subscribed = ownerSubscribed.load();
      if (subscribed || roomFrameDistance == 1) {
        bool sent = false;
        if (subscribed && pServer->getPeerMTU(current) >= 3 + send_queue[0].len &&
            ble_gap_conn_find(current, &desc) == 0 &&
            desc.sec_state.encrypted && desc.sec_state.authenticated) {
          if (os_mbuf* packet = ble_hs_mbuf_from_flat(send_queue[0].buf, send_queue[0].len)) {
            sent = ble_gatts_notify_custom(current, pTxCharacteristic->getHandle(), packet) == 0;
          }
        }
        if (!sent) {
          if (++sendRetries >= 8 && generation.load() == currentGeneration && owner.load() == current) {
            deviceConnected = false;
            pServer->disconnect(current);
          }
          return 0;
        }
      }
      if (_isEnabled && deviceConnected && owner.load() == current && generation.load() == currentGeneration) {
        portENTER_CRITICAL(&replyMux);
        lastReply = send_queue[0];
        portEXIT_CRITICAL(&replyMux);
        if (roomFrameDistance > 0) --roomFrameDistance;
      } else {
        roomFrameDistance = -1;
      }
    } else if (roomFrameDistance > 0) {
      roomFrameDistance = -1;
    }

    sendRetries = 0;
    send_queue_len--;
    for (int i = 0; i < send_queue_len; i++) {   // delete top item from queue
      send_queue[i] = send_queue[i + 1];
    }
  }

  Frame frame;
  if (send_queue_len < FRAME_QUEUE_SIZE && xQueueReceive(recv_queue, &frame, 0) == pdTRUE
      && deviceConnected && frame.generation == generation.load()) {
    memcpy(dest, frame.buf, frame.len);
    BLE_DEBUG_PRINTLN("readBytes: sz=%d, hdr=%d", (uint32_t) frame.len, (uint32_t) dest[0]);
    return frame.len;
  }

  unsigned long restart = adv_restart_time.load();
  if (_isEnabled && restart && static_cast<int32_t>(millis() - restart) >= 0 &&
      owner.load() == BLE_HS_CONN_HANDLE_NONE && pServer->getConnectedCount() == 0 &&
      adv_restart_time.compare_exchange_strong(restart, 0)) {
    clearBuffers();
    BLE_DEBUG_PRINTLN("SerialBLEInterface -> re-starting advertising");
    pServer->getAdvertising()->start();
  }
  return 0;
}

bool SerialBLEInterface::isConnected() const {
  return deviceConnected;
}
