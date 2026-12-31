#include "TcpSerialInterface.h"
#include <string.h>

void TcpSerialInterface::resetSession() {
  ++generation;
  head = count = sent = 0;
  roomFrameDistance = -1;
  frameLength = receivedLength = 0;
  state = ReceiveState::Marker;
}

void TcpSerialInterface::disable() {
  if (!enabled) return;
  enabled = false;
  stopClient();
  resetSession();
}

size_t TcpSerialInterface::writeFrame(const uint8_t src[], size_t len) {
  if (!enabled || !isConnected() || len == 0 || len > MAX_FRAME_SIZE || count == QueueSize) return 0;
  Frame& frame = queue[(head + count) % QueueSize];
  frame.bytes[0] = '>';
  frame.bytes[1] = len & 0xFF;
  frame.bytes[2] = len >> 8;
  memcpy(frame.bytes + HeaderSize, src, len);
  frame.length = HeaderSize + len;
  ++count;
  return len;
}

RoomFrameWrite TcpSerialInterface::writeRoomFrame(const uint8_t src[], size_t len) {
  if (roomFrameDistance > 0 || !len || writeFrame(src, len) != len) return RoomFrameWrite::Refused;
  roomFrameDistance = count;
  roomFrameGeneration = generation;
  return RoomFrameWrite::Pending;
}

bool TcpSerialInterface::roomFrameWritten() const {
  return roomFrameDistance == 0 && enabled && isConnected() &&
         roomFrameGeneration == generation;
}

size_t TcpSerialInterface::checkRecvFrame(uint8_t dest[]) {
  if (!enabled || !isConnected()) return 0;

  if (count > 0) {
    Frame& frame = queue[head];
    const int written = sendBytes(frame.bytes + sent, frame.length - sent);
    if (written < 0) {
      stopClient();
      resetSession();
      return 0;
    }
    sent += written;
    if (sent == frame.length) {
      head = (head + 1) % QueueSize;
      --count;
      sent = 0;
      if (roomFrameDistance > 0) --roomFrameDistance;
    }
    // Keep space for a command response when the peer is applying backpressure.
    if (isWriteBusy()) return 0;
  }

  constexpr size_t ReadBudget = HeaderSize + MAX_FRAME_SIZE;
  for (size_t i = 0; i < ReadBudget && available() > 0; ++i) {
    const int byte = read();
    if (byte < 0) break;
    switch (state) {
      case ReceiveState::Marker:
        if (byte == '<') state = ReceiveState::LengthLow;
        break;
      case ReceiveState::LengthLow:
        frameLength = byte;
        state = ReceiveState::LengthHigh;
        break;
      case ReceiveState::LengthHigh:
        frameLength |= static_cast<size_t>(byte) << 8;
        if (frameLength > MAX_FRAME_SIZE) {
          stopClient();
          resetSession();
          return 0;
        }
        receivedLength = 0;
        state = frameLength > 0 ? ReceiveState::Body : ReceiveState::Marker;
        break;
      case ReceiveState::Body:
        received[receivedLength++] = byte;
        if (receivedLength == frameLength) {
          memcpy(dest, received, receivedLength);
          state = ReceiveState::Marker;
          return receivedLength;
        }
        break;
    }
  }
  return 0;
}
