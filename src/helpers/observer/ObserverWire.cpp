#include "ObserverWire.h"

#include <Identity.h>
#include <Packet.h>
#include <helpers/AdvertDataHelpers.h>
#include <helpers/UTF8Helpers.h>
#include <mbedtls/base64.h>

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace observer {
namespace {

/// Bounded JSON writer that clears output on overflow.
class JsonBuffer {
public:
  /// Initialize an empty output string if storage is available.
  JsonBuffer(char* output, size_t capacity)
      : output(output), capacity(output ? capacity : 0) {
    if (this->capacity) output[0] = '\0';
  }

  /// Append a NUL-terminated fragment while preserving output bounds.
  void append(const char* text) {
    append(text, strlen(text));
  }

  /// Append a byte span while preserving output bounds.
  void append(const char* text, size_t length) {
    if (!fits(length)) return;
    memcpy(output + used, text, length);
    used += length;
    output[used] = '\0';
  }

  /// Append printf-formatted text while preserving output bounds.
  void format(const char* pattern, ...) __attribute__((format(printf, 2, 3))) {
    if (!fits(0)) return;
    va_list args;
    va_start(args, pattern);
    const int length = vsnprintf(output + used, capacity - used, pattern, args);
    va_end(args);
    if (length < 0) {
      failed = true;
    } else if (fits(static_cast<size_t>(length))) {
      used += length;
    }
  }

  /// Escape JSON text and replace invalid UTF-8 sequences.
  void quoted(const char* value) {
    append("\"");
    while (!failed && value && *value) {
      const auto byte = static_cast<uint8_t>(*value);
      if (byte == '"' || byte == '\\') {
        append("\\", 1);
        append(value++, 1);
      } else if (byte < 0x20) {
        switch (byte) {
          case '\b': append("\\b"); break;
          case '\f': append("\\f"); break;
          case '\n': append("\\n"); break;
          case '\r': append("\\r"); break;
          case '\t': append("\\t"); break;
          default: format("\\u%04x", static_cast<unsigned>(byte)); break;
        }
        ++value;
      } else if (byte < 0x80) {
        append(value++, 1);
      } else {
        const size_t width = byte < 0xE0 ? 2 : (byte < 0xF0 ? 3 : 4);
        const size_t valid = mesh::validUtf8PrefixLength(value, width);
        if (valid) {
          append(value, valid);
          value += valid;
        } else {
          append("\\ufffd");
          ++value;
        }
      }
    }
    append("\"");
  }

  /// Append exactly two hex digits per input byte.
  void hex(const uint8_t* data, size_t length, bool lowercase = false) {
    if (!fits(length * 2)) return;
    if (lowercase) {
      static constexpr char digits[] = "0123456789abcdef";
      for (size_t i = 0; i < length; ++i) {
        output[used + 2 * i] = digits[data[i] >> 4];
        output[used + 2 * i + 1] = digits[data[i] & 0x0F];
      }
      output[used + 2 * length] = '\0';
    } else {
      mesh::Utils::toHex(output + used, data, length);
    }
    used += length * 2;
  }

  /// Return written bytes or zero and clear output after any failure.
  int finish() {
    if (!failed && capacity) return static_cast<int>(used);
    if (capacity) output[0] = '\0';
    return 0;
  }

private:
  /// Reserve space for the fragment and the final NUL byte.
  bool fits(size_t length) {
    if (failed || length >= capacity - used) {
      failed = true;
      return false;
    }
    return true;
  }

  char* const output;
  const size_t capacity;
  size_t used = 0;
  bool failed = false;
};

/// UTC timestamp rendered in wire, date and time formats.
struct Timestamp {
  char utc[33];
  char date[11];
  char time[9];
};

/// Render Unix milliseconds into UTC fields, rejecting overflow and invalid time.
bool formatTimestamp(uint64_t milliseconds, Timestamp& timestamp) {
  const uint64_t wholeSeconds = milliseconds / 1000;
  const auto seconds = static_cast<time_t>(wholeSeconds);
  if (seconds < 0 || static_cast<uint64_t>(seconds) != wholeSeconds) return false;
  struct tm utc {};
  if (!gmtime_r(&seconds, &utc)) return false;
  char prefix[20];
  if (!strftime(prefix, sizeof(prefix), "%Y-%m-%dT%H:%M:%S", &utc) ||
      !strftime(timestamp.date, sizeof(timestamp.date), "%d/%m/%Y", &utc) ||
      !strftime(timestamp.time, sizeof(timestamp.time), "%H:%M:%S", &utc)) {
    return false;
  }
  const auto micros = static_cast<unsigned>(milliseconds % 1000) * 1000;
  return snprintf(timestamp.utc, sizeof(timestamp.utc), "%s.%06u+00:00", prefix, micros)
      == sizeof(timestamp.utc) - 1;
}

/// Begin a JSON record with origin name, full key and UTC timestamp.
void appendOrigin(JsonBuffer& out, const char* name, const char* key,
                  const Timestamp& timestamp) {
  out.append("{\"origin\":");
  out.quoted(name);
  out.append(",\"origin_id\":");
  out.quoted(key);
  out.format(",\"timestamp\":\"%s\"", timestamp.utc);
}

/// Append a nonempty named string claim to a JSON object.
void appendOptionalClaim(JsonBuffer& out, const char* claim, const char* value) {
  if (value && *value) {
    out.format(",\"%s\":", claim);
    out.quoted(value);
  }
}

}  // namespace

bool authToken(const mesh::LocalIdentity& identity, const char* audience,
               const char* owner, const char* email, uint64_t issuedAt,
               uint32_t lifetime, char (&token)[TokenSize], const char* client) {
  token[0] = '\0';
  if (!audience || !*audience || !issuedAt || issuedAt > UINT64_MAX - lifetime) return false;

  // These brokers use an Ed25519 header and a hex signature over header.payload.
  static constexpr char header[] = "eyJhbGciOiJFZDI1NTE5IiwidHlwIjoiSldUIn0.";
  constexpr size_t prefix = sizeof(header) - 1;
  constexpr size_t signatureChars = SIGNATURE_SIZE * 2;
  constexpr size_t encodedCapacity = TokenSize - prefix - 1 - signatureChars;
  char claims[(encodedCapacity - 1) / 4 * 3 + 1];
  JsonBuffer payload(claims, sizeof(claims));
  payload.append("{\"publicKey\":\"");
  payload.hex(identity.pub_key, PUB_KEY_SIZE);
  payload.append("\",\"aud\":");
  payload.quoted(audience);
  payload.format(",\"iat\":%" PRIu64, issuedAt);
  if (lifetime) payload.format(",\"exp\":%" PRIu64, issuedAt + lifetime);
  appendOptionalClaim(payload, "owner", owner);
  appendOptionalClaim(payload, "client", client);
  appendOptionalClaim(payload, "email", email);
  payload.append("}");
  const int claimsLength = payload.finish();
  if (!claimsLength) return false;

  char* encoded = token + prefix;
  size_t encodedLength = 0;
  if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(encoded), encodedCapacity,
                           &encodedLength, reinterpret_cast<const unsigned char*>(claims),
                           claimsLength) != 0) {
    return false;
  }
  for (size_t i = 0; i < encodedLength; ++i) {
    if (encoded[i] == '+') encoded[i] = '-';
    else if (encoded[i] == '/') encoded[i] = '_';
  }
  while (encodedLength && encoded[encodedLength - 1] == '=') --encodedLength;

  memcpy(token, header, prefix);
  const size_t signingLength = prefix + encodedLength;
  uint8_t signature[SIGNATURE_SIZE];
  identity.sign(signature, reinterpret_cast<const uint8_t*>(token), signingLength);
  token[signingLength] = '.';
  mesh::Utils::toHex(token + signingLength + 1, signature, sizeof(signature));
  return true;
}

