#pragma once

#include "../TcpSerialInterface.h"
#include <WiFi.h>

/// Opt-in Wi-Fi companion TCP transport with one client at a time.
class SerialWifiInterface : public TcpSerialInterface {
  int port = 0;
  WiFiServer server;
  uint32_t retryAt = 0;
  WiFiClient client;
  bool connected = false;

  /// Return bytes waiting on the current Wi-Fi client.
  int available() override { return client.available(); }
  /// Read one byte from the current Wi-Fi client.
  int read() override { return client.read(); }
  /// Attempt a nonblocking socket write, returning zero on temporary backpressure.
  int sendBytes(const uint8_t* data, size_t length) override;
  /// Close and forget the current client.
  void stopClient() override;

public:
  /// Set the TCP listener port before the main loop starts it.
  void begin(int port) { this->port = port; }
  /// Close the active session and listening socket.
  void disable() override {
    TcpSerialInterface::disable();
    server.end();
    retryAt = 0;
  }
  /// Return whether the main loop owns an accepted TCP session.
  bool isConnected() const override { return connected; }
  /// Retry the listener and accept at most one enabled client.
  void loop() override;
};

#if WIFI_DEBUG_LOGGING && ARDUINO
  #define WIFI_DEBUG_PRINTLN(F, ...) Serial.printf("WiFi: " F "\n", ##__VA_ARGS__)
#else
  #define WIFI_DEBUG_PRINTLN(...) {}
#endif
