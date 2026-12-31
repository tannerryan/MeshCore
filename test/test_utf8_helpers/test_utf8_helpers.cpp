#include <gtest/gtest.h>

#include <helpers/UTF8Helpers.h>
#include "../../examples/simple_room_server/RoomPost.h"

TEST(UTF8Helpers, KeepsCompleteNameWithinLimit) {
  const char* name = "Example RPT 🔋🇵🇱";

  EXPECT_EQ(24u, mesh::validUtf8PrefixLength(name, 24));
}

TEST(UTF8Helpers, StopsBeforeCodePointCrossingLimit) {
  const char* name = "Example RPT 🔋🇵🇱";

  EXPECT_EQ(20u, mesh::validUtf8PrefixLength(name, 23));
}

/// A length-delimited frame can end immediately after a complete code point.
TEST(UTF8Helpers, ReadsOnlyTheProvidedFrameBytes) {
  const char bytes[] = {'A', char(0xc3), char(0xa9)};
  EXPECT_EQ(3u, mesh::validUtf8PrefixLength(bytes, sizeof(bytes)));
  EXPECT_EQ(1u, mesh::validUtf8PrefixLength(bytes, sizeof(bytes) - 1));
}

/// Reject malformed and truncated UTF-8 sequences.
TEST(UTF8Helpers, RejectsMalformedAndTruncatedSequences) {
  const char overlong[] = {'A', static_cast<char>(0xC0), static_cast<char>(0xAF), 0};
  const char surrogate[] = {'A', static_cast<char>(0xED), static_cast<char>(0xA0), static_cast<char>(0x80), 0};
  const char out_of_range[] = {'A', static_cast<char>(0xF4), static_cast<char>(0x90), static_cast<char>(0x80), static_cast<char>(0x80), 0};
  const char truncated[] = {'A', static_cast<char>(0xF0), static_cast<char>(0x9F), 0};

  for (const char* s : {overlong, surrogate, out_of_range, truncated}) {
    EXPECT_FALSE(mesh::isValidUtf8TextAndPadding(reinterpret_cast<const uint8_t*>(s), strlen(s)));
  }
  uint8_t data[] = {'a', '\t', '\r', '\n', 0, 254, 0};
  EXPECT_TRUE(mesh::isValidUtf8TextAndPadding(data, sizeof(data)));
  for (int attempt : {3, 4, 255}) {
    data[5] = attempt;
    EXPECT_EQ(mesh::isValidUtf8TextAndPadding(data, sizeof(data)), attempt == 4);
  }
  EXPECT_EQ(1u, mesh::validUtf8PrefixLength(overlong, sizeof(overlong)));
  EXPECT_EQ(1u, mesh::validUtf8PrefixLength(surrogate, sizeof(surrogate)));
  EXPECT_EQ(1u, mesh::validUtf8PrefixLength(out_of_range, sizeof(out_of_range)));
  EXPECT_EQ(1u, mesh::validUtf8PrefixLength(truncated, sizeof(truncated)));
}

TEST(UTF8Helpers, RejectsUnexpectedContinuationByte) {
  const char invalid[] = {'A', static_cast<char>(0x80), 'B', 0};

  EXPECT_EQ(1u, mesh::validUtf8PrefixLength(invalid, sizeof(invalid)));
}

/// A room post may fill all 151 text bytes if the final UTF-8 character is complete.
TEST(UTF8Helpers, RoomPostFitsTheSignedPayloadInFull) {
  const std::string prefix(149, 'A');
  const std::string full = prefix + "é";
  EXPECT_TRUE(PostInfo::validText(full.c_str()));
  EXPECT_FALSE(PostInfo::validText((full + "B").c_str()));
  EXPECT_FALSE(PostInfo::validText((prefix + "\xc3").c_str()));
  EXPECT_FALSE(PostInfo::validText((prefix + "\xc0\x80").c_str()));
  EXPECT_FALSE(PostInfo::validText(""));
}

/// Run UTF-8 length and malformed input checks.
int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
