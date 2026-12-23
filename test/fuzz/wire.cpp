#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "Packet.h"
#include "helpers/AdvertDataHelpers.h"

namespace {

/// Bounded byte reader for fuzz inputs.
struct Input {
  const uint8_t* bytes;
  size_t remaining;

  /// Consume one fuzz byte or return zero at end of input.
  uint8_t take() {
    if (remaining == 0) return 0;
    --remaining;
    return *bytes++;
  }

  /// Consume two fuzz bytes as a little-endian value.
  uint16_t word() {
    const uint16_t high = take();
    return (high << 8) | take();
  }
};

/// Exercise packet parsing and serialization on fuzz bytes.
void check_packet(Input input) {
  mesh::Packet original;
  const uint8_t route = input.take() % 4;
  const int width = 1 + input.take() % 3;
  const int max_count = std::min(63, MAX_PATH_SIZE / width);
  const int count = input.take() % (max_count + 1);
  const size_t payload_size = input.take() % (MAX_PACKET_PAYLOAD + 1);
  const uint8_t cut_selector = input.take();

  original.header = (PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT) | route;
  original.setPathHashSizeAndCount(width, count);
  original.transport_codes[0] = input.word();
  original.transport_codes[1] = input.word();
  original.payload_len = payload_size;
  for (int i = 0; i < width * count; ++i) original.path[i] = input.take();
  for (size_t i = 0; i < payload_size; ++i) original.payload[i] = input.take();

  const bool transport = route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT;
  const size_t minimum_size = 2 + (transport ? 4 : 0) + width * count;
  std::array<uint8_t, MAX_TRANS_UNIT> wire{};
  const size_t size = original.writeTo(wire.data());
  assert(size == minimum_size + payload_size);

  mesh::Packet decoded;
  assert(decoded.readFromRadio(wire.data(), size));
  assert(decoded.getRouteType() == route);
  assert(decoded.getPathHashSize() == width && decoded.getPathHashCount() == count);
  assert(decoded.payload_len == payload_size && decoded.getRawLength() == size);
  std::array<uint8_t, MAX_TRANS_UNIT> encoded{};
  assert(decoded.writeTo(encoded.data()) == size);
  assert(std::equal(wire.begin(), wire.begin() + size, encoded.begin()));

  const size_t cut = cut_selector % (size + 1);
  const std::vector<uint8_t> prefix(wire.begin(), wire.begin() + cut);
  assert(decoded.readFromRadio(prefix.data(), prefix.size()) == (cut >= minimum_size));
  assert(decoded.readFrom(prefix.data(), prefix.size()) == (cut > minimum_size));
}

/// Exercise advert parsing on fuzz bytes.
void check_advert(Input input) {
  static constexpr std::array<std::string_view, 4> code_points = {"a", "é", "雪", "🌲"};
  const uint8_t type = input.take() % (ADV_TYPE_SENSOR + 1);
  const uint8_t flags = input.take();
  const bool location = flags & 1;
  const uint16_t feature1 = flags & 2 ? 1 + input.word() % UINT16_MAX : 0;
  const uint16_t feature2 = flags & 4 ? 1 + input.word() % UINT16_MAX : 0;
  const int latitude = (input.take() % 121) - 60;
  const int longitude = static_cast<int>(input.take()) - 128;
  const uint8_t cut_selector = input.take();
  const size_t minimum_size = 1 + (location ? 8 : 0) + (feature1 ? 2 : 0) + (feature2 ? 2 : 0);

  std::string name;
  size_t expected_name_size = 0;
  const size_t count = input.take() % 24;
  for (size_t i = 0; i < count; ++i) {
    name += code_points[input.take() % code_points.size()];
    if (minimum_size + name.size() <= MAX_ADVERT_DATA_SIZE) expected_name_size = name.size();
  }

  auto builder = location ? AdvertDataBuilder(type, name.c_str(), latitude, longitude)
                          : AdvertDataBuilder(type, name.c_str());
  builder.setFeat1(feature1);
  builder.setFeat2(feature2);
  std::array<uint8_t, MAX_ADVERT_DATA_SIZE> wire{};
  const size_t size = builder.encodeTo(wire.data());
  assert(size == minimum_size + expected_name_size);

  const AdvertDataParser decoded(wire.data(), size);
  assert(decoded.isValid() && decoded.getType() == type);
  assert(decoded.getFeat1() == feature1 && decoded.getFeat2() == feature2);
  assert(decoded.hasLatLon() == location);
  if (location) {
    assert(decoded.getIntLat() == latitude * 1000000);
    assert(decoded.getIntLon() == longitude * 1000000);
  }
  assert(std::string_view(decoded.getName()) == std::string_view(name).substr(0, expected_name_size));

  const size_t cut = cut_selector % (size + 1);
  const std::vector<uint8_t> prefix(wire.begin(), wire.begin() + cut);
  const AdvertDataParser shortened(prefix.data(), prefix.size());
  assert(shortened.isValid() == (cut >= minimum_size));
}

} // namespace

/// Exercise production wire parsing with one bounded fuzz input.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  Input input{data, size};
  if (input.take() & 1) {
    check_advert(input);
  } else {
    check_packet(input);
  }
  return 0;
}
