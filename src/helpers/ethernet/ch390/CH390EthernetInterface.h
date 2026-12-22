#pragma once

#include "../SerialEthernetInterface.h"
#include <WiFi.h>
#include <WiFiServer.h>
#include <WiFiClient.h>
#include <atomic>

class CH390EthernetInterface : public TcpSerialInterface {
  bool _isConnected = false;
  WiFiServer server;
  uint32_t retryAt = 0;
  WiFiClient client;
  bool registered = false;
  bool started = false;
  uint32_t lastAttempt = 0;
  std::atomic<bool> ready{false};

  void startNetwork();

public:
  void begin();
  void disable() override {
    TcpSerialInterface::disable();
    server.end();
    retryAt = 0;
  }
  void loop() override;
  bool isConnected() const override;

  int available() override;
  int read() override;
  int sendBytes(const uint8_t* data, size_t length) override;
  void stopClient() override;
};
