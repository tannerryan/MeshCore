#pragma once

#include <ed_25519.h>

class Ed25519 {
public:
  static bool verify(const uint8_t* signature, const uint8_t* publicKey,
                     const uint8_t* message, size_t length) {
    return ed25519_verify(signature, message, length, publicKey) == 1;
  }
};
