#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <algorithm>

#define PUB_KEY_SIZE 32
#define PRV_KEY_SIZE 64
#define SIGNATURE_SIZE 64
#define CIPHER_MAC_SIZE 16

namespace mesh {

/// Deterministic random source contract for host tests.
class RNG {
public:
  /// Release rng host fixture resources.
  virtual ~RNG() = default;
  /// Fill the test buffer with deterministic random bytes.
  virtual void random(uint8_t* dest, size_t sz) = 0;
};

/// Minimal host utility operations used by parser tests.
class Utils {
public:
  /// Fill the digest with zeros for noncryptographic parser tests.
  static void sha256(uint8_t* hash, size_t hash_len, const uint8_t*, int) {
    std::memset(hash, 0, hash_len);
  }

  /// Copy mock encrypted data through the parser contract.
  static int encryptThenMAC(const uint8_t*, uint8_t* dest, const uint8_t* src, int src_len) {
    int out_len = src_len + CIPHER_MAC_SIZE;
    std::memset(dest, 0xAA, CIPHER_MAC_SIZE);
    std::memcpy(dest + CIPHER_MAC_SIZE, src, src_len);
    return out_len;
  }

  /// Copy mock decrypted data through the parser contract.
  static int MACThenDecrypt(const uint8_t*, uint8_t* dest, const uint8_t* src, int src_len) {
    if (src_len < CIPHER_MAC_SIZE) {
      return 0;
    }
    int out_len = src_len - CIPHER_MAC_SIZE;
    std::memcpy(dest, src + CIPHER_MAC_SIZE, out_len);
    return out_len;
  }
};

}