int packetJson(const Capture& capture, const char* name, const char* key,
               uint64_t timestampMs, bool rawOnly, char* json, size_t capacity) {
  JsonBuffer out(json, capacity);
  Timestamp timestamp;
  if (!capture.length || !formatTimestamp(timestampMs, timestamp)) return 0;

  if (rawOnly) {
    appendOrigin(out, name, key, timestamp);
    out.append(",\"type\":\"RAW\",\"data\":\"");
    out.hex(capture.bytes, capture.length);
    out.append("\"}");
    return out.finish();
  }

  mesh::Packet packet;
  if (!packet.readFromRadio(capture.bytes, capture.length)) return 0;
  uint8_t hash[MAX_HASH_SIZE];
  packet.calculatePacketHash(hash);

  appendOrigin(out, name, key, timestamp);
  out.format(",\"type\":\"PACKET\",\"direction\":\"%s\",\"time\":\"%s\",\"date\":\"%s\""
             ",\"len\":\"%u\",\"packet_type\":\"%u\",\"route\":\"%c\",\"payload_len\":\"%u\"",
             capture.transmitted ? "tx" : "rx", timestamp.time, timestamp.date,
             static_cast<unsigned>(capture.length), static_cast<unsigned>(packet.getPayloadType()),
             packet.isRouteDirect() ? 'D' : 'F', static_cast<unsigned>(packet.payload_len));
  out.append(",\"hash\":\"");
  out.hex(hash, sizeof(hash));
  out.append("\",\"raw\":\"");
  out.hex(capture.bytes, capture.length);
  out.append("\"");

  const auto& p = capture.profile;
  if (p.sf) out.format(",\"radio\":\"%.6f,%.1f,%u,%u\"", p.freq, p.bw, p.sf, p.cr);
  if (!capture.transmitted) {
    if (isfinite(capture.snr)) out.format(",\"SNR\":\"%.1f\"", capture.snr);
    // Convert only values in the physical operating range, and omit unknown readings.
    if (isfinite(capture.rssi) && capture.rssi >= -200 && capture.rssi <= 100) {
      out.format(",\"RSSI\":\"%d\"", static_cast<int>(capture.rssi));
    }
    if (isfinite(capture.score) && capture.score >= 0 && capture.score <= 1) {
      out.format(",\"score\":\"%d\"", static_cast<int>(capture.score * 1000));
    }
  }
  if (packet.isRouteDirect() && packet.getPathHashCount()) {
    out.append(",\"path\":[");
    const auto width = packet.getPathHashSize();
    for (uint8_t i = 0; i < packet.getPathHashCount(); ++i) {
      out.append(i == 0 ? "\"" : ",\"");
      out.hex(packet.path + i * width, width, true);
      out.append("\"");
    }
    out.append("]");
  }
  out.append("}");
  return out.finish();
}

