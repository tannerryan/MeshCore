#pragma once

#include <stdint.h>
#include <Packet.h>

namespace terminal_chat {

/// Rooms use the sender's timestamp to distinguish new posts from retries.
inline uint32_t newMessageTime(mesh::RTCClock& clock, bool room) {
  return room ? clock.getCurrentTimeUnique() : clock.getCurrentTime();
}

/// Originate a two-byte-per-hop flood and transfer ownership to the sender.
template <class Sender>
void sendOriginFlood(Sender& sender, mesh::Packet* packet, uint32_t delay_millis) {
  sender.sendFlood(packet, delay_millis, 2);
}

}  // namespace terminal_chat
