#pragma once
#include <RAK13800_W5100S.h>

/// Stop active controller sockets bound to the requested local port.
inline void closeEthernetPort(uint16_t port) {
  // The W5100S has four sockets and EthernetServer has no end method.
  for (uint8_t i = 0; i < 4; ++i) {
    EthernetClient socket(i);
    if (socket.localPort() == port && socket.status()) {
      socket.setConnectionTimeout(50);
      socket.stop();
    }
  }
}
