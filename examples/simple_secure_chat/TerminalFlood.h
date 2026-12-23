#pragma once

#include <stdint.h>
#include <Packet.h>

namespace terminal_chat {

/// Originate a two-byte-per-hop flood and transfer ownership to the sender.
template <class Sender>
void sendOriginFlood(Sender& sender, mesh::Packet* packet, uint32_t delay_millis) {
  sender.sendFlood(packet, delay_millis, 2);
}

}  // namespace terminal_chat
