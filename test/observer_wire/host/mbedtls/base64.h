#pragma once

#include <limits.h>
#include <openssl/evp.h>

// Adapt the host encoder to the ESP SDK's signature for the standalone fixture.
inline int mbedtls_base64_encode(unsigned char* out, size_t capacity, size_t* written,
                                 const unsigned char* input, size_t length) {
  if (length > INT_MAX / 4 || 4 * ((length + 2) / 3) >= capacity) return -1;
  const int encoded = EVP_EncodeBlock(out, input, static_cast<int>(length));
  if (encoded < 0) return -1;
  *written = static_cast<size_t>(encoded);
  return 0;
}
