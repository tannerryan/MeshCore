#pragma once

#include <stdint.h>
#include <stddef.h>

/// No-op AES interface stub used to compile native tests.
class AES128 {
public:
  /// Accept a key in the no-op AES compilation stub.
  void setKey(const uint8_t* key, size_t keySize) {}
  /// Accept an encrypt call in the no-op AES compilation stub.
  void encryptBlock(uint8_t* output, const uint8_t* input) {}
  /// Accept a decrypt call in the no-op AES compilation stub.
  void decryptBlock(uint8_t* output, const uint8_t* input) {}
};
