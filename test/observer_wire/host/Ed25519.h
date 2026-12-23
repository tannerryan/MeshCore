#pragma once

#include <ed_25519.h>

/// Host Ed25519 verification adapter for observer fixtures.
class Ed25519 {
public:
  /// Verify a fixture signature through the host Ed25519 library.
  static bool verify(const uint8_t* signature, const uint8_t* publicKey,
                     const uint8_t* message, size_t length) {
    return ed25519_verify(signature, message, length, publicKey) == 1;
  }
};
