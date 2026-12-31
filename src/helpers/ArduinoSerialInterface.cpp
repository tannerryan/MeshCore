#include "ArduinoSerialInterface.h"

#define RECV_STATE_IDLE        0
#define RECV_STATE_HDR_FOUND   1
#define RECV_STATE_LEN1_FOUND  2
#define RECV_STATE_LEN2_FOUND  3

void ArduinoSerialInterface::enable() { 
  _isEnabled = true;
  _state = RECV_STATE_IDLE;
  roomFrameState = RoomFrameWrite::Refused;
}
void ArduinoSerialInterface::disable() {
  _isEnabled = false;
  pending = 0;
  roomFrameState = RoomFrameWrite::Refused;
}

bool ArduinoSerialInterface::isConnected() const { 
  return true;   // no way of knowing, so assume yes
}

bool ArduinoSerialInterface::isWriteBusy() const {
  return pending != 0;
}

size_t ArduinoSerialInterface::writeFrame(const uint8_t src[], size_t len) {
  if (!_isEnabled || pending || !len || len > MAX_FRAME_SIZE) return 0;

  tx_buf[0] = '>';
  tx_buf[1] = len & 0xFF;
  tx_buf[2] = len >> 8;
  memcpy(tx_buf + 3, src, len);
  sent = _serial->write(tx_buf, len + 3);
  if (!sent) return 0;

  // Once the header starts, this transport owns the unsent suffix.
  pending = len + 3 - sent;
  return len;
}

RoomFrameWrite ArduinoSerialInterface::writeRoomFrame(const uint8_t src[], size_t len) {
  if (roomFrameState == RoomFrameWrite::Pending || !len || writeFrame(src, len) != len) {
    return RoomFrameWrite::Refused;
  }
  roomFrameState = pending ? RoomFrameWrite::Pending : RoomFrameWrite::HandedOff;
  return roomFrameState;
}

bool ArduinoSerialInterface::roomFrameWritten() const {
  return _isEnabled && roomFrameState == RoomFrameWrite::HandedOff;
}

void ArduinoSerialInterface::loop() {
  if (pending) {
    const size_t written = _serial->write(tx_buf + sent, pending);
    sent += written;
    pending -= written;
    if (!pending && roomFrameState == RoomFrameWrite::Pending) roomFrameState = RoomFrameWrite::HandedOff;
  }
}

size_t ArduinoSerialInterface::checkRecvFrame(uint8_t dest[]) {
  loop();
  if (pending) return 0;
  while (_serial->available()) {
    int c = _serial->read();
    if (c < 0) break;

    switch (_state) {
      case RECV_STATE_IDLE:
        if (c == '<') {
          _state = RECV_STATE_HDR_FOUND;
        }
        break;
      case RECV_STATE_HDR_FOUND:
        _frame_len = (uint8_t)c;   // LSB
        _state = RECV_STATE_LEN1_FOUND;
        break;
      case RECV_STATE_LEN1_FOUND:
        _frame_len |= ((uint16_t)c) << 8;   // MSB
        rx_len = 0;
        _state = _frame_len > 0 ? RECV_STATE_LEN2_FOUND : RECV_STATE_IDLE;
        break;
      default:
        if (rx_len < MAX_FRAME_SIZE) {
          rx_buf[rx_len] = (uint8_t)c;   // rest of frame will be discarded if > MAX
        }
        rx_len++;
        if (rx_len >= _frame_len) {  // received a complete frame?
          _state = RECV_STATE_IDLE;
          if (_frame_len > MAX_FRAME_SIZE) break;
          memcpy(dest, rx_buf, _frame_len);
          return _frame_len;
        }
    }
  }
  return 0;
}
