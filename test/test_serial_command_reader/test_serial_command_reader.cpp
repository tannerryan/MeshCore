#include <gtest/gtest.h>
#include <string>

#include "helpers/SerialCommandReader.h"

namespace {

/// Fragmented byte stream for serial command reader tests.
class Console : public Stream {
  std::string input;
  size_t position = 0;

public:
  std::string output;

  /// Queue incoming bytes for a simulated companion session.
  void receive(const std::string& fragment) { input += fragment; }

  /// Return unread bytes from the simulated input stream.
  int available() override { return static_cast<int>(input.size() - position); }

  /// Read one byte from the simulated input stream.
  int read() override {
    return position < input.size() ? static_cast<unsigned char>(input[position++]) : -1;
  }

  /// Write bytes to the simulated output stream.
  size_t write(uint8_t byte) override {
    output += static_cast<char>(byte);
    return 1;
  }
};

/// Verify serial command reader reads fragmented lines with one caller buffer.
TEST(SerialCommandReader, ReadsFragmentedLinesWithOneCallerBuffer) {
  Console console;
  SerialCommandReader reader;
  char line[16] = {};

  console.receive("get ");
  EXPECT_FALSE(reader.read(console, line));
  console.receive("radio");
  EXPECT_FALSE(reader.read(console, line));
  console.receive("\r");
  ASSERT_TRUE(reader.read(console, line));
  EXPECT_STREQ(line, "get radio");

  console.receive("\n\rver\nboard\r");
  ASSERT_TRUE(reader.read(console, line));
  EXPECT_STREQ(line, "ver");
  ASSERT_TRUE(reader.read(console, line));
  EXPECT_STREQ(line, "board");
  EXPECT_FALSE(reader.read(console, line));
  EXPECT_TRUE(console.output.empty());
}

/// Verify serial command reader discards overlong line and reads next command.
TEST(SerialCommandReader, DiscardsOverlongLineAndReadsNextCommand) {
  Console console;
  SerialCommandReader reader;
  char line[8] = {};

  console.receive(std::string(75, 'x'));
  EXPECT_FALSE(reader.read(console, line));
  EXPECT_EQ(console.available(), 11);
  EXPECT_FALSE(reader.read(console, line));
  EXPECT_TRUE(console.output.empty());

  console.receive("\r\nboard\n");
  ASSERT_TRUE(reader.read(console, line));
  EXPECT_STREQ(line, "board");
  EXPECT_EQ(console.output, "Command too long or invalid\r\n");
  EXPECT_FALSE(reader.read(console, line));
}

/// Invalidate a region import before returning its blank terminator in the same poll.
TEST(SerialCommandReader, ReportsDiscardBeforeRegionImportEnds) {
  Console console;
  SerialCommandReader reader;
  char line[16] = {};
  static bool discarded;
  auto onDiscard = [] { discarded = true; };

  for (const auto& invalid : {std::string(16, 'x'), std::string(" bad\tname")}) {
    discarded = false;
    console.receive(" North\r\n" + invalid + "\r\n\r\n");
    ASSERT_TRUE(reader.read(console, line, true, onDiscard));
    EXPECT_STREQ(line, " North");
    EXPECT_FALSE(discarded);
    ASSERT_TRUE(reader.read(console, line, true, onDiscard));
    EXPECT_TRUE(discarded);
    EXPECT_STREQ(line, "");
    EXPECT_FALSE(reader.read(console, line, true, onDiscard));
  }
}

/// Verify serial command reader accepts line filling the buffer before terminator.
TEST(SerialCommandReader, AcceptsLineFillingTheBufferBeforeTerminator) {
  Console console;
  SerialCommandReader reader;
  char line[8] = {};

  console.receive("1234567\n");
  ASSERT_TRUE(reader.read(console, line));
  EXPECT_STREQ(line, "1234567");
  EXPECT_TRUE(console.output.empty());
}

/// Verify serial command reader emits one blank line for region import with cr lf.
TEST(SerialCommandReader, EmitsOneBlankLineForRegionImportWithCrLf) {
  Console console;
  SerialCommandReader reader;
  char line[16] = {};

  console.receive("  example\r");
  ASSERT_TRUE(reader.read(console, line, true));
  EXPECT_STREQ(line, "  example");
  console.receive("\n");
  EXPECT_FALSE(reader.read(console, line, true));
  console.receive("\r\n");
  ASSERT_TRUE(reader.read(console, line, true));
  EXPECT_STREQ(line, "");
  EXPECT_FALSE(reader.read(console, line, true));
}

} // namespace

/// Run fragmented, oversized and blank command checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
