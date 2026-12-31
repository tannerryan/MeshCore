#pragma once

#include <Arduino.h>
#include <algorithm>
#include <map>
#include <vector>

constexpr uint16_t BLE_CONN_HANDLE_INVALID = 0xffff;
constexpr int NRF_SUCCESS = 0;
constexpr int BLE_GAP_ADV_SET_DATA_SIZE_MAX = 31;
constexpr int BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE = 2;
constexpr int BLE_GAP_ROLE_PERIPH = 1;
constexpr int BLE_GAP_SEC_STATUS_SUCCESS = 0;
constexpr int BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION = 0x13;
constexpr int BANDWIDTH_MAX = 1;
constexpr int SECMODE_ENC_WITH_MITM = 1;

enum {
  BLE_GAP_EVT_CONNECTED,
  BLE_GAP_EVT_DISCONNECTED,
  BLE_GAP_EVT_CONN_SEC_UPDATE,
  BLE_GAP_EVT_AUTH_STATUS,
  BLE_GAP_EVT_CONN_PARAM_UPDATE_REQUEST,
};

struct ble_gap_conn_params_t {
  uint16_t min_conn_interval, max_conn_interval, slave_latency, conn_sup_timeout;
};

struct ble_gap_addr_t {
  uint8_t addr[6];
};

struct ble_evt_t {
  struct {
    int evt_id;
  } header;
  struct {
    struct {
      uint16_t conn_handle;
    } common_evt;
    struct {
      struct {
        struct {
          int role = BLE_GAP_ROLE_PERIPH;
        } connected;
        struct {
          int reason = BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION;
        } disconnected;
        struct {
          uint8_t auth_status = BLE_GAP_SEC_STATUS_SUCCESS;
        } auth_status;
      } params;
    } gap_evt;
  } evt;
};

struct BLEDfu {
  void setPermission(int, int) {}
  void begin() {}
};

struct BLEConnection {
  unsigned mtu = 179;
  unsigned getMtu() const { return mtu; }
};

using Bytes = std::vector<uint8_t>;

struct BLEUart {
  inline static void (*onReceive)(uint16_t) = nullptr;
  inline static Bytes inbound;
  inline static std::vector<Bytes> attempts, accepted;
  inline static std::map<uint8_t, size_t> limits;

  void setPermission(int, int) {}
  void begin() {}
  void setRxCallback(void (*callback)(uint16_t), bool) { onReceive = callback; }
  int available() const { return inbound.size(); }
  void flush() { inbound.clear(); }
  int read(uint8_t *data, int len) {
    std::copy_n(inbound.begin(), len, data);
    flush();
    return len;
  }
  size_t write(uint16_t, const uint8_t *data, size_t len) {
    attempts.emplace_back(data, data + len);
    const auto limit = limits.find(data[0]);
    const size_t count = limit == limits.end() ? len : std::min(len, limit->second);
    if (count) accepted.emplace_back(data, data + count);
    return count;
  }
};

struct BluefruitStack {
  BLEConnection link;
  void (*onEvent)(ble_evt_t *) = nullptr;
  std::vector<uint16_t> disconnects;

  struct {
    void setMITM(bool) {}
    void setPIN(const char *) {}
    void setIOCaps(bool, bool, bool) {}
    void setPairPasskeyCallback(bool (*)(uint16_t, const uint8_t *, bool)) {}
  } Security;
  struct {
    bool restart = false;
    void addFlags(int) {}
    void addTxPower() {}
    void addService(BLEUart &) {}
    void setInterval(int, int) {}
    void setFastTimeout(int) {}
    void restartOnDisconnect(bool enabled) { restart = enabled; }
    void start(int) {}
    void stop() {}
  } Advertising;
  struct {
    void addName() {}
  } ScanResponse;

  void autoConnLed(bool) {}
  void configPrphBandwidth(int) {}
  void begin() {}
  void setTxPower(int) {}
  void setName(const char *) {}
  void setEventCallback(void (*callback)(ble_evt_t *)) { onEvent = callback; }
  BLEConnection *Connection(uint16_t) { return &link; }
};

inline BluefruitStack Bluefruit;

inline int sd_ble_gap_conn_param_update(uint16_t, const ble_gap_conn_params_t *) {
  return NRF_SUCCESS;
}
inline int sd_ble_gap_ppcp_set(const ble_gap_conn_params_t *) {
  return NRF_SUCCESS;
}
inline int sd_ble_gap_addr_get(ble_gap_addr_t *) {
  return 1;
}
inline int sd_ble_gap_adv_addr_get(uint8_t, ble_gap_addr_t *) {
  return NRF_SUCCESS;
}
inline int sd_ble_gap_disconnect(uint16_t handle, int) {
  Bluefruit.disconnects.push_back(handle);
  return NRF_SUCCESS;
}
