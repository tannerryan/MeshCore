#include "SerialBLEInterface.h"
#include <helpers/UTF8Helpers.h>
#include <stdio.h>
#include <string.h>
#include "ble_gap.h"
#include "ble_hci.h"

#define BLE_HEALTH_CHECK_INTERVAL  10000  // Advertising watchdog check every 10 seconds
#define BLE_RETRY_THROTTLE_MS      250    // Throttle retries to 250ms when queue buildup detected

// Connection parameters (units: interval=1.25ms, timeout=10ms)
#define BLE_MIN_CONN_INTERVAL      12     // 15ms
#define BLE_MAX_CONN_INTERVAL      24     // 30ms
#define BLE_SLAVE_LATENCY          4
#define BLE_CONN_SUP_TIMEOUT       200    // 2000ms

// Advertising parameters
#define BLE_ADV_INTERVAL_MIN       32     // 20ms (units: 0.625ms)
#define BLE_ADV_INTERVAL_MAX       244    // 152.5ms (units: 0.625ms)
#define BLE_ADV_FAST_TIMEOUT       30     // seconds

static SerialBLEInterface* instance = nullptr;

SerialBLEInterface::Session SerialBLEInterface::getSession() const {
  taskENTER_CRITICAL();
  const Session current = session;
  taskEXIT_CRITICAL();
  return current;
}

void SerialBLEInterface::handleSecured(uint16_t connection_handle) {
  taskENTER_CRITICAL();
  const bool newly_secured = session.enabled && session.handle == connection_handle &&
                             !session.secured && !session.disconnecting;
  if (newly_secured) session.secured = true;
  taskEXIT_CRITICAL();

  if (!newly_secured) return;

  // Request the preferred connection parameters explicitly for centrals that ignore the PPCP.
  ble_gap_conn_params_t conn_params;
  conn_params.min_conn_interval = BLE_MIN_CONN_INTERVAL;
  conn_params.max_conn_interval = BLE_MAX_CONN_INTERVAL;
  conn_params.slave_latency = BLE_SLAVE_LATENCY;
  conn_params.conn_sup_timeout = BLE_CONN_SUP_TIMEOUT;

  const uint32_t status = sd_ble_gap_conn_param_update(connection_handle, &conn_params);
  BLE_DEBUG_PRINTLN("Secured handle=0x%04X, connection parameter update status=%lu", connection_handle, status);
}

bool SerialBLEInterface::onPairingPasskey(uint16_t connection_handle, uint8_t const passkey[6], bool match_request) {
  (void)connection_handle;
  (void)passkey;
  BLE_DEBUG_PRINTLN("SerialBLEInterface: pairing passkey request match=%d", match_request);
  return true;
}

