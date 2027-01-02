#pragma once

#include <cstddef>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

/// In-memory NVS preference store for host tests.
class Preferences {
public:
  /// Select an in-memory namespace and its read or write mode.
  bool begin(const char* name, bool readOnly = false) {
    namespaceName = name;
    writable = !readOnly;
    return writable || storage.count(namespaceName);
  }

  /// Return the stored byte count for a preference key.
  size_t getBytesLength(const char* key) {
    const auto* bytes = find(key);
    return bytes ? bytes->size() : 0;
  }

  /// Copy a saved preference value within caller capacity.
  size_t getBytes(const char* key, void* value, size_t capacity) {
    const auto* bytes = find(key);
    if (!bytes || bytes->empty() || bytes->size() > capacity) return 0;
    std::memcpy(value, bytes->data(), bytes->size());
    return bytes->size();
  }

  inline static bool failPut = false;
  /// Store a preference value in memory and return its byte count.
  size_t putBytes(const char* key, const void* value, size_t size) {
    if (!writable || failPut) return 0;
    const auto* bytes = static_cast<const char*>(value);
    storage[namespaceName][key].assign(bytes, bytes + size);
    return size;
  }

  /// Clear the selected writable namespace.
  bool clear() {
    if (!writable) return false;
    storage.erase(namespaceName);
    return true;
  }

  /// Return whether the selected namespace contains the key.
  bool isKey(const char* key) const { return find(key) != nullptr; }

  /// Reset host fixture state between cases.
  static void reset() { storage.clear(); failPut = false; }

private:
  /// Find a stored fixture record by key.
  const std::vector<char>* find(const char* key) const {
    const auto space = storage.find(namespaceName);
    if (space == storage.end()) return nullptr;
    const auto value = space->second.find(key);
    return value == space->second.end() ? nullptr : &value->second;
  }

  inline static std::unordered_map<std::string, std::unordered_map<std::string, std::vector<char>>> storage;
  std::string namespaceName;
  bool writable = false;
};
