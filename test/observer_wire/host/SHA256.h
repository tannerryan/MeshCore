#pragma once

#include <openssl/evp.h>
#include <stdlib.h>
#include <string.h>

class SHA256 {
public:
  SHA256() : context(EVP_MD_CTX_new()) {
    if (!context || EVP_DigestInit_ex(context, EVP_sha256(), nullptr) != 1) abort();
  }

  ~SHA256() { EVP_MD_CTX_free(context); }

  void update(const void* bytes, size_t length) {
    if (EVP_DigestUpdate(context, bytes, length) != 1) abort();
  }

  void finalize(uint8_t* out, size_t length) {
    uint8_t hash[EVP_MAX_MD_SIZE];
    unsigned digestLength = 0;
    if (EVP_DigestFinal_ex(context, hash, &digestLength) != 1 || length > digestLength) abort();
    memcpy(out, hash, length);
  }

  void resetHMAC(const uint8_t*, size_t) { abort(); }
  void finalizeHMAC(const uint8_t*, size_t, uint8_t*, size_t) { abort(); }

private:
  EVP_MD_CTX* context;
};
