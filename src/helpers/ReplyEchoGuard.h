#pragma once

#include <stddef.h>
#include <stdint.h>

/// Rejects recent CLI replies echoed back as commands using plaintext hashes.
class ReplyEchoGuard {
  static const int SLOTS = 16;
  uint32_t _hash[SLOTS] = {};
  int _next = 0;

  /// Hashes bytes to a nonzero FNV-1a value for the slot table.
  static uint32_t hash(const uint8_t* p, size_t len) {   // FNV-1a, never zero (zero marks an empty slot)
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
      h = (h ^ p[i]) * 16777619u;
    }
    return h ? h : 1;
  }

public:
  /// Records a sent reply's plaintext bytes in the bounded history.
  void note(const uint8_t* plain, size_t len) {
    _hash[_next] = hash(plain, len);
    _next = (_next + 1) % SLOTS;
  }

  /// Returns whether these plaintext bytes match a recent reply hash.
  bool matches(const uint8_t* plain, size_t len) const {
    uint32_t h = hash(plain, len);
    for (int i = 0; i < SLOTS; i++) {
      if (_hash[i] == h) return true;
    }
    return false;
  }
};
