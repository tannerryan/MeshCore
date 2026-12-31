#pragma once

#include <MeshCore.h>

namespace mesh {

// Packet::header values
#define PH_ROUTE_MASK     0x03   // 2-bits
#define PH_TYPE_SHIFT        2
#define PH_TYPE_MASK      0x0F   // 4-bits
#define PH_VER_SHIFT         6
#define PH_VER_MASK       0x03   // 2-bits

#define ROUTE_TYPE_TRANSPORT_FLOOD   0x00    // flood mode + transport codes
#define ROUTE_TYPE_FLOOD             0x01    // flood mode, needs 'path' to be built up (max 64 bytes)
#define ROUTE_TYPE_DIRECT            0x02    // direct route, 'path' is supplied
#define ROUTE_TYPE_TRANSPORT_DIRECT  0x03    // direct route + transport codes

#define PAYLOAD_TYPE_REQ         0x00    // request (prefixed with dest/src hashes, MAC) (enc data: timestamp, blob)
#define PAYLOAD_TYPE_RESPONSE    0x01    // response to REQ or ANON_REQ (prefixed with dest/src hashes, MAC) (enc data: timestamp, blob)
#define PAYLOAD_TYPE_TXT_MSG     0x02    // a plain text message (prefixed with dest/src hashes, MAC) (enc data: timestamp, text)
#define PAYLOAD_TYPE_ACK         0x03    // a simple ack
#define PAYLOAD_TYPE_ADVERT      0x04    // a node advertising its Identity
#define PAYLOAD_TYPE_GRP_TXT     0x05    // an (unverified) group text message (prefixed with channel hash, MAC) (enc data: timestamp, "name: msg")
#define PAYLOAD_TYPE_GRP_DATA    0x06    // an (unverified) group datagram (prefixed with channel hash, MAC) (enc data: data_type(uint16), data_len, blob)
#define PAYLOAD_TYPE_ANON_REQ    0x07    // generic request (prefixed with dest_hash, ephemeral pub_key, MAC) (enc data: ...)
#define PAYLOAD_TYPE_PATH        0x08    // returned path (prefixed with dest/src hashes, MAC) (enc data: path, extra)
#define PAYLOAD_TYPE_TRACE       0x09    // trace a path, collecting SNR for each hop
#define PAYLOAD_TYPE_MULTIPART   0x0A    // packet is one of a set of packets
#define PAYLOAD_TYPE_CONTROL     0x0B    // a control/discovery packet
//...
#define PAYLOAD_TYPE_RAW_CUSTOM   0x0F    // custom packet as raw bytes, for applications with custom encryption, payloads, etc

#define PAYLOAD_VER_1       0x00   // 1-byte src/dest hashes, 2-byte MAC
#define PAYLOAD_VER_2       0x01   // Reserved protocol version.
#define PAYLOAD_VER_3       0x02   // Reserved protocol version.
#define PAYLOAD_VER_4       0x03   // Reserved protocol version.

/// A mesh packet with a bounded path and payload in wire-format fields.
class Packet {
  /// Decode a host or RF frame. Failed decoding does not promise unchanged fields.
  bool decode(const uint8_t src[], size_t len, bool from_radio);

public:
  /// Check the existing data-block layout before forwarding a known payload.
  bool hasValidRelayLayout() const;
  static constexpr uint8_t MAX_PATH_HASH_COUNT = 63;

  /// Initialize an empty header, path and payload.
  Packet();

  uint8_t header;
  uint8_t _ackSource : 4;  ///< Original type of a queued relay ACK, zero otherwise.
  uint8_t _ackSlot : 4;    ///< Offset in the sequence of optional and ordinary ACKs.
  uint16_t payload_len, path_len;
  uint16_t transport_codes[2];
  uint8_t path[MAX_PATH_SIZE];
  uint8_t payload[MAX_PACKET_PAYLOAD];
  int8_t _snr;
  bool _localOnly = false;  ///< Receive metadata that is never serialized.

