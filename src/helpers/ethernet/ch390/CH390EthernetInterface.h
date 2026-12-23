#pragma once

#include "../SerialEthernetInterface.h"
#include <WiFi.h>
#include <WiFiServer.h>
#include <WiFiClient.h>
#include <atomic>

/// CH390 companion TCP transport with asynchronous Ethernet startup.
class CH390EthernetInterface : public TcpSerialInterface {
  bool _isConnected = false;
  WiFiServer server;
  uint32_t retryAt = 0;
  WiFiClient client;
  bool registered = false;
  bool started = false;
  uint32_t lastAttempt = 0;
  std::atomic<bool> ready{false};

  /// Retry Network and CH390 initialization without blocking the main loop.
  void startNetwork();

public:
  /// Register Ethernet events and start the single startup worker.
  void begin();
  /// Close the active session and listening socket.
  void disable() override {
    TcpSerialInterface::disable();
    server.end();
    retryAt = 0;
  }
  /// Retry listener startup and accept at most one enabled client.
  void loop() override;
  /// Return whether the main loop owns an accepted TCP session.
  bool isConnected() const override;

  /// Return bytes waiting on the current socket.
  int available() override;
  /// Read one byte from the current socket.
  int read() override;
  /// Attempt a nonblocking socket write, returning zero on temporary backpressure.
  int sendBytes(const uint8_t* data, size_t length) override;
  /// Close and forget the current client.
  void stopClient() override;
};