int statusJson(const char* name, const char* key,
               const char* radio, uint64_t timestampMs, bool online, bool repeating,
               const NodeStatus& status, char* json, size_t capacity) {
  JsonBuffer out(json, capacity);
  Timestamp timestamp;
  if (!formatTimestamp(timestampMs, timestamp)) return 0;

  appendOrigin(out, name, key, timestamp);
  out.format(",\"status\":\"%s\",\"model\":\"Elecrow ThinkNode M7\"", online ? "online" : "offline");
  out.append(",\"firmware_version\":");
  out.quoted(FIRMWARE_VERSION);
  out.append(",\"radio\":");
  out.quoted(radio);
  out.append(",\"client_version\":");
  out.quoted(ClientVersion);
  out.format(",\"repeat\":\"%s\"", repeating ? "on" : "off");
  if (online) {
    out.format(",\"stats\":{\"battery_mv\":%" PRIu32 ",\"uptime_secs\":%" PRIu32
               ",\"packets_sent\":%" PRIu32 ",\"packets_received\":%" PRIu32
               ",\"errors\":%" PRIu32 ",\"queue_len\":%" PRIu32 ",\"noise_floor\":%d"
               ",\"tx_air_secs\":%" PRIu32 ",\"rx_air_secs\":%" PRIu32 ",\"recv_errors\":%" PRIu32
               ",\"internal_heap\":%" PRIu32 ",\"heap_largest\":%" PRIu32 ",\"heap_min\":%" PRIu32,
               status.battery, status.uptime, status.sent, status.received, status.errors, status.queued,
               status.noiseFloor, status.txAirSecs, status.rxAirSecs, status.receiveErrors,
               status.heap, status.largest, status.minHeap);
    appendOptionalClaim(out, "reset_reason", status.resetReason);
    out.format(",\"mqtt_slots_up\":%" PRIu32 ",\"mqtt_slots_total\":%" PRIu32,
               status.slotsUp, status.slotsTotal);
    if (status.outageSecs >= 0) out.format(",\"mqtt_outage_secs\":%" PRId32, status.outageSecs);
    if (status.failures) out.format(",\"mqtt_connect_failures\":%" PRIu32, status.failures);
    out.append("}");
  }
  out.append("}");
  return out.finish();
}

