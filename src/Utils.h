#pragma once

#include <MeshCore.h>
#include <Stream.h>
#include <string.h>

namespace mesh {

/// Caller-provided source of random bytes.
class RNG {
public:
  /// Fill sz bytes of the caller-owned destination.
  virtual void random(uint8_t* dest, size_t sz) = 0;

  /// Return a value in [_min, _max). Requires _max > _min.
  uint32_t nextInt(uint32_t _min, uint32_t _max);
};

/// Hashing, packet cryptography and text conversion helpers.
class Utils {
public:
  /// Hash msg_len bytes and write the first hash_len SHA-256 bytes to hash.
  static void sha256(uint8_t *hash, size_t hash_len, const uint8_t* msg, int msg_len);

  /// Hash two fragments in order and write hash_len SHA-256 bytes.
  static void sha256(uint8_t *hash, size_t hash_len, const uint8_t* frag1, int frag1_len, const uint8_t* frag2, int frag2_len);

  /// Encrypt src_len bytes in AES-128 blocks with zero padding on the final block.
  /// The caller supplies CIPHER_KEY_SIZE key bytes and space for the padded output.
  /// Return the ciphertext length in bytes.
  static int encrypt(const uint8_t* shared_secret, uint8_t* dest, const uint8_t* src, int src_len);

  /// Decrypt block-aligned ciphertext into a caller-owned buffer.
  /// The returned byte count includes any trailing zero padding.
  static int decrypt(const uint8_t* shared_secret, uint8_t* dest, const uint8_t* src, int src_len);

  /// Write a leading CIPHER_MAC_SIZE-byte MAC followed by padded ciphertext.
  /// The caller supplies room for both. Returns the total output length in bytes.
  static int encryptThenMAC(const uint8_t* shared_secret, uint8_t* dest, const uint8_t* src, int src_len);

  /// Check the leading MAC before decrypting into dest.
  /// Return zero for invalid MAC or length. Otherwise return decrypted bytes.
  static int MACThenDecrypt(const uint8_t* shared_secret, uint8_t* dest, const uint8_t* src, int src_len);

  /// Write uppercase hex plus a terminator to a buffer of at least 2 * len + 1 bytes.
  static void toHex(char* dest, const uint8_t* src, size_t len);

  /// Decode exactly 2 * dest_size characters into dest.
  /// Return false for length mismatch. This helper does not reject non-hex characters.
  static bool fromHex(uint8_t* dest, int dest_size, const char *src_hex);

  /// Print len bytes as uppercase hex to the caller-owned stream.
  static void printHex(Stream& s, const uint8_t* src, size_t len);

  /// Split mutable text in place and store up to max_num pointers into it.
  /// Return the stored part count. Pointers remain valid only while text does.
  static int parseTextParts(char* text, const char* parts[], int max_num, char separator=',');

  /// Return whether c is an ASCII hexadecimal digit.
  static bool isHexChar(char c);

  /// Return whether every byte in buf is zero.
  static bool isZeroes(const uint8_t* buf, size_t len);
};

}
