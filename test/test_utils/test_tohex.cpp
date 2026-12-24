#include <gtest/gtest.h>
#include "Utils.h"
#include "helpers/TxtDataHelpers.h"

using namespace mesh;

#define HEX_BUFFER_SIZE(input) (sizeof(input) * 2 + 1)

/// Verify radio readback preserves fraction at sub ghz frequencies.
TEST(RadioReadback, PreservesFractionAtSubGhzFrequencies) {
    EXPECT_STREQ("800.5250244", StrHelper::ftoa(800.525f));
    EXPECT_STREQ("915.5", StrHelper::ftoa(915.5f));
    EXPECT_STREQ("-120.25", StrHelper::ftoa(-120.25f));
}

/// Verify utils to hex convert single byte.
TEST(UtilsToHex, ConvertSingleByte) {
    uint8_t input[] = {0xAB};
    char output[HEX_BUFFER_SIZE(input)];

    Utils::toHex(output, input, sizeof(input));

    EXPECT_STREQ("AB", output);
}

/// Verify utils to hex convert multiple bytes.
TEST(UtilsToHex, ConvertMultipleBytes) {
    uint8_t input[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    char output[HEX_BUFFER_SIZE(input)];

    Utils::toHex(output, input, sizeof(input));

    EXPECT_STREQ("0123456789ABCDEF", output);
}

/// Verify utils to hex convert zero byte.
TEST(UtilsToHex, ConvertZeroByte) {
    uint8_t input[] = {0x00};
    char output[HEX_BUFFER_SIZE(input)];

    Utils::toHex(output, input, sizeof(input));

    EXPECT_STREQ("00", output);
}

/// Verify utils to hex convert max byte.
TEST(UtilsToHex, ConvertMaxByte) {
    uint8_t input[] = {0xFF};
    char output[HEX_BUFFER_SIZE(input)];

    Utils::toHex(output, input, sizeof(input));

    EXPECT_STREQ("FF", output);
}

/// Verify utils to hex null terminates on empty input.
TEST(UtilsToHex, NullTerminatesOnEmptyInput) {
    uint8_t input[] = {0xAB};
    char output[] = "X";  // Pre-fill with X.

    Utils::toHex(output, input, 0);

    // Should just null-terminate at position 0
    EXPECT_EQ('\0', output[0]);
}

/// Run hexadecimal encoding and frequency formatting checks.
int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
