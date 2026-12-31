#pragma once

#include <stdint.h>
#include <stddef.h>

#include <string.h>

/// Deterministic noncryptographic hash double that distinguishes packet payloads.
class SHA256 {
  uint8_t _state[32];
  size_t _len;
public:
  /// Initialize deterministic hash state for host tests.
  SHA256() : _len(0) { memset(_state, 0, sizeof(_state)); }

  /// Feed bytes into the deterministic hash state.
  void update(const void* data, size_t len) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; i++) {
      uint8_t b = bytes[i];
      _state[_len % 32] ^= b;
      _state[(_len + 1) % 32] += (uint8_t)((b >> 1) | (b << 7));
      _len++;
    }
  }

  /// Copy the deterministic hash output to the caller.
  void finalize(void* output, size_t hashLen) {
    auto* hash = static_cast<uint8_t*>(output);
    for (size_t i = 0; i < hashLen; i++) {
      hash[i] = _state[i % 32];
    }
  }

  /// Reset the test digest and add the supplied key.
  void resetHMAC(const uint8_t* key, size_t keyLen) {
    _len = 0;
    memset(_state, 0, sizeof(_state));
    update(key, keyLen);
  }
  /// Return the deterministic keyed test digest.
  void finalizeHMAC(const uint8_t*, size_t, void* hash, size_t hashLen) {
    finalize(hash, hashLen);
  }
};
