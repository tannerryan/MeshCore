#include "SerialWifiInterface.h"
#include "../esp32/SocketWrite.h"

int SerialWifiInterface::sendBytes(const uint8_t* data, size_t length) {
  return sendSocketBytes(client.fd(), data, length);
}

void SerialWifiInterface::stopClient() {
  client.stop();
  connected = false;
}

void SerialWifiInterface::loop() {
  if (!isEnabled()) return;
  if (!server) {
    if (retryAt && int32_t(millis() - retryAt) < 0) return;
    server.begin(port);
    if (!server) {
      server.end();
      retryAt = millis() + 30000;
      return;
    }
    retryAt = 0;
  }
  if (connected && !client.connected()) {
    stopClient();
    resetSession();
  }

  auto pending = server.available();
  if (!pending) return;
  if (connected) {
    pending.stop();
    return;
  }
  client = pending;
  resetSession();
  connected = true;
}
