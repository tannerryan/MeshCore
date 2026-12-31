#pragma once

#include <Arduino.h>
#include "SettingsValidation.h"

#ifndef CONFIG_MAX_DEPTH
  #define CONFIG_MAX_DEPTH   8
#endif

#ifndef CONFIG_MAX_KEYLEN
  #define CONFIG_MAX_KEYLEN  16
#endif

#ifndef CONFIG_MAX_TOKEN_LEN
  #define CONFIG_MAX_TOKEN_LEN   128
#endif

/** Read and write the bounded project settings format through caller-owned Streams.
 * A derived structure() enumerates fields in the same order for both operations.
 */
class ConfigSerializer {
  bool _first;
  int8_t _depth;
  bool _dirty = false;

protected:
  /// Select parsing or serialization for one structure() traversal.
  enum OP { READ, WRITE };

  /// Short-lived parser state borrowed by nested serializers during one call.
  class Context {
    Stream* _f;
    OP _op;
    uint8_t rd_len;
    uint8_t rd_mode;
    char pending;
    char rd_buf[CONFIG_MAX_TOKEN_LEN];
    char _keys[CONFIG_MAX_DEPTH][CONFIG_MAX_KEYLEN] = {};

  public:
    bool success = true;
    bool storePasswords = false;
    uint8_t objectDepth = 0;  // Nonzero while visiting an opening brace.
    /// Borrow f for the active loadSerial() or saveSerial() call.
    Context(Stream* f, OP op) : _f(f), _op(op) { rd_buf[rd_len = 0] = 0; rd_mode = 0; pending = 0; }
    /// Current traversal direction.
    OP op() const { return _op; }
    /// Borrow the active Stream.
    Stream* file() const { return _f; }
    /// Read one bounded token, zero at EOF or negative on malformed input.
    int readNext();
    /// Borrow the current token until the next readNext() call.
    const char* getToken() const { return rd_buf; }
    /// Compare a parsed key at the current depth.
    bool keyMatch(int8_t depth, const char* key) {
      return (!objectDepth || depth < objectDepth) && strcmp(key, _keys[depth]) == 0;
    }
    /// Copy a tokenizer-bounded key into the depth stack.
    void setKey(uint8_t depth, const char* key) { strcpy(_keys[depth], key);  }
    /// Borrow a key until this Context ends.
    const char* getKey(uint8_t depth) { return _keys[depth]; }
  };

  Context* _context = NULL;
  /// Depth of the field currently being applied.
  int8_t getDepth() const { return _depth; }

  /// Separate serialized fields after the first one.
  void writeComma();

  /// Initialize serializer state before the first traversal.
  ConfigSerializer() { }

  /** Define a bounded, null-terminated string field.
   * max_len includes the terminator. Loaded text may be truncated.
   */
  void def(const char* key, char* value, size_t max_len);
  /// Define a len-byte binary field encoded in hex.
  void def(const char* key, void* value, size_t len);
  /// Define a signed 32-bit integer field.
  void def(const char* key, int32_t& value);
  /// Define a signed 16-bit integer field.
  void def(const char* key, int16_t& value);
  /// Define a signed 8-bit integer field.
  void def(const char* key, int8_t& value);
  /// Define an unsigned 32-bit integer field.
  void def(const char* key, uint32_t& value);
  /// Define an unsigned 16-bit integer field.
  void def(const char* key, uint16_t& value);
  /// Define an unsigned 8-bit integer field.
  void def(const char* key, uint8_t& value);
  /// Define a float with the requested write precision.
  void def(const char* key, float& value, int decimals = 4);
  /// Define a double serialized to six decimal places.
  void def(const char* key, double& value);
  /// Restore zero or an in-range value. A bad field leaves the rest of the record intact.
  template<typename T>
  void defOrDefault(const char* key, T& value, long maximum, long fallback, long minimum = 0) {
    if (_context->op() == OP::WRITE) {
      def(key, value);
    } else if (minimum && _context->objectDepth == _depth && !strcmp(key, _context->getKey(_depth))) {
      value = fallback;
      _context->setKey(_depth, "");  // Ignore children of a malformed interval.
    } else if (_context->keyMatch(_depth, key)) {
      long parsed;
      value = settings::parseUnsigned(_context->getToken(), maximum, parsed) &&
              (parsed == 0 || parsed >= minimum) ? parsed : fallback;
    }
  }
  /// Define a checked numeric field. Invalid input makes the record fail validation.
  void defRange(const char* key, uint8_t& value, long maximum);
  /// Reject invalid intervals on save and restore invalid intervals as off.
  void defZeroOrRange(const char* key, uint8_t& value, long minimum, long maximum);
  void defRange(const char* key, float& value, double minimum, double maximum);
  void defRange(const char* key, double& value, double minimum, double maximum);
  /// Define a boolean accepting true or a nonzero number when read.
  void def(const char* key, bool& value);
  /// Recurse into a nested settings object using the same Stream.
  void def(const char* key, ConfigSerializer& sub_obj);

  /// Enumerate this object's fields in a stable serialized order.
  virtual void structure() = 0;

  /// Mark an in-memory edit pending for the owning settings store.
  void markDirty() { _dirty = true; }

public:
  /** Parse the full object. Setting apply=false validates syntax without assigning fields.
   * A failed parse after apply=true may leave earlier fields changed in RAM.
   */
  bool loadSerial(Stream& s, bool apply = true);
  /** Write settings to s, optionally leaving the root open for a trailer.
   * Only local persistence should request admin passwords.
   * The caller owns the Stream and verifies its final bytes before a commit.
   */
  bool saveSerial(Stream& s, bool closeObject = true, bool storePasswords = false);

  /// Report in-memory edits awaiting a durable settings save.
  virtual bool isDirty() const { return _dirty; }
  /// Clear the pending-edit flag after an acknowledged save.
  virtual void clearDirty() { _dirty = false; }
  /// Distinguish this command's edit from an earlier unsaved edit.
  template <typename Command>
  bool trackEdit(Command command, bool& edited) {
    const bool previous = _dirty;
    _dirty = false;
    const bool handled = command();
    edited = _dirty;
    _dirty = _dirty || previous;
    return handled;
  }
};
