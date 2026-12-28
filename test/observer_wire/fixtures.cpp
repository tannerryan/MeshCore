#include <helpers/observer/ObserverWire.h>
#include <helpers/observer/ObserverTlsTime.h>
#include <Identity.h>
#include <Packet.h>
#include <helpers/AdvertDataHelpers.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

/// Deterministic byte source for observer signing fixtures.
class TestSeed : public mesh::RNG {
public:
  /// Set the deterministic seed sequence for observer fixtures.
  TestSeed(uint8_t first, uint8_t step) : first(first), step(step) {}
  /// Fill the test buffer with deterministic random bytes.
  void random(uint8_t* output, size_t length) override {
    for (size_t i = 0; i < length; ++i) output[i] = first + i * step;
  }

private:
  uint8_t first;
  uint8_t step;
};

/// Write one observer fixture record to standard output.
bool print(const char* value, int length) {
  if (length <= 0 || static_cast<size_t>(length) != strlen(value)) return false;
  puts(value);
  return true;
}

/// Build a signed advert packet from synthetic fixture data.
mesh::Packet makeAdvert(const mesh::LocalIdentity& sender, const uint8_t* data, size_t length) {
  constexpr uint8_t timestamp[] = {0x00, 0xF1, 0x53, 0x65};
  constexpr size_t signedPrefix = PUB_KEY_SIZE + sizeof(timestamp);
  constexpr size_t payloadPrefix = signedPrefix + SIGNATURE_SIZE;
  uint8_t message[signedPrefix + MAX_ADVERT_DATA_SIZE];
  memcpy(message, sender.pub_key, PUB_KEY_SIZE);
  memcpy(message + PUB_KEY_SIZE, timestamp, sizeof(timestamp));
  memcpy(message + signedPrefix, data, length);

  mesh::Packet packet;
  packet.header = (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
  packet.payload_len = payloadPrefix + length;
  memcpy(packet.payload, message, signedPrefix);
  sender.sign(packet.payload + signedPrefix, message, signedPrefix + length);
  memcpy(packet.payload + payloadPrefix, data, length);
  return packet;
}

/// Wrap a packet in observer receive metadata.
observer::Capture receivedAdvert(const mesh::Packet& packet) {
  observer::Capture capture{};
  capture.length = packet.writeTo(capture.bytes);
  capture.receivedAt = 3750;
  capture.snr = -3.25f;
  return capture;
}

/// Verify passive neighbor fields in generated observer output.
int checkNeighbors(const mesh::LocalIdentity& sender, const mesh::LocalIdentity& receiver,
                   const char* name, const char* key, uint64_t timestamp) {
  const uint8_t appData[] = {ADV_TYPE_REPEATER | ADV_NAME_MASK, 'R', 'P', 'T'};
  const mesh::Packet advert = makeAdvert(sender, appData, sizeof(appData));
  const observer::Capture received = receivedAdvert(advert);
  observer::Neighbor neighbor{};
  if (!observer::readNeighbor(received, receiver.pub_key, neighbor) || neighbor.snr != received.snr ||
      neighbor.heardAt != received.receivedAt || memcmp(neighbor.key, sender.pub_key, PUB_KEY_SIZE)) return 11;
  if (observer::readNeighbor(received, sender.pub_key, neighbor)) return 12;

  observer::Capture ignored = received;
  ignored.transmitted = true;
  if (observer::readNeighbor(ignored, receiver.pub_key, neighbor)) return 13;
  if (!observer::isSelfAdvert(ignored, sender.pub_key) || observer::isSelfAdvert(ignored, receiver.pub_key) ||
      observer::isSelfAdvert(received, sender.pub_key)) return 30;
  ignored = received;
  ignored.snr = NAN;
  if (observer::readNeighbor(ignored, receiver.pub_key, neighbor)) return 14;
  ignored = received;
  --ignored.length;
  if (observer::readNeighbor(ignored, receiver.pub_key, neighbor)) return 15;
  ignored = received;
  ignored.bytes[ignored.length - 1] = 'X';
  if (observer::readNeighbor(ignored, receiver.pub_key, neighbor)) return 16;

  mesh::Packet relayed = advert;
  relayed.setPathHashCount(1);
  relayed.path[0] = 0xAD;
  if (observer::readNeighbor(receivedAdvert(relayed), receiver.pub_key, neighbor)) return 17;
  ignored = receivedAdvert(relayed);
  ignored.transmitted = true;
  if (observer::isSelfAdvert(ignored, sender.pub_key)) return 31;

  mesh::Packet scoped = advert;
  scoped.header = (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT) | ROUTE_TYPE_TRANSPORT_FLOOD;
  scoped.transport_codes[0] = 0;
  scoped.transport_codes[1] = 0;
  if (observer::readNeighbor(receivedAdvert(scoped), receiver.pub_key, neighbor)) return 26;
  scoped.transport_codes[1] = 0x2712;
  if (!observer::readNeighbor(receivedAdvert(scoped), receiver.pub_key, neighbor)) return 27;

  const uint8_t otherRole[] = {ADV_TYPE_CHAT};
  if (observer::readNeighbor(receivedAdvert(makeAdvert(sender, otherRole, sizeof(otherRole))),
                             receiver.pub_key, neighbor)) return 18;
  const uint8_t incompleteLocation[] = {ADV_TYPE_REPEATER | ADV_LATLON_MASK};
  if (observer::readNeighbor(receivedAdvert(makeAdvert(sender, incompleteLocation, sizeof(incompleteLocation))),
                             receiver.pub_key, neighbor)) return 19;

  constexpr uint64_t monotonic = 5000;
  observer::NeighborSnapshot snapshot{};
  char json[observer::NeighborJsonSize];
  if (!print(json, observer::neighborsJson(snapshot, name, key, timestamp, monotonic, json, sizeof(json)))) return 20;

  observer::Neighbor older = neighbor;
  older.heardAt = 1000;
  observer::recordNeighbor(snapshot, older);
  observer::Neighbor concurrent{monotonic + 1, {}, 2.5f};
  memset(concurrent.key, 0x22, sizeof(concurrent.key));
  observer::recordNeighbor(snapshot, concurrent);
  observer::recordNeighbor(snapshot, neighbor);
  if (!print(json, observer::neighborsJson(snapshot, name, key, timestamp, monotonic, json, sizeof(json)))) return 21;

  snapshot = {};
  constexpr uint64_t longRunning = 50000;
  for (size_t i = 1; i <= observer::NeighborLimit + 1; ++i) {
    observer::Neighbor next{longRunning - i * 1000, {}, -12.5f};
    memset(next.key, i, sizeof(next.key));
    observer::recordNeighbor(snapshot, next);
    if (i == observer::NeighborLimit && snapshot.truncated) return 22;
  }
  if (!print(json, observer::neighborsJson(snapshot, name, key, timestamp, longRunning, json, sizeof(json)))) return 23;
  const size_t length = strlen(json);
  json[length] = 'X';
  if (observer::neighborsJson(snapshot, name, key, timestamp, longRunning, json, length) != 0 ||
      json[0] != '\0' || json[length] != 'X') return 24;
  if (observer::neighborsJson(snapshot, name, key, timestamp, longRunning, json, length + 1) !=
      static_cast<int>(length)) return 25;
  char escapedName[32];
  memset(escapedName, '"', sizeof(escapedName) - 1);
  escapedName[31] = 0;
  memset(snapshot.scopes, 'a', sizeof(snapshot.scopes) - 1);
  strcpy(snapshot.defaultScope, "*");
  if (!observer::neighborsJson(snapshot, escapedName, key, timestamp, 10000100000ULL, json, sizeof(json))) return 29;

  snapshot = {};
  observer::recordNeighbor(snapshot, older);
  observer::recordNeighbor(snapshot, concurrent);
  observer::expireNeighbors(snapshot, older.heardAt + 96 * 3600000ULL);
  if (snapshot.count != 1 || snapshot.entries[0].heardAt != concurrent.heardAt) return 32;
  observer::expireNeighbors(snapshot, concurrent.heardAt + 96 * 3600000ULL);
  if (snapshot.count != 0 || !observer::neighborsJson(snapshot, name, key, timestamp, monotonic,
                     json, sizeof(json)) || !strstr(json, "\"neighbors\":[]")) return 33;
  return 0;
}

}  // namespace

