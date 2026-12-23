#pragma once

#include <Utils.h>
#include <Stream.h>

namespace mesh {

/// A mesh identity identified by its Ed25519 public key.
class Identity {
public:
  uint8_t pub_key[PUB_KEY_SIZE];

  /// Construct a zero-filled public key.
  Identity();
  /// Decode a hexadecimal public key. The caller must provide valid input.
  Identity(const char* pub_hex);
  /// Copy PUB_KEY_SIZE bytes from the caller-owned public key.
  Identity(const uint8_t* _pub) { memcpy(pub_key, _pub, PUB_KEY_SIZE); }

  /// Copy the default PATH_HASH_SIZE-byte public-key prefix to dest.
  int copyHashTo(uint8_t* dest) const { 
    memcpy(dest, pub_key, PATH_HASH_SIZE);    // hash is just prefix of pub_key
    return PATH_HASH_SIZE;
  }
  /// Copy len bytes of the public-key prefix. The destination must have len bytes.
  int copyHashTo(uint8_t* dest, uint8_t len) const { 
    memcpy(dest, pub_key, len);    // hash is just prefix of pub_key
    return len;
  }
  /// Compare the default PATH_HASH_SIZE-byte public-key prefix.
  bool isHashMatch(const uint8_t* hash) const {
    return memcmp(hash, pub_key, PATH_HASH_SIZE) == 0;
  }
  /// Compare len bytes of the public-key prefix.
  bool isHashMatch(const uint8_t* hash, uint8_t len) const {
    return memcmp(hash, pub_key, len) == 0;
  }

  /// Verify a SIGNATURE_SIZE-byte Ed25519 signature over msg_len message bytes.
  bool verify(const uint8_t* sig, const uint8_t* message, int msg_len) const;

  /// Compare complete public keys.
  bool matches(const Identity& other) const { return memcmp(pub_key, other.pub_key, PUB_KEY_SIZE) == 0; }
  /// Compare against a caller-owned PUB_KEY_SIZE-byte public key.
  bool matches(const uint8_t* other_pubkey) const { return memcmp(pub_key, other_pubkey, PUB_KEY_SIZE) == 0; }

  /// Read a public key. False on a short stream read.
  bool readFrom(Stream& s);
  /// Write a public key. False on a short stream write.
  bool writeTo(Stream& s) const;
  /// Print only the public key as hexadecimal to the caller-owned stream.
  void printTo(Stream& s) const;
};

/// A local Ed25519 key pair. Keep its private-key output confidential.
class LocalIdentity : public Identity {
  uint8_t prv_key[PRV_KEY_SIZE];
public:
  /// Construct a zero-filled private key and public identity.
  LocalIdentity();
  /// Decode a hexadecimal key pair. The caller must provide valid input.
  LocalIdentity(const char* prv_hex, const char* pub_hex);
  /// Generate a key pair using the caller-owned random source.
  LocalIdentity(RNG* rng);

  /// Write a SIGNATURE_SIZE-byte signature over msg_len message bytes.
  void sign(uint8_t* sig, const uint8_t* message, int msg_len) const;

  /// Derive a PUB_KEY_SIZE-byte shared secret with another public identity.
  void calcSharedSecret(uint8_t* secret, const Identity& other) const { calcSharedSecret(secret, other.pub_key); }

  /// Derive a PUB_KEY_SIZE-byte shared secret from a PUB_KEY_SIZE-byte peer key.
  void calcSharedSecret(uint8_t* secret, const uint8_t* other_pub_key) const;

  /// Check whether a PRV_KEY_SIZE-byte private key supports shared-secret login.
  static bool validatePrivateKey(const uint8_t prv[64]);

  /// Check that the stored public key matches the usable private key.
  bool validKeyPair() const;

  /// Compare both the public and private keys.
  bool matchesKeyPair(const LocalIdentity& other) const {
    return matches(other) && memcmp(prv_key, other.prv_key, sizeof(prv_key)) == 0;
  }

  /// Read a public key followed by a private key. False on a short read.
  bool readFrom(Stream& s);
  /// Write a public key followed by a private key. False on a short write.
  bool writeTo(Stream& s) const;
  /// Print both keys, including the private key, to the caller-owned stream.
  void printTo(Stream& s) const;
  /// Write 64 private-key bytes, or 96 private-then-public bytes if space permits.
  size_t writeTo(uint8_t* dest, size_t max_len);
  /// Load 64 private-key bytes or 96 private-then-public bytes. Other lengths do nothing.
  void readFrom(const uint8_t* src, size_t len);
};

}

