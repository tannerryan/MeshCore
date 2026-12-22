#pragma once

#include <cstddef>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

class Preferences {
public:
  bool begin(const char* name, bool readOnly = false) {
    namespaceName = name;
    writable = !readOnly;
    return writable || storage.count(namespaceName);
  }

  size_t getBytesLength(const char* key) {
    const auto* bytes = find(key);
    return bytes ? bytes->size() : 0;
  }

  size_t getBytes(const char* key, void* value, size_t capacity) {
    const auto* bytes = find(key);
    if (!bytes || bytes->empty() || bytes->size() > capacity) return 0;
    std::memcpy(value, bytes->data(), bytes->size());
    return bytes->size();
  }

  size_t putBytes(const char* key, const void* value, size_t size) {
    if (!writable) return 0;
    const auto* bytes = static_cast<const char*>(value);
    storage[namespaceName][key].assign(bytes, bytes + size);
    return size;
  }

  static void clear() { storage.clear(); }

private:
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