  /// Hash the payload type and bytes into a MAX_HASH_SIZE-byte buffer.
  /// TRACE packets also include path_len in this hash.
  void calculatePacketHash(uint8_t* dest_hash) const;

  /// Return one of the ROUTE_TYPE values encoded in header.
  uint8_t getRouteType() const { return header & PH_ROUTE_MASK; }

  /// Return whether this packet uses flood routing.
  bool isRouteFlood() const { return getRouteType() == ROUTE_TYPE_FLOOD || getRouteType() == ROUTE_TYPE_TRANSPORT_FLOOD; }
  /// Return whether this packet carries a direct route.
  bool isRouteDirect() const { return getRouteType() == ROUTE_TYPE_DIRECT || getRouteType() == ROUTE_TYPE_TRANSPORT_DIRECT; }

  /// Return whether two transport codes precede the path on the wire.
  bool hasTransportCodes() const { return getRouteType() == ROUTE_TYPE_TRANSPORT_FLOOD || getRouteType() == ROUTE_TYPE_TRANSPORT_DIRECT; }

  /// Return one of the PAYLOAD_TYPE values encoded in header.
  uint8_t getPayloadType() const { return (header >> PH_TYPE_SHIFT) & PH_TYPE_MASK; }

  /// Return one of the PAYLOAD_VER values encoded in header.
  uint8_t getPayloadVer() const { return (header >> PH_VER_SHIFT) & PH_VER_MASK; }

  /// Return encoded bytes per hop, including the reserved fourth mode.
  uint8_t getPathHashSize() const { return (path_len >> 6) + 1; }
  /// Return the six-bit hop count encoded in path_len.
  uint8_t getPathHashCount() const { return path_len & MAX_PATH_HASH_COUNT; }
  /// Return encoded path bytes. Validate path_len before using the value.
  uint8_t getPathByteLen() const { return getPathByteLen(path_len); }
  /// Compute encoded path bytes from the packed path length.
  static uint8_t getPathByteLen(uint8_t path_len) { return (path_len & MAX_PATH_HASH_COUNT) * ((path_len >> 6) + 1); }
  /// Replace the six-bit hop count, retaining the encoded hash width.
  void setPathHashCount(uint8_t n) { path_len = (path_len & ~MAX_PATH_HASH_COUNT) | (n & MAX_PATH_HASH_COUNT); }
  /// Pack bytes per hop (1 to 3) and the six-bit hop count. The caller validates inputs.
  void setPathHashSizeAndCount(uint8_t sz, uint8_t n) { path_len = ((sz - 1) << 6) | (n & MAX_PATH_HASH_COUNT); }

  /// Copy a path and return the original packed length. This does not report copy failure.
  static uint8_t copyPath(uint8_t* dest, const uint8_t* src, uint8_t path_len);
  /// Copy path bytes and return the byte count, or zero if the path exceeds MAX_PATH_SIZE.
  static size_t writePath(uint8_t* dest, const uint8_t* src, uint8_t path_len);
  /// Reject the reserved width and paths longer than MAX_PATH_SIZE bytes.
  static bool isValidPathLen(uint8_t path_len);

  /// Mark this in-memory packet so forwarding code will not retransmit it.
  void markDoNotRetransmit() { header = 0xFF; }
  /// Return whether this packet has the in-memory no-retransmit marker.
  bool isMarkedDoNotRetransmit() const { return header == 0xFF; }

  /// Return received signal-to-noise ratio in dB.
  float getSNR() const { return ((float)_snr) / 4.0f; }

  /// Return the encoded frame length in bytes for current fields.
  int getRawLength() const;

  /// Write to a caller-owned buffer of at least getRawLength() bytes.
  /// Return written bytes, or zero for invalid fields or a null buffer.
  uint8_t writeTo(uint8_t dest[]) const;

  /// Decode a host blob. Reject an empty payload or invalid framing.
  bool readFrom(const uint8_t src[], size_t len);

  /// Decode RF framing. Permit an empty payload and require a supported version.
  bool readFromRadio(const uint8_t src[], size_t len);
};

}