void SerialBLEInterface::handlePairingComplete(uint16_t connection_handle, uint8_t auth_status) {
  BLE_DEBUG_PRINTLN("SerialBLEInterface: pairing complete handle=0x%04X status=%u", connection_handle, auth_status);
  if (auth_status == BLE_GAP_SEC_STATUS_SUCCESS) return;

  taskENTER_CRITICAL();
  const bool current = session.handle == connection_handle;
  if (current) {
    session.secured = false;
    session.disconnecting = true;
    ++session.generation;
    resetReceiveQueue();
  }
  taskEXIT_CRITICAL();

  if (current) {
    sd_ble_gap_disconnect(connection_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
  }
}

void SerialBLEInterface::onBLEEvent(ble_evt_t* evt) {
  if (instance) instance->handleBLEEvent(*evt);
}

void SerialBLEInterface::handleBLEEvent(const ble_evt_t& evt) {
  const uint16_t handle = evt.evt.common_evt.conn_handle;

  // The raw event callback and inline UART RX run in event order in the BLE task.
  switch (evt.header.evt_id) {
    case BLE_GAP_EVT_CONNECTED: {
      if (evt.evt.gap_evt.params.connected.role != BLE_GAP_ROLE_PERIPH) return;

      taskENTER_CRITICAL();
      session.handle = handle;
      session.secured = false;
      session.disconnecting = !session.enabled;
      ++session.generation;
      resetReceiveQueue();
      const bool enabled = session.enabled;
      taskEXIT_CRITICAL();
      BLE_DEBUG_PRINTLN("SerialBLEInterface: connected handle=0x%04X", handle);
      if (!enabled) sd_ble_gap_disconnect(handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
      break;
    }

    case BLE_GAP_EVT_DISCONNECTED:
      taskENTER_CRITICAL();
      if (session.handle == handle) {
        session.handle = BLE_CONN_HANDLE_INVALID;
        session.secured = false;
        ++session.generation;
        resetReceiveQueue();
      }
      taskEXIT_CRITICAL();
      BLE_DEBUG_PRINTLN("SerialBLEInterface: disconnected handle=0x%04X reason=%u",
                        handle, evt.evt.gap_evt.params.disconnected.reason);
      break;

    case BLE_GAP_EVT_CONN_SEC_UPDATE:
      handleSecured(handle);
      break;

    case BLE_GAP_EVT_AUTH_STATUS:
      handlePairingComplete(handle, evt.evt.gap_evt.params.auth_status.auth_status);
      break;

    case BLE_GAP_EVT_CONN_PARAM_UPDATE_REQUEST:
      if (getSession().handle == handle) {
        const uint32_t status = sd_ble_gap_conn_param_update(handle, nullptr);
        BLE_DEBUG_PRINTLN("CONN_PARAM_UPDATE_REQUEST: handle=0x%04X status=%lu", handle, status);
      }
      break;

    default:
      break;
  }
}

void SerialBLEInterface::begin(const char* prefix, char* name, uint32_t pin_code) {
  instance = this;

  char charpin[20];
  snprintf(charpin, sizeof(charpin), "%lu", (unsigned long)pin_code);
  
  #ifdef DISABLE_BLE_LED  // use variant platformio.ini build_flags macro: -D DISABLE_BLE_LED
    Bluefruit.autoConnLed(false);  // false removes the automatic control of the LED by the Bluefruit library
  #else
    Bluefruit.autoConnLed(true);  // true leaves the default automatic control of the LED by the Bluefruit library
  #endif
  
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);
  Bluefruit.begin();
 
  // The scan response uses two bytes for the name record's length and type.
  char dev_name[BLE_GAP_ADV_SET_DATA_SIZE_MAX - 1];
  if (strcmp(name, "@@MAC") == 0) {
    ble_gap_addr_t addr;
    if (sd_ble_gap_addr_get(&addr) == NRF_SUCCESS) {
      sprintf(name, "%02X%02X%02X%02X%02X%02X",    // modify (IN-OUT param)
          addr.addr[5], addr.addr[4], addr.addr[3], addr.addr[2], addr.addr[1], addr.addr[0]);
    }
  }
  snprintf(dev_name, sizeof(dev_name), "%s%s", prefix, name);
  dev_name[mesh::validUtf8PrefixLength(dev_name, sizeof(dev_name) - 1)] = '\0';

  // Connection interval units: 1.25ms, supervision timeout units: 10ms
  ble_gap_conn_params_t ppcp_params;
  ppcp_params.min_conn_interval = BLE_MIN_CONN_INTERVAL;
  ppcp_params.max_conn_interval = BLE_MAX_CONN_INTERVAL;
  ppcp_params.slave_latency = BLE_SLAVE_LATENCY;
  ppcp_params.conn_sup_timeout = BLE_CONN_SUP_TIMEOUT;
  
  uint32_t err_code = sd_ble_gap_ppcp_set(&ppcp_params);
  if (err_code == NRF_SUCCESS) {
    BLE_DEBUG_PRINTLN("PPCP set: %u-%ums interval, latency=%u, %ums timeout",
                     ppcp_params.min_conn_interval * 5 / 4,  // convert to ms (1.25ms units)
                     ppcp_params.max_conn_interval * 5 / 4,
                     ppcp_params.slave_latency,
                     ppcp_params.conn_sup_timeout * 10);  // convert to ms (10ms units)
  } else {
    BLE_DEBUG_PRINTLN("Failed to set PPCP: %lu", err_code);
  }
  
  Bluefruit.setTxPower(BLE_TX_POWER);
  Bluefruit.setName(dev_name);

  Bluefruit.Security.setMITM(true);
  Bluefruit.Security.setPIN(charpin);
  Bluefruit.Security.setIOCaps(true, false, false);
  Bluefruit.Security.setPairPasskeyCallback(onPairingPasskey);
  Bluefruit.setEventCallback(onBLEEvent);

  bleuart.setPermission(SECMODE_ENC_WITH_MITM, SECMODE_ENC_WITH_MITM);
  bleuart.begin();
  bleuart.setRxCallback(onBleUartRX, false);

  // Register DFU on the main BLE stack so paired clients can discover it
  // without switching the device into a separate OTA-only BLE mode first.
  bledfu.setPermission(SECMODE_ENC_WITH_MITM, SECMODE_ENC_WITH_MITM);
  bledfu.begin();

  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  Bluefruit.Advertising.addService(bleuart);

  Bluefruit.ScanResponse.addName();

  Bluefruit.Advertising.setInterval(BLE_ADV_INTERVAL_MIN, BLE_ADV_INTERVAL_MAX);
  Bluefruit.Advertising.setFastTimeout(BLE_ADV_FAST_TIMEOUT);

  Bluefruit.Advertising.restartOnDisconnect(true);

}

void SerialBLEInterface::resetReceiveQueue() {
  recv_queue_head = 0;
  recv_queue_len = 0;
}

void SerialBLEInterface::resetSendQueue(uint32_t generation) {
  send_generation = generation;
  send_queue_head = 0;
  send_queue_len = 0;
  roomFramesPending = -1;
  _last_retry_attempt = 0;
  sendRetries = 0;
}

bool SerialBLEInterface::isAdvertising() const {
  ble_gap_addr_t adv_addr;
  return sd_ble_gap_adv_addr_get(0, &adv_addr) == NRF_SUCCESS;
}

void SerialBLEInterface::enable() {
  if (isEnabled()) return;

  taskENTER_CRITICAL();
  session.enabled = true;
  taskEXIT_CRITICAL();
  _last_health_check = millis();

  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.start(0);
}

void SerialBLEInterface::disable() {
  taskENTER_CRITICAL();
  const uint16_t handle = session.handle;
  session.enabled = false;
  session.secured = false;
  session.disconnecting = handle != BLE_CONN_HANDLE_INVALID;
  ++session.generation;
  const uint32_t generation = session.generation;
  resetReceiveQueue();
  taskEXIT_CRITICAL();
  resetSendQueue(generation);
  BLE_DEBUG_PRINTLN("SerialBLEInterface: disable");

  Bluefruit.Advertising.restartOnDisconnect(false);
  Bluefruit.Advertising.stop();
  if (handle != BLE_CONN_HANDLE_INVALID) {
    sd_ble_gap_disconnect(handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
  }
  _last_health_check = 0;
}

size_t SerialBLEInterface::writeFrame(const uint8_t src[], size_t len) {
  if (len == 0 || len > MAX_FRAME_SIZE) return 0;

  // Only accept output for the connection observed by the last companion poll.
  const Session current = getSession();
  if (!current.connected() || current.generation != send_generation) return 0;

  if (send_queue_len >= SEND_QUEUE_SIZE) {
    BLE_DEBUG_PRINTLN("writeFrame(): send queue full");
    return 0;
  }

  Frame& frame = send_queue[(send_queue_head + send_queue_len) % SEND_QUEUE_SIZE];
  frame.len = len;
  memcpy(frame.buf, src, len);
  ++send_queue_len;
  return len;
}

RoomFrameWrite SerialBLEInterface::writeRoomFrame(const uint8_t src[], size_t len) {
  if (roomFramesPending > 0 || !writeFrame(src, len)) return RoomFrameWrite::Refused;
  roomFramesPending = send_queue_len;
  return RoomFrameWrite::Pending;
}

bool SerialBLEInterface::roomFrameWritten() const {
  const Session current = getSession();
  return current.connected() && current.generation == send_generation && roomFramesPending == 0;
}

void SerialBLEInterface::sendQueuedFrame(const Session& current) {
  if (send_queue_len == 0 || !current.connected()) return;

  const unsigned long now = millis();
  if (sendRetries && static_cast<uint32_t>(now - _last_retry_attempt) < BLE_RETRY_THROTTLE_MS) return;

  const Frame& frame = send_queue[send_queue_head];
  const Session before_send = getSession();
  if (before_send.generation != current.generation || !before_send.connected()) return;

  auto* connection = Bluefruit.Connection(current.handle);
  const bool fits = connection && connection->getMtu() >= frame.len + 3;
  const size_t written = fits ? bleuart.write(current.handle, frame.buf, frame.len) : 0;
  if (getSession().generation != current.generation) return;

  if (fits && written == 0 && ++sendRetries < 8) {
    _last_retry_attempt = now;
    return;
  }

  if (written != frame.len) {
    // Neither a suffix nor another prefix repairs a partial notification.
    taskENTER_CRITICAL();
    const bool failed = session.generation == current.generation && session.connected();
    if (failed) {
      session.secured = false;
      session.disconnecting = true;
      ++session.generation;
      resetReceiveQueue();
    }
    taskEXIT_CRITICAL();
    if (failed) sd_ble_gap_disconnect(current.handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
    return;
  }
  BLE_DEBUG_PRINTLN("writeBytes: sz=%u, hdr=%u", (unsigned)frame.len, (unsigned)frame.buf[0]);
  sendRetries = 0;
  _last_retry_attempt = 0;
  send_queue_head = (send_queue_head + 1) % SEND_QUEUE_SIZE;
  --send_queue_len;
  if (roomFramesPending > 0) --roomFramesPending;
}

size_t SerialBLEInterface::checkRecvFrame(uint8_t dest[]) {
  const Session current = getSession();
  if (send_generation != current.generation) resetSendQueue(current.generation);
  sendQueuedFrame(current);
  if (send_queue_len == SEND_QUEUE_SIZE) return 0;  // Leave the command queued until its reply fits.

  size_t len = 0;
  taskENTER_CRITICAL();
  if (session.connected() && session.generation == current.generation && recv_queue_len > 0) {
    const Frame& frame = recv_queue[recv_queue_head];
    len = frame.len;
    memcpy(dest, frame.buf, len);
    recv_queue_head = (recv_queue_head + 1) % RECV_QUEUE_SIZE;
    --recv_queue_len;
  }
  taskEXIT_CRITICAL();
  if (len > 0) {
    BLE_DEBUG_PRINTLN("readBytes: sz=%u, hdr=%u", (unsigned)len, (unsigned)dest[0]);
    return len;
  }

  // Restart advertising if the disconnect restart did not take effect.
  const unsigned long now = millis();
  const Session latest = getSession();
  if (latest.enabled && latest.handle == BLE_CONN_HANDLE_INVALID
      && now - _last_health_check >= BLE_HEALTH_CHECK_INTERVAL) {
    _last_health_check = now;
    if (!isAdvertising()) {
      BLE_DEBUG_PRINTLN("SerialBLEInterface: advertising watchdog - advertising stopped, restarting");
      Bluefruit.Advertising.start(0);
    }
  }
  return 0;
}

void SerialBLEInterface::onBleUartRX(uint16_t conn_handle) {
  if (!instance) return;

  BLEUart& uart = instance->bleuart;
  const int available = uart.available();
  if (available <= 0) return;

  const Session current = instance->getSession();
  if (current.handle != conn_handle || !current.connected() || available > MAX_FRAME_SIZE) {
    uart.flush();
    return;
  }

  // The inline callback runs once per GATT write and consumes the UART FIFO each time.
  uint8_t received[MAX_FRAME_SIZE];
  if (uart.read(received, available) != available) {
    uart.flush();
    return;
  }

  taskENTER_CRITICAL();
  const bool full = instance->recv_queue_len >= RECV_QUEUE_SIZE;
  if (!full && instance->session.generation == current.generation) {
    Frame& frame = instance->recv_queue[(instance->recv_queue_head + instance->recv_queue_len) % RECV_QUEUE_SIZE];
    frame.len = available;
    memcpy(frame.buf, received, available);
    ++instance->recv_queue_len;
  }
  taskEXIT_CRITICAL();
  if (full) {
    BLE_DEBUG_PRINTLN("onBleUartRX: receive queue full, dropping frame");
  }
}

bool SerialBLEInterface::isConnected() const {
  return getSession().connected();
}

bool SerialBLEInterface::isWriteBusy() const {
  return getSession().generation == send_generation && send_queue_len >= (SEND_QUEUE_SIZE * 2 / 3);
}
