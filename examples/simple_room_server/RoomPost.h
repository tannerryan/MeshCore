#pragma once

#include <Identity.h>
#include <helpers/TxtDataHelpers.h>
#include <helpers/UTF8Helpers.h>

/// One pending room post with a room-clock timestamp and monotonic deadline.
struct PostInfo {
  mesh::Identity author;
  /// Earliest delivery time in monotonic uptime milliseconds.
  uint64_t readyAt;
  /// Post timestamp in room-clock seconds.
  uint32_t post_timestamp;
  char text[MAX_POST_TEXT_LEN + 1];

  /// Accept a whole nonempty post that fits the signed push without truncation.
  static bool validText(const char* message) {
    const size_t length = mesh::validUtf8PrefixLength(message, MAX_POST_TEXT_LEN);
    return length && !message[length] &&
        mesh::isValidUtf8TextAndPadding(reinterpret_cast<const uint8_t*>(message), length);
  }
};
