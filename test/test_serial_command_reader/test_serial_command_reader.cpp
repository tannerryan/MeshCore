#include <gtest/gtest.h>
#include <string>

#include "helpers/SerialCommandReader.h"

namespace {

class Console : public Stream {
  std::string input;
  size_t position = 0;

public:
  std::string output;

  void receive(const std::string& fragment) { input += fragment; }

  int available() override { return static_cast<int>(input.size() - position); }

  int read() override {
    return position < input.size() ? static_cast<unsigned char>(input[position++]) : -1;
  }

  size_t write(uint8_t byte) override {
    output += static_cast<char>(byte);
    return 1;
  }
};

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

TEST(SerialCommandReader, AcceptsLineFillingTheBufferBeforeTerminator) {
  Console console;
  SerialCommandReader reader;
  char line[8] = {};

  console.receive("1234567\n");
  ASSERT_TRUE(reader.read(console, line));
  EXPECT_STREQ(line, "1234567");
  EXPECT_TRUE(console.output.empty());
}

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

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
