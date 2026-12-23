#pragma once

#include <cstdint>
#include <cstring>
#include "Utils.h"

namespace mesh {

/// Synthetic public identity for native tests.
class Identity {
public:
  uint8_t pub_key[PUB_KEY_SIZE];

  /// Copy the supplied synthetic public key.
  Identity() {
    std::memset(pub_key, 0, sizeof(pub_key));
  }

  /// Copy the supplied synthetic public key.
  explicit Identity(const uint8_t* src) {
    std::memcpy(pub_key, src, PUB_KEY_SIZE);
  }

  /// Accept any signature in this noncryptographic identity mock.
  bool verify(const uint8_t*, const uint8_t*, int) const {
    return true;
  }
};

/// Synthetic private identity for native tests.
class LocalIdentity : public Identity {
public:
  /// Initialize a synthetic key pair.
  LocalIdentity() : Identity() {}

  /// Write a synthetic signature for host tests.
  void sign(uint8_t* sig, const uint8_t*, int) const {
    std::memset(sig, 0x5A, SIGNATURE_SIZE);
  }

  /// Write a synthetic shared secret for host tests.
  void calcSharedSecret(uint8_t* secret, const uint8_t*) const {
    std::memset(secret, 0x11, PUB_KEY_SIZE);
  }
};

}
