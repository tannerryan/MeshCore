#include "RAK13800EthernetInterface.h"
#include "../../nrf52/EthernetMac.h"
#include <SPI.h>
#include "../../nrf52/EthernetListener.h"
#include <string.h>

namespace {
constexpr TickType_t RetryInterval = pdMS_TO_TICKS(30000);
constexpr TickType_t LeaseInterval = pdMS_TO_TICKS(1000);
SPIClass ethernetSpi(NRF_SPIM1, 29, 3, 30);

/// Wait for link and acquire a verified static address or DHCP lease.
bool configureAddress(uint8_t* mac) {
  if (Ethernet.linkStatus() != LinkON) return false;
#if defined(ETHERNET_STATIC_IP) && defined(ETHERNET_STATIC_GATEWAY) && defined(ETHERNET_STATIC_SUBNET) && defined(ETHERNET_STATIC_DNS)
  IPAddress ip(ETHERNET_STATIC_IP);
  Ethernet.begin(mac, ip, IPAddress(ETHERNET_STATIC_DNS), IPAddress(ETHERNET_STATIC_GATEWAY),
                 IPAddress(ETHERNET_STATIC_SUBNET));
  return Ethernet.localIP() == ip;
#else
  // The library reuses these limits for lease renewal and rebinding.
  return Ethernet.begin(mac, 10000, 2000) != 0 && uint32_t(Ethernet.localIP()) != 0;
#endif
}
}

void RAK13800EthernetInterface::begin() {
  if (worker) return;
  lastAttempt = xTaskGetTickCount();
  if (xTaskCreate([](void* context) {
    static_cast<RAK13800EthernetInterface*>(context)->run();
  }, "eth_tcp", 1024, this, 1, &worker) != pdPASS) {
    Serial.println("Ethernet worker unavailable, retrying in 30s");
  }
}

void RAK13800EthernetInterface::run() {
  // Leave reset deasserted. The early board setup maintains PoE power.
  pinMode(21, OUTPUT);
  digitalWrite(21, HIGH);
  ethernetSpi.begin();
  Ethernet.init(ethernetSpi, 26);
  uint8_t mac[6];
  generateEthernetMac(mac);
  EthernetServer server(ETHERNET_TCP_PORT);
  EthernetClient client;
  for (;;) {
    if (!configureAddress(mac)) {
      Serial.println("Ethernet unavailable, retrying in 30s");
      vTaskDelay(RetryInterval);
      continue;
    }
    uint32_t address = Ethernet.localIP();
    bool listening = false;
    TickType_t lastCheck = xTaskGetTickCount();
    size_t sent = 0;
    for (;;) {
      if (xTaskGetTickCount() - lastCheck >= LeaseInterval) {
        if (Ethernet.linkStatus() != LinkON) break;
        const int lease = Ethernet.maintain();
        if (lease == 1 || lease == 3 || uint32_t(Ethernet.localIP()) != address) break;
        lastCheck = xTaskGetTickCount();
      }

      if (client && (state.load() != State::Online || !accepting.load() || !client.connected())) {
        state.store(State::Closed);
        client.stop();
      }
      if (!accepting.load() && listening) {
        closeEthernetPort(ETHERNET_TCP_PORT);
        listening = false;
      }
      if (accepting.load() && state.load() != State::Closed) {
        listening = true;
        // accept() also restores a missing listener in the pinned W5100S library.
        auto pending = server.accept();
        if (pending) {
          pending.setConnectionTimeout(50);
          if (client || state.load() != State::Idle) {
            pending.stop();
          } else {
            client = pending;
            sent = 0;
            state.store(State::Online);
          }
        }
      }
      if (client && state.load() == State::Online) {
        const size_t length = txSize.load();
        if (length) {
          const int space = client.availableForWrite();
          if (space > 0) {
            size_t chunk = length - sent;
            if (chunk > size_t(space)) chunk = size_t(space);
            if (client.write(tx + sent, chunk) != chunk) {
              state.store(State::Closed);
              client.stop();
              continue;
            }
            sent += chunk;
            if (sent == length) {
              sent = 0;
              txSize.store(0);
            }
          }
        }
        if (!rxSize.load() && client.available()) {
          const int count = client.read(rx, sizeof(rx));
          if (count > 0) rxSize.store(count);
        }
      }
      if (!listening && !accepting.load()) {
        const TickType_t elapsed = xTaskGetTickCount() - lastCheck;
        if (elapsed < LeaseInterval) ulTaskNotifyTake(pdTRUE, LeaseInterval - elapsed);
      } else {
        vTaskDelay(pdMS_TO_TICKS(client ? 2 : 25));
      }
    }
    if (client) {
      state.store(State::Closed);
      client.stop();
    }
    if (listening) closeEthernetPort(ETHERNET_TCP_PORT);
    Serial.println("Ethernet link or lease changed, retrying in 30s");
    vTaskDelay(RetryInterval);
  }
}

int RAK13800EthernetInterface::available() {
  return rxSize.load() - consumed;
}

int RAK13800EthernetInterface::read() {
  const size_t length = rxSize.load();
  if (!length) return -1;
  const uint8_t value = rx[consumed++];
  if (consumed == length) {
    consumed = 0;
    rxSize.store(0);
  }
  return value;
}

int RAK13800EthernetInterface::sendBytes(const uint8_t* data, size_t length) {
  // Keep the original queue entry until the worker confirms the entire write.
  if (txSize.load()) return 0;
  if (submitted) {
    submitted = 0;
    return length;
  }
  memcpy(tx, data, length);
  submitted = length;
  txSize.store(length);
  return 0;
}

void RAK13800EthernetInterface::stopClient() {
  State expected = State::Online;
  state.compare_exchange_strong(expected, State::Closing);
  connected = false;
}

void RAK13800EthernetInterface::loop() {
  if (!worker && xTaskGetTickCount() - lastAttempt >= RetryInterval) begin();
  const State current = state.load();
  if (current == State::Closed) {
    if (connected) resetSession();
    connected = false;
    consumed = submitted = 0;
    rxSize.store(0);
    txSize.store(0);
    state.store(State::Idle);
  } else if (current == State::Online && !connected) {
    if (!isEnabled()) return stopClient();
    resetSession();
    connected = true;
  }
}
