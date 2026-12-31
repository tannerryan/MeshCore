#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include <Stream.h>

/// Bounded in-memory file with programmable short writes.
class File : public Stream {
  std::vector<uint8_t>* _bytes = nullptr;
  size_t _position = 0;
  size_t _write_limit = 0;

public:
  /// Construct a closed simulated file handle.
  File() = default;
  /// Bind an in-memory file with a bounded write allowance.
  File(std::vector<uint8_t>& bytes, size_t limit) : _bytes(&bytes), _write_limit(limit) {}

  /// Report whether the simulated file handle is open.
  explicit operator bool() const { return _bytes != nullptr; }
  /// Return simulated file length in bytes.
  size_t size() const { return _bytes->size(); }
  /// Return the simulated file cursor.
  size_t position() const { return _position; }
  /// Move the simulated file cursor to an offset.
  bool seek(size_t position) {
    if (position > size()) return false;
    _position = position;
    return true;
  }
  /// Close the simulated file handle.
  void close() { _bytes = nullptr; }

  /// Return unread bytes from the simulated input stream.
  int available() override { return size() - _position; }
  /// Read bytes at the simulated file cursor.
  int read() override { return available() ? (*_bytes)[_position++] : -1; }

  /// Read bytes at the simulated file cursor.
  size_t read(uint8_t* dest, size_t count) {
    return readBytes(dest, count);
  }

  /// Write bytes at the simulated cursor within its limit.
  size_t write(uint8_t byte) override { return write(&byte, 1); }

  /// Write bytes at the simulated cursor within its limit.
  size_t write(const uint8_t* bytes, size_t count) override {
    const size_t written = std::min(count, _write_limit);
    _bytes->insert(_bytes->end(), bytes, bytes + written);
    _position += written;
    _write_limit -= written;
    return written;
  }
};

namespace fs {
/// In-memory filesystem used by persistence tests.
class FS {
public:
  std::map<std::string, std::vector<uint8_t>> files;
  std::string limit_write_to;
  std::string fail_rename_to;
  std::string fail_remove;
  size_t write_limit = 0;
  std::string corrupt_read_from;
  size_t corrupt_offset = 0;
  std::string unreadable;
  bool allow_rename = true;
  unsigned writeOpens = 0;

  /// Report whether a simulated file exists.
  bool exists(const char* path) const { return files.count(path) != 0; }
  /// Accept a directory creation request in the flat filesystem stub.
  bool mkdir(const char*) { return true; }
  /// Delete a simulated file.
  bool remove(const char* path) { return fail_remove != path && files.erase(path) != 0; }

  /// Open a simulated file with the requested mode.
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

  /// Rename a simulated file.
  bool rename(const char* from, const char* to) {
    if (!allow_rename || fail_rename_to == to || !exists(from) || exists(to)) return false;
    auto entry = files.extract(from);
    entry.key() = to;
    files.insert(std::move(entry));
    return true;
  }
};
}
