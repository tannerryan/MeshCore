#pragma once

#include "../TcpSerialInterface.h"
#include <WiFi.h>

class SerialWifiInterface : public TcpSerialInterface {
  int port = 0;
  WiFiServer server;
  uint32_t retryAt = 0;
  WiFiClient client;
  bool connected = false;

  int available() override { return client.available(); }
  int read() override { return client.read(); }
  int sendBytes(const uint8_t* data, size_t length) override;
  void stopClient() override;

public:
  void begin(int port) { this->port = port; }
  void disable() override {
    TcpSerialInterface::disable();
    server.end();
    retryAt = 0;
  }
  bool isConnected() const override { return connected; }
  void loop() override;
};

#if WIFI_DEBUG_LOGGING && ARDUINO
  #define WIFI_DEBUG_PRINTLN(F, ...) Serial.printf("WiFi: " F "\n", ##__VA_ARGS__)
#else
  #define WIFI_DEBUG_PRINTLN(...) {}
#endif
