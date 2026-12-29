#pragma once

#include <stddef.h>
#include <stdint.h>

#define TXT_TYPE_PLAIN          0      // a plain text message
#define TXT_TYPE_CLI_DATA       1      // a CLI command -or- reply
#define TXT_TYPE_SIGNED_PLAIN   2      // plain text, signed by sender
#define TXT_TYPE_CLI_COMMAND    3      // a CLI command (explictly)

// Longest plain text that fits in a companion receive frame.
#define MAX_TEXT_LEN 160

// Signed room pushes include a timestamp, flags and a four-byte author prefix.
constexpr size_t MAX_POST_TEXT_LEN = MAX_TEXT_LEN - 9;

#define DATA_TYPE_RESERVED      0x0000 // reserved for future use
#define DATA_TYPE_DEV           0xFFFF // developer namespace for experimenting with group/channel datagrams and building apps

/// Format a factory name within the node name field using four public key bytes.
void makeFactoryNodeName(char (&name)[32], const char* role, const uint8_t* publicKey);

/// Copy and format short text fields for mesh messages and commands.
class StrHelper {
public:
  /// Copy into a nonempty destination and terminate the text even when truncated.
  static void strncpy(char* dest, const char* src, size_t buf_sz);
  /// Copy into a fixed-width field and zero-fill the unused bytes.
  static void strzcpy(char* dest, const char* src, size_t buf_sz);
  /// Return decimal text in a shared buffer, using zero for an out-of-range input.
  static const char* ftoa(float f);
  /// Return text rounded to three decimal places with trailing zeros trimmed in a shared buffer.
  static const char* ftoa3(float f);
  /// Check whether the string is empty or contains only ASCII spaces.
  static bool isBlank(const char* str);
  /// Parse leading hexadecimal digits into a 32-bit value, stopping at the first other character.
  static uint32_t fromHex(const char* src);
};
