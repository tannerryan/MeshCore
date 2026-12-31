#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mesh {

/// Returns whether a byte continues a UTF-8 sequence.
inline bool isUtf8Continuation(uint8_t byte) {
  return (byte & 0xC0) == 0x80;
}

/// Returns the longest complete UTF-8 prefix within max_bytes.
inline size_t validUtf8PrefixLength(const char* text, size_t max_bytes) {
  if (text == nullptr) return 0;

  size_t offset = 0;
  while (offset < max_bytes && text[offset] != '\0') {
    const uint8_t first = static_cast<uint8_t>(text[offset]);
    size_t sequence_length = 0;

    if (first <= 0x7F) {
      sequence_length = 1;
    } else if (first >= 0xC2 && first <= 0xDF) {
      sequence_length = 2;
    } else if (first >= 0xE0 && first <= 0xEF) {
      sequence_length = 3;
    } else if (first >= 0xF0 && first <= 0xF4) {
      sequence_length = 4;
    } else {
      break;
    }

    if (offset + sequence_length > max_bytes) break;

    bool complete = true;
    for (size_t i = 1; i < sequence_length; i++) {
      if (text[offset + i] == '\0' || !isUtf8Continuation(static_cast<uint8_t>(text[offset + i]))) {
        complete = false;
        break;
      }
    }
    if (!complete) break;

    if (sequence_length == 3) {
      const uint8_t second = static_cast<uint8_t>(text[offset + 1]);
      if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second > 0x9F)) break;
    } else if (sequence_length == 4) {
      const uint8_t second = static_cast<uint8_t>(text[offset + 1]);
      if ((first == 0xF0 && second < 0x90) || (first == 0xF4 && second > 0x8F)) break;
    }

    offset += sequence_length;
  }
  return offset;
}

/// Accepts valid UTF-8 text with optional zero padding and attempt byte.
inline bool isValidUtf8TextAndPadding(const uint8_t* data, size_t len) {
  const size_t text = validUtf8PrefixLength(reinterpret_cast<const char*>(data), len);
  for (size_t i = 0; i < text; ++i) {
    if (data[i] < 0x20 && data[i] != '\t' && data[i] != '\n' && data[i] != '\r') return false;
  }
  if (text == len) return true;
  if (!data || data[text] != 0) return false;

  size_t i = text + 1;
  if (i < len && data[i] >= 4 && data[i] != UINT8_MAX) ++i;
  for (; i < len; ++i) {
    if (data[i] != 0) return false;
  }
  return true;
}

}  // namespace mesh
