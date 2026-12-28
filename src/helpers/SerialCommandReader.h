#pragma once

#include <Arduino.h>

/// Assemble serial commands across polls, discarding invalid lines through their terminator.
class SerialCommandReader {
  size_t length = 0;
  bool discard = false;
  bool afterCarriageReturn = false;

public:
  /// Consume up to 64 bytes into the same line buffer per poll and report a complete accepted command.
  /// Notify multiline commands of a discarded line before returning the next command.
  template<size_t Size>
  bool read(Stream& port, char (&line)[Size], bool acceptEmpty = false, void (*onDiscard)() = nullptr) {
    for (size_t budget = 0; budget < 64 && port.available(); ++budget) {
      const int c = port.read();
      if (c < 0) break;
      const bool pairedLineFeed = afterCarriageReturn && c == '\n';
      afterCarriageReturn = c == '\r';
      if (pairedLineFeed) continue;
      if (c == '\r' || c == '\n') {
        const bool ready = (length || acceptEmpty) && !discard;
        line[length] = 0;
        if (discard) {
          if (onDiscard) onDiscard();
          port.println("Command too long or invalid");
        }
        length = 0;
        discard = false;
        if (ready) return true;
      } else if (c < 0x20 || length + 1 == Size) {
        discard = true;
      } else if (!discard) {
        line[length++] = c;
      }
    }
    return false;
  }
};
