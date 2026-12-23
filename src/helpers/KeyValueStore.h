#pragma once
#include <stdint.h>
#include <string.h>

/// Defines string-based persistent settings access.
class KeyValueStore {
protected:
  /// Limits construction to storage implementations.
  KeyValueStore() { }
public:
  /// Saves a setting and returns whether the write succeeded.
  virtual bool setByKey(const char* key, const char* value) { return false; }
  /// Reads a setting into value and returns whether it exists.
  virtual bool getByKey(const char* key, char* value, size_t max_len) { return false; }
};
