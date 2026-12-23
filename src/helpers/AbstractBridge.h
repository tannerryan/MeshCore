#pragma once

#include <Mesh.h>

/// Connect the mesh packet stream to a secondary transport.
class AbstractBridge {
public:
  /// Allow destruction through the bridge interface.
  virtual ~AbstractBridge() {}

  /// Initialize the transport and start forwarding packets.
  virtual void begin() = 0;

  /// Stop forwarding and release the transport.
  virtual void end() = 0;

  /// Report whether the bridge is initialized and running.
  virtual bool isRunning() const = 0;

  /// Poll the transport for incoming data on each main loop iteration.
  virtual void loop() = 0;

  /// Forward a packet selected by the mesh to the bridge transport.
  virtual void sendPacket(mesh::Packet* packet) = 0;

  /// Handle a packet received from the bridge transport.
  virtual void onPacketReceived(mesh::Packet* packet) = 0;
};