/// Emit deterministic observer wire fixture records.
int main() {
  /// Fixed date fields for observer status fixture output.
  struct Date { int year, mon, day, hour, min, sec; };
  const Date notBefore{2024, 1, 1, 0, 0, 0};
  const Date notAfter{2024, 3, 1, 0, 0, 0};
  using observer::CertificateTime;
  if (observer::certificateTime(0, notBefore, notAfter) != CertificateTime::NoClock ||
      observer::certificateTime(1704067199, notBefore, notAfter) != CertificateTime::Future ||
      observer::certificateTime(1704067200, notBefore, notAfter) != CertificateTime::Valid ||
      observer::certificateTime(1709251199, notBefore, notAfter) != CertificateTime::Valid ||
      observer::certificateTime(1709251200, notBefore, notAfter) != CertificateTime::Valid ||
      observer::certificateTime(1709251201, notBefore, notAfter) != CertificateTime::Expired) return 28;

  char token[observer::TokenSize];
  TestSeed minimalSeed(0x01, 0x01);
  mesh::LocalIdentity minimal(&minimalSeed);
  if (!observer::authToken(minimal, "mqtt-us-v1.letsmesh.net", nullptr, nullptr,
                           1700000000, 0, token, nullptr)) return 1;
  puts(token);

  TestSeed allClaimsSeed(0x42, 0x03);
  mesh::LocalIdentity allClaims(&allClaimsSeed);
  if (!observer::authToken(allClaims, "mqtt-eu-v1.letsmesh.net",
                           "8F1C2B3A4D5E6F708192A3B4C5D6E7F80918273645546372819AABBCCDDEEFF0",
                           "observer.operator@example.org", 1762800000, 86400, token,
                           "meshcore-observer/v1.18.0.9")) return 2;
  puts(token);
  if (observer::authToken(allClaims, "", nullptr, nullptr, 1700000000, 86400, token) || token[0]) return 3;
  if (!observer::authToken(minimal, "broker.test", nullptr, nullptr, 1700000000, 86400, token)) return 32;
  puts(token);

  constexpr uint64_t timestamp = 1700000000123;
  const char name[] = "Mesh \"site\" \\ \n caf\xC3\xA9\x01";
  const char key[] = "79B5562E8FE654F94078B112E8A98BA7901F853AE695BED7E0E3910BAD049664";
  observer::Capture packet{};
  // Transport direct ACK, two two-byte hops, and a four-byte payload.
  const uint8_t raw[] = {0x0F, 0x34, 0x12, 0x78, 0x56, 0x42, 0xAB, 0xCD, 0x01, 0xEF,
                         0x9A, 0xB2, 0xC3, 0xD4};
  packet.length = sizeof(raw);
  memcpy(packet.bytes, raw, sizeof(raw));
  packet.snr = 12.5;
  packet.rssi = -65;
  packet.score = 0.234;
  packet.profile = {910.525f, 62.5f, 7, 5, 22};
  char json[observer::JsonSize];
  if (!print(json, observer::packetJson(packet, name, key, timestamp, false, json, sizeof(json)))) return 4;

  packet.transmitted = true;
  if (!print(json, observer::packetJson(packet, name, key, timestamp, false, json, sizeof(json)))) return 5;
  if (!print(json, observer::packetJson(packet, name, key, timestamp, true, json, sizeof(json)))) return 6;

  observer::NodeStatus status{};
  status.uptime = 42;
  status.received = 7;
  status.sent = 4;
  status.errors = 8;
  status.txAirSecs = 12;
  status.rxAirSecs = 34;
  status.receiveErrors = 5;
  status.noiseFloor = -119;
  status.heap = 50000;
  status.minHeap = 30000;
  status.largest = 19000;
  status.queued = 2;
  status.slotsUp = 1;
  status.slotsTotal = 2;
  status.failures = 4;
  status.outageSecs = 90;
  status.resetReason = "poweron";
  if (!print(json, observer::statusJson(name, key, "800.125,62.5,7,5",
                                        timestamp, true, true, status, json, sizeof(json)))) return 7;
  if (!print(json, observer::statusJson(name, key, "800.125,62.5,7,5",
                                        timestamp, false, false, status, json, sizeof(json)))) return 8;

  // Every output size shorter than the complete document fails cleanly.
  const size_t length = strlen(json);
  for (size_t size = 1; size <= length; ++size) {
    memset(json, 'X', sizeof(json));
    if (observer::statusJson(name, key, "800.125,62.5,7,5", timestamp,
                             false, false, status, json, size) != 0 ||
        json[0] != '\0' || json[size] != 'X') return 9;
  }
  if (observer::statusJson(name, key, "800.125,62.5,7,5", timestamp,
                           false, false, status, json, length + 1) != static_cast<int>(length)) return 10;
  status.failures = 0;
  status.outageSecs = -1;
  if (!observer::statusJson(name, key, "800.125000,62.5,7,5", timestamp,
                            true, true, status, json, observer::StatusJsonSize) ||
      strstr(json, "mqtt_outage_secs") || strstr(json, "mqtt_connect_failures")) return 30;
  char audience[96], owner[65], email[65];
  memset(audience, '"', 95);
  memset(owner, 'A', 64);
  memset(email, '"', 64);
  audience[95] = owner[64] = email[64] = 0;
  if (!observer::authToken(allClaims, audience, owner, email, 1762800000, 86400, token)) return 31;
  return checkNeighbors(minimal, allClaims, name, key, timestamp);
}