bool readNeighbor(const Capture& capture, const uint8_t* localKey, Neighbor& neighbor) {
  constexpr size_t SignedPrefix = PUB_KEY_SIZE + sizeof(uint32_t);
  constexpr size_t AdvertPrefix = SignedPrefix + SIGNATURE_SIZE;
  mesh::Packet packet;
  if (capture.transmitted || !isfinite(capture.snr) ||
      !packet.readFromRadio(capture.bytes, capture.length) || packet.getPayloadType() != PAYLOAD_TYPE_ADVERT ||
      packet.getPathHashCount() != 0 || packet.payload_len <= AdvertPrefix ||
      packet.payload_len > AdvertPrefix + MAX_ADVERT_DATA_SIZE ||
      (packet.hasTransportCodes() && packet.transport_codes[0] == 0 && packet.transport_codes[1] == 0)) return false;

  const uint8_t* app = packet.payload + AdvertPrefix;
  const size_t appLength = packet.payload_len - AdvertPrefix;
  AdvertDataParser advert(app, appLength);
  const mesh::Identity sender(packet.payload);
  if (!advert.isValid() || advert.getType() != ADV_TYPE_REPEATER || sender.matches(localKey)) return false;

  uint8_t message[SignedPrefix + MAX_ADVERT_DATA_SIZE];
  memcpy(message, packet.payload, SignedPrefix);
  memcpy(message + SignedPrefix, app, appLength);
  if (!sender.verify(packet.payload + SignedPrefix, message, SignedPrefix + appLength)) return false;

  neighbor.heardAt = capture.receivedAt;
  neighbor.snr = capture.snr;
  memcpy(neighbor.key, sender.pub_key, sizeof(neighbor.key));
  return true;
}

bool isSelfAdvert(const Capture& capture, const uint8_t* localKey) {
  if (!capture.transmitted) return false;
  mesh::Packet packet;
  return packet.readFromRadio(capture.bytes, capture.length) && packet.getPayloadType() == PAYLOAD_TYPE_ADVERT &&
      packet.getPathHashCount() == 0 && packet.payload_len > PUB_KEY_SIZE + sizeof(uint32_t) + SIGNATURE_SIZE &&
      memcmp(packet.payload, localKey, PUB_KEY_SIZE) == 0;
}

void expireNeighbors(NeighborSnapshot& snapshot, uint64_t now) {
  constexpr uint64_t MaxAgeMs = 96 * 3600000ULL;
  while (snapshot.count && now >= snapshot.entries[snapshot.count - 1].heardAt &&
         now - snapshot.entries[snapshot.count - 1].heardAt >= MaxAgeMs) {
    --snapshot.count;
    snapshot.truncated = false;
  }
}

void recordNeighbor(NeighborSnapshot& snapshot, const Neighbor& neighbor) {
  expireNeighbors(snapshot, neighbor.heardAt);
  size_t index = 0;
  for (; index < snapshot.count; ++index) {
    if (memcmp(snapshot.entries[index].key, neighbor.key, sizeof(neighbor.key)) == 0) break;
  }
  if (index == NeighborLimit) {
    --index;
    snapshot.truncated = true;
  } else if (index == snapshot.count) {
    ++snapshot.count;
  }
  memmove(snapshot.entries + 1, snapshot.entries, index * sizeof(Neighbor));
  snapshot.entries[0] = neighbor;
}

int neighborsJson(const NeighborSnapshot& snapshot, const char* name, const char* key,
                  uint64_t timestampMs, uint64_t monotonicMs, char* json, size_t capacity) {
  JsonBuffer out(json, capacity);
  Timestamp timestamp;
  if (!formatTimestamp(timestampMs, timestamp)) return 0;

  appendOrigin(out, name, key, timestamp);
  out.format(",\"total_neighbors\":%u,\"queried_neighbors\":0,\"truncated\":%s"
             ",\"self\":{\"scopes\":",
             static_cast<unsigned>(snapshot.count), snapshot.truncated ? "true" : "false");
  out.quoted(snapshot.scopes);
  out.append(",\"default_scope\":");
  out.quoted(snapshot.defaultScope);
  out.append("},\"neighbors\":[");
  for (size_t i = 0; i < snapshot.count && i < NeighborLimit; ++i) {
    const Neighbor& entry = snapshot.entries[i];
    if (i) out.append(",");
    out.append("{\"pubkey\":\"");
    out.hex(entry.key, sizeof(entry.key));
    out.format("\",\"snr\":%.2f,\"heard_secs_ago\":", entry.snr);
    if (entry.heardAt <= monotonicMs) out.format("%" PRIu64, (monotonicMs - entry.heardAt) / 1000);
    else out.append("null");
    out.append(",\"scopes\":\"\",\"status\":\"unqueried\"}");
  }
  out.append("]}");
  return out.finish();
}

}  // namespace observer
