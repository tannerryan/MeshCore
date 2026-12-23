#include "CH390EthernetInterface.h"
#include "../../esp32/SocketWrite.h"
#include <ThinkNodeM7Ethernet.h>

namespace {
constexpr uint32_t RetryMs = 30000;

/// Emit CH390 state and acquired address for local diagnostics.
void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch(event){
    case ARDUINO_EVENT_ETH_START:
      ETHERNET_DEBUG_PRINTLN("Ethernet Started");
      break;
    case ARDUINO_EVENT_ETH_CONNECTED:
      ETHERNET_DEBUG_PRINTLN("Ethernet Connected");
      break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
      ETHERNET_DEBUG_PRINTLN("Ethernet Disconnected");
      break;
    case ARDUINO_EVENT_ETH_GOT_IP: {
      const auto& ip = info.got_ip.ip_info;
      ETHERNET_DEBUG_PRINT_IP("IP Address", IPAddress(ip.ip.addr));
      ETHERNET_DEBUG_PRINT_IP("Subnet Mask", IPAddress(ip.netmask.addr));
      ETHERNET_DEBUG_PRINT_IP("Gateway", IPAddress(ip.gw.addr));
      break;
    }
    default:
      break;
  }
}
}

void CH390EthernetInterface::begin() {
  if (started) return;
  if (!registered) {
    WiFi.onEvent(onWiFiEvent);
    registered = true;
  }
  lastAttempt = millis();
  started = xTaskCreatePinnedToCore([](void* context) {
    static_cast<CH390EthernetInterface*>(context)->startNetwork();
    vTaskDelete(nullptr);
  }, "eth_start", 4096, this, 1, nullptr, 0) == pdPASS;
  if (!started) ETHERNET_DEBUG_PRINTLN("Ethernet worker unavailable, retrying in 30s");
}

void CH390EthernetInterface::startNetwork() {
  for (;;) {
    if (Network.begin()) {
      ready.store(true);
      if (beginThinkNodeM7Ethernet()) return;
    }
    ETHERNET_DEBUG_PRINTLN("Ethernet startup incomplete, retrying in 30s");
    vTaskDelay(pdMS_TO_TICKS(RetryMs));
  }
}

int CH390EthernetInterface::available() {
  return client.available();
}

int CH390EthernetInterface::read() {
  return client.read();
}

int CH390EthernetInterface::sendBytes(const uint8_t* data, size_t length) {
  return sendSocketBytes(client.fd(), data, length);
}

bool CH390EthernetInterface::isConnected() const {
  return _isConnected;
}

void CH390EthernetInterface::stopClient() {
  client.stop();
  _isConnected = false;
}

void CH390EthernetInterface::loop() {
  if (!started && millis() - lastAttempt >= RetryMs) begin();
  if (!isEnabled() || !ready.load()) return;
  if (!server) {
    if (retryAt && int32_t(millis() - retryAt) < 0) return;
    server.begin(ETHERNET_TCP_PORT);
    if (!server) {
      server.end();
      retryAt = millis() + 30000;
      return;
    }
    retryAt = 0;
  }
  if (_isConnected && !client.connected()) {
    stopClient();
    resetSession();
  }

  auto pending = server.accept();
  if (!pending) return;
  if (_isConnected) {
    pending.stop();
    return;
  }
  client = pending;
  resetSession();
  _isConnected = true;
}
