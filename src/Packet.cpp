#include "Packet.h"
#include <string.h>
#include <SHA256.h>

namespace mesh {

Packet::Packet() {
  header = 0;
  _ackSource = _ackSlot = 0;
  path_len = 0;
  payload_len = 0;
}

bool Packet::isValidPathLen(uint8_t path_len) {
  return (path_len >> 6) != 3 && getPathByteLen(path_len) <= MAX_PATH_SIZE;
}

size_t Packet::writePath(uint8_t* dest, const uint8_t* src, uint8_t path_len) {
  size_t len = getPathByteLen(path_len);
  if (len > MAX_PATH_SIZE) {
    MESH_DEBUG_PRINTLN("Packet::copyPath, invalid path_len=%d", (uint32_t)path_len);
    return 0;   // Error
  }
  if (len > 0) memcpy(dest, src, len);
  return len;
}

uint8_t Packet::copyPath(uint8_t* dest, const uint8_t* src, uint8_t path_len) {
  writePath(dest, src, path_len);
  return path_len;
}

int Packet::getRawLength() const {
  return 2 + getPathByteLen() + payload_len + (hasTransportCodes() ? sizeof(transport_codes) : 0);
}

bool Packet::hasValidRelayLayout() const {
  size_t prefix;
  switch (getPayloadType()) {
    case PAYLOAD_TYPE_ACK: return payload_len >= 4;
    case PAYLOAD_TYPE_MULTIPART:
      return payload_len && ((payload[0] & 0x0F) != PAYLOAD_TYPE_ACK || payload_len >= 5);
    case PAYLOAD_TYPE_PATH:
    case PAYLOAD_TYPE_REQ:
    case PAYLOAD_TYPE_RESPONSE:
    case PAYLOAD_TYPE_TXT_MSG: prefix = 2; break;
    case PAYLOAD_TYPE_ANON_REQ: prefix = 1 + PUB_KEY_SIZE; break;
    case PAYLOAD_TYPE_GRP_DATA:
    case PAYLOAD_TYPE_GRP_TXT: prefix = 1; break;
    default: return true;
  }
  const int bytes = payload_len - static_cast<int>(prefix + CIPHER_MAC_SIZE);
  return bytes > 0 && bytes % CIPHER_BLOCK_SIZE == 0;
}

void Packet::calculatePacketHash(uint8_t* hash) const {
  SHA256 sha;
  uint8_t t = getPayloadType();
  sha.update(&t, 1);
  if (t == PAYLOAD_TYPE_TRACE) {
    sha.update(&path_len, sizeof(path_len));   // CAVEAT: TRACE packets can revisit same node on return path
  }
  sha.update(payload, payload_len);
  sha.finalize(hash, MAX_HASH_SIZE);
}

uint8_t Packet::writeTo(uint8_t dest[]) const {
  static_assert(2 + sizeof(transport_codes) + sizeof(path) + sizeof(payload) <= MAX_TRANS_UNIT,
                "Packet must fit in a radio frame");
  if (!dest || path_len > UINT8_MAX || !isValidPathLen(path_len) || payload_len > sizeof(payload)) return 0;

  uint8_t i = 0;
  dest[i++] = header;
  if (hasTransportCodes()) {
    memcpy(&dest[i], transport_codes, sizeof(transport_codes));
    i += sizeof(transport_codes);
  }
  dest[i++] = path_len;
  i += writePath(&dest[i], path, path_len);
  memcpy(&dest[i], payload, payload_len); i += payload_len;
  return i;
}

bool Packet::readFrom(const uint8_t src[], size_t len) {
  return decode(src, len, false);
}

bool Packet::readFromRadio(const uint8_t src[], size_t len) {
  return decode(src, len, true);
}

bool Packet::decode(const uint8_t src[], size_t len, bool from_radio) {
  _ackSource = _ackSlot = 0;
  _localOnly = false;
  _snr = 0;  // Only the radio receive path supplies a measurement.
  if (!src || len < 2 || len > MAX_TRANS_UNIT) return false;

  const uint8_t raw_header = src[0];
  const uint8_t route = raw_header & PH_ROUTE_MASK;
  const bool has_transport_codes = route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT;
  const size_t path_offset = 1 + (has_transport_codes ? sizeof(transport_codes) : 0);
  if (path_offset >= len) return false;
  if (from_radio && ((raw_header >> PH_VER_SHIFT) & PH_VER_MASK) > PAYLOAD_VER_1) return false;

  const uint8_t raw_path_len = src[path_offset];
  if (!isValidPathLen(raw_path_len)) return false;
  const size_t path_bytes = getPathByteLen(raw_path_len);
  const size_t payload_offset = path_offset + 1 + path_bytes;
  if (payload_offset > len) return false;

  const size_t payload_bytes = len - payload_offset;
  if (payload_bytes > sizeof(payload) || (!from_radio && payload_bytes == 0)) return false;

  header = raw_header;
  path_len = raw_path_len;
  payload_len = payload_bytes;
  if (has_transport_codes) {
    memcpy(transport_codes, &src[1], sizeof(transport_codes));
  } else {
    transport_codes[0] = transport_codes[1] = 0;
  }
  memcpy(path, &src[path_offset + 1], path_bytes);
  memcpy(payload, &src[payload_offset], payload_bytes);
  return true;
}

}
