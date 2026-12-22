#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include <Stream.h>

class File : public Stream {
  std::vector<uint8_t>* _bytes = nullptr;
  size_t _position = 0;
  size_t _write_limit = 0;

public:
  File() = default;
  File(std::vector<uint8_t>& bytes, size_t limit) : _bytes(&bytes), _write_limit(limit) {}

  explicit operator bool() const { return _bytes != nullptr; }
  size_t size() const { return _bytes->size(); }
  size_t position() const { return _position; }
  bool seek(size_t position) {
    if (position > size()) return false;
    _position = position;
    return true;
  }
  void close() { _bytes = nullptr; }

  int available() override { return size() - _position; }
  int read() override { return available() ? (*_bytes)[_position++] : -1; }

  size_t read(uint8_t* dest, size_t count) {
    return readBytes(dest, count);
  }

  size_t write(uint8_t byte) override { return write(&byte, 1); }

  size_t write(const uint8_t* bytes, size_t count) override {
    const size_t written = std::min(count, _write_limit);
    _bytes->insert(_bytes->end(), bytes, bytes + written);
    _position += written;
    _write_limit -= written;
    return written;
  }
};

namespace fs {
class FS {
public:
  std::map<std::string, std::vector<uint8_t>> files;
  std::string limit_write_to;
  std::string fail_rename_to;
  size_t write_limit = 0;
  std::string corrupt_read_from;
  size_t corrupt_offset = 0;
  std::string unreadable;
  bool allow_rename = true;
  unsigned writeOpens = 0;

  bool exists(const char* path) const { return files.count(path) != 0; }
  bool mkdir(const char*) { return true; }
  bool remove(const char* path) { return files.erase(path) != 0; }

  File open(const char* path, const char* mode = "r", bool = false) {
    if (*mode == 'w' || *mode == 'a') {
      ++writeOpens;
      auto& bytes = files[path];
      if (*mode == 'w') bytes.clear();
      File file(bytes, limit_write_to == path ? write_limit : SIZE_MAX);
      file.seek(bytes.size());
      return file;
    }
    if (unreadable == path) return File();
    auto entry = files.find(path);
    if (entry == files.end()) return File();
    if (corrupt_read_from == path && corrupt_offset < entry->second.size()) {
      entry->second[corrupt_offset] ^= 1;
      corrupt_read_from.clear();
    }
    return File(entry->second, 0);
  }

  bool rename(const char* from, const char* to) {
    if (!allow_rename || fail_rename_to == to || !exists(from) || exists(to)) return false;
    auto entry = files.extract(from);
    entry.key() = to;
    files.insert(std::move(entry));
    return true;
  }
};
}
