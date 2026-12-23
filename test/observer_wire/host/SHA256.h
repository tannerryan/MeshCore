#pragma once

#include <openssl/evp.h>
#include <stdlib.h>
#include <string.h>

/// OpenSSL-backed SHA-256 adapter for wire fixtures.
class SHA256 {
public:
  /// Initialize the OpenSSL SHA-256 digest context.
  SHA256() : context(EVP_MD_CTX_new()) {
    if (!context || EVP_DigestInit_ex(context, EVP_sha256(), nullptr) != 1) abort();
  }

  /// Release SHA-256 host fixture resources.
  ~SHA256() { EVP_MD_CTX_free(context); }

  /// Feed bytes into the OpenSSL SHA-256 digest.
  void update(const void* bytes, size_t length) {
    if (EVP_DigestUpdate(context, bytes, length) != 1) abort();
  }

  /// Finalize the OpenSSL SHA-256 digest into the caller buffer.
  void finalize(uint8_t* out, size_t length) {
    uint8_t hash[EVP_MAX_MD_SIZE];
    unsigned digestLength = 0;
    if (EVP_DigestFinal_ex(context, hash, &digestLength) != 1 || length > digestLength) abort();
    memcpy(out, hash, length);
  }

  /// Abort because HMAC is outside this fixture adapter.
  void resetHMAC(const uint8_t*, size_t) { abort(); }
  /// Abort because HMAC is outside this fixture adapter.
  void finalizeHMAC(const uint8_t*, size_t, uint8_t*, size_t) { abort(); }

private:
  EVP_MD_CTX* context;
};
