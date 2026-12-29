#include <algorithm>
#include <array>
#include <cstring>

#include <gtest/gtest.h>

#include "Packet.h"
#include "helpers/AdvertDataHelpers.h"
#include "../../examples/simple_secure_chat/TerminalFlood.h"

namespace {

/// Captures requested flood path width and delay for framing assertions.
struct FloodCapture {
  std::array<uint8_t, MAX_TRANS_UNIT> bytes{};
  uint8_t length = 0;
  uint32_t delay = 0;

  /// Record a flood call with its selected path width.
  void sendFlood(mesh::Packet* packet, uint32_t delay_millis, uint8_t path_hash_size) {
    delay = delay_millis;
    packet->header = (packet->header & ~PH_ROUTE_MASK) | ROUTE_TYPE_FLOOD;
    packet->setPathHashSizeAndCount(path_hash_size, 0);
    length = packet->writeTo(bytes.data());
  }
};

/// Verify packet framing terminal origin flood serializes two byte width for every applicable type.
TEST(PacketFraming, TerminalOriginFloodSerializesTwoByteWidthForEveryApplicableType) {
  for (uint8_t type : {PAYLOAD_TYPE_REQ, PAYLOAD_TYPE_RESPONSE, PAYLOAD_TYPE_TXT_MSG,
                       PAYLOAD_TYPE_ACK, PAYLOAD_TYPE_ADVERT, PAYLOAD_TYPE_GRP_TXT,
                       PAYLOAD_TYPE_GRP_DATA, PAYLOAD_TYPE_ANON_REQ, PAYLOAD_TYPE_PATH,
                       PAYLOAD_TYPE_MULTIPART, PAYLOAD_TYPE_CONTROL}) {
    mesh::Packet packet;
    packet.header = type << PH_TYPE_SHIFT;
    packet.payload_len = 4;
    std::memcpy(packet.payload, "\x11\x22\x33\x44", 4);

    FloodCapture capture;
    terminal_chat::sendOriginFlood(capture, &packet, 200);
    ASSERT_EQ(capture.length, 6) << "type=" << unsigned(type);
    EXPECT_EQ(capture.delay, 200U);
    EXPECT_EQ(capture.bytes[0], (type << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD);
    EXPECT_EQ(capture.bytes[1], 0x40);  // mode 1, zero hops
    EXPECT_EQ(std::memcmp(capture.bytes.data() + 2, "\x11\x22\x33\x44", 4), 0);

    mesh::Packet peer;
    ASSERT_TRUE(peer.readFromRadio(capture.bytes.data(), capture.length));
    EXPECT_EQ(peer.getPathHashSize(), 2);
    EXPECT_EQ(peer.getPayloadType(), type);
  }
}

/// Verify packet framing explicit origin widths serialize for every applicable type.
TEST(PacketFraming, ExplicitOriginWidthsSerializeForEveryApplicableType) {
  for (uint8_t mode = 0; mode <= 2; ++mode) {
    for (uint8_t type : {PAYLOAD_TYPE_REQ, PAYLOAD_TYPE_RESPONSE, PAYLOAD_TYPE_TXT_MSG,
                         PAYLOAD_TYPE_ACK, PAYLOAD_TYPE_ADVERT, PAYLOAD_TYPE_GRP_TXT,
                         PAYLOAD_TYPE_GRP_DATA, PAYLOAD_TYPE_ANON_REQ, PAYLOAD_TYPE_PATH,
                         PAYLOAD_TYPE_MULTIPART, PAYLOAD_TYPE_CONTROL, PAYLOAD_TYPE_RAW_CUSTOM}) {
      mesh::Packet packet;
      packet.header = (type << PH_TYPE_SHIFT) | ROUTE_TYPE_TRANSPORT_FLOOD;
      packet.transport_codes[0] = 0x1234;
      packet.transport_codes[1] = 0x5678;
      packet.setPathHashSizeAndCount(mode + 1, 0);
      packet.payload_len = 4;
      std::memcpy(packet.payload, "\x11\x22\x33\x44", 4);

      std::array<uint8_t, MAX_TRANS_UNIT> wire{};
      ASSERT_EQ(packet.writeTo(wire.data()), 10);
      EXPECT_EQ(wire[5], mode << 6);
      EXPECT_EQ(std::memcmp(wire.data() + 6, "\x11\x22\x33\x44", 4), 0);

      mesh::Packet peer;
      ASSERT_TRUE(peer.readFromRadio(wire.data(), 10));
      EXPECT_EQ(peer.getPathHashSize(), mode + 1);
      EXPECT_EQ(peer.getPayloadType(), type);
      EXPECT_EQ(peer.transport_codes[0], 0x1234);
      EXPECT_EQ(peer.transport_codes[1], 0x5678);
    }
  }
}

/// Verify packet framing round trips transport codes and largest two byte path.
TEST(PacketFraming, RoundTripsTransportCodesAndLargestTwoBytePath) {
  std::array<uint8_t, 6 + MAX_PATH_SIZE + MAX_PACKET_PAYLOAD> wire{};
  wire[0] = (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT) | ROUTE_TYPE_TRANSPORT_DIRECT;
  wire[1] = 0x12;
  wire[2] = 0x34;
  wire[3] = 0xAB;
  wire[4] = 0xCD;
  wire[5] = (1 << 6) | (MAX_PATH_SIZE / 2);
  for (size_t i = 6; i < wire.size(); ++i) wire[i] = static_cast<uint8_t>(i);

  mesh::Packet packet;
  ASSERT_TRUE(packet.readFromRadio(wire.data(), wire.size()));
  EXPECT_TRUE(packet.isRouteDirect());
  EXPECT_EQ(packet.getPathHashSize(), 2);
  EXPECT_EQ(packet.getPathByteLen(), MAX_PATH_SIZE);
  EXPECT_EQ(packet.payload_len, MAX_PACKET_PAYLOAD);
  EXPECT_EQ(packet.getRawLength(), wire.size());

  std::array<uint8_t, MAX_TRANS_UNIT> encoded{};
  ASSERT_EQ(packet.writeTo(encoded.data()), wire.size());
  EXPECT_EQ(std::memcmp(encoded.data(), wire.data(), wire.size()), 0);

  packet._snr = -32;  // A serial bridge can reuse a slot from an earlier RF reception.
  ASSERT_TRUE(packet.readFrom(encoded.data(), wire.size()));
  EXPECT_EQ(packet.getSNR(), 0.0f);
  EXPECT_EQ(packet.getPayloadType(), PAYLOAD_TYPE_RAW_CUSTOM);
}

/// Verify packet framing preserves all route forms and supported path lengths.
TEST(PacketFraming, PreservesAllRouteFormsAndSupportedPathLengths) {
  for (int route = 0; route <= 3; ++route) {
    const bool with_transport = route == 0 || route == 3;
    const size_t path_length_offset = with_transport ? 5 : 1;
    for (int hash_size = 1; hash_size <= 3; ++hash_size) {
      const int max_count = std::min(63, MAX_PATH_SIZE / hash_size);
      for (int count = 0; count <= max_count; ++count) {
        SCOPED_TRACE(testing::Message() << "route=" << route << ", width=" << hash_size << ", count=" << count);
        std::array<uint8_t, MAX_TRANS_UNIT> wire{};
        wire[0] = static_cast<uint8_t>(0x3c | route); // Version 1 custom data
        if (with_transport) {
          wire[1] = 0x12;
          wire[2] = 0x34;
          wire[3] = 0x56;
          wire[4] = 0x78;
        }
        wire[path_length_offset] = static_cast<uint8_t>(((hash_size - 1) << 6) | count);
        const size_t path_offset = path_length_offset + 1;
        const size_t length = path_offset + hash_size * count + 1;
        for (size_t i = path_offset; i < length; ++i) wire[i] = static_cast<uint8_t>(0x80 + i);

        mesh::Packet packet;
        ASSERT_TRUE(packet.readFromRadio(wire.data(), length));
        EXPECT_EQ(route, packet.getRouteType());
        EXPECT_EQ(with_transport, packet.hasTransportCodes());
        EXPECT_EQ(hash_size, packet.getPathHashSize());
        EXPECT_EQ(count, packet.getPathHashCount());
        EXPECT_EQ(1, packet.payload_len);
        EXPECT_EQ(length, packet.getRawLength());

        std::array<uint8_t, MAX_TRANS_UNIT> encoded{};
        ASSERT_EQ(length, packet.writeTo(encoded.data()));
        EXPECT_TRUE(std::equal(wire.begin(), wire.begin() + length, encoded.begin()));
      }
    }
  }
}

/// Verify packet framing radio accepts empty custom datagrams.
TEST(PacketFraming, RadioAcceptsEmptyCustomDatagrams) {
  const uint8_t wire[] = {(PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT, 0};
  mesh::Packet packet;
  ASSERT_TRUE(packet.readFromRadio(wire, sizeof(wire)));
  EXPECT_EQ(packet.payload_len, 0);
  EXPECT_EQ(packet.getPathByteLen(), 0);
  EXPECT_EQ(packet.transport_codes[0], 0);
  EXPECT_EQ(packet.transport_codes[1], 0);
  EXPECT_FALSE(packet.readFrom(wire, sizeof(wire)));
}

/// Verify packet framing blob can carry unknown version verbatim.
TEST(PacketFraming, BlobCanCarryUnknownVersionVerbatim) {
  const uint8_t wire[] = {
    (PAYLOAD_VER_2 << PH_VER_SHIFT) | (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT,
    0,
    0x41,
  };
  mesh::Packet packet;
  EXPECT_FALSE(packet.readFromRadio(wire, sizeof(wire)));
  ASSERT_TRUE(packet.readFrom(wire, sizeof(wire)));
  EXPECT_EQ(packet.getPayloadVer(), PAYLOAD_VER_2);

  uint8_t encoded[MAX_TRANS_UNIT];
  ASSERT_EQ(packet.writeTo(encoded), sizeof(wire));
  EXPECT_EQ(std::memcmp(encoded, wire, sizeof(wire)), 0);
}

/// Verify advert data round trips all fields.
TEST(AdvertData, RoundTripsAllFields) {
  AdvertDataBuilder builder(ADV_TYPE_REPEATER, "Hilltop", 30.25, -97.75);
  builder.setFeat1(0xABCD);
  builder.setFeat2(0x1234);

  uint8_t encoded[MAX_ADVERT_DATA_SIZE];
  const size_t len = builder.encodeTo(encoded);
  const AdvertDataParser advert(encoded, len);

  ASSERT_TRUE(advert.isValid());
  EXPECT_EQ(advert.getType(), ADV_TYPE_REPEATER);
  EXPECT_TRUE(advert.hasLatLon());
  EXPECT_EQ(advert.getIntLat(), 30'250'000);
  EXPECT_EQ(advert.getIntLon(), -97'750'000);
  EXPECT_EQ(advert.getFeat1(), 0xABCD);
  EXPECT_EQ(advert.getFeat2(), 0x1234);
  EXPECT_STREQ(advert.getName(), "Hilltop");
}

/// Verify advert data accepts smallest and largest advertisements.
TEST(AdvertData, AcceptsSmallestAndLargestAdvertisements) {
  const uint8_t minimal[] = {ADV_TYPE_CHAT};
  const AdvertDataParser anonymous(minimal, sizeof(minimal));
  ASSERT_TRUE(anonymous.isValid());
  EXPECT_FALSE(anonymous.hasName());
  EXPECT_FALSE(anonymous.hasLatLon());

  const char name[] = "1234567890123456789012345678901";
  AdvertDataBuilder builder(ADV_TYPE_CHAT, name);
  uint8_t encoded[MAX_ADVERT_DATA_SIZE];
  const size_t len = builder.encodeTo(encoded);
  ASSERT_EQ(len, MAX_ADVERT_DATA_SIZE);

  const AdvertDataParser named(encoded, len);
  ASSERT_TRUE(named.isValid());
  EXPECT_STREQ(named.getName(), name);
}

/// Verify advert data formats full signed timestamp difference range.
TEST(AdvertData, FormatsFullSignedTimestampDifferenceRange) {
  char reply[32];
  AdvertTimeHelper::formatRelativeTimeDiff(reply, sizeof(reply), INT32_MIN, false);
  EXPECT_STREQ(reply, "24855 days ago");
}

}  // namespace

/// Run RF framing and path width compatibility checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
