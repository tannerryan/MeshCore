#pragma once
#include "ConfigSerializer.h"
#include "KeyValueStore.h"

#ifndef MAX_DYNAMIC_CONFG
  #define MAX_DYNAMIC_CONFG  128
#endif

/// Store bounded custom key/value text, delegating known keys to a borrowed store.
class DynamicConfigSerializer : public ConfigSerializer, public KeyValueStore {
  char _config[MAX_DYNAMIC_CONFG];
  KeyValueStore* _fallback;

  /// Replace one key in RAM, or report that the bounded buffer is full.
  bool setByKeyPrv(const char* key, const char* value);

protected:
  /// Expose custom key/value pairs to the base serializer.
  void structure() override;

public:
  /// Borrow fallback for the lifetime of this object.
  DynamicConfigSerializer(KeyValueStore* fallback = NULL) : _fallback(fallback) { _config[0] = 0; }

  /// Apply an in-memory edit and mark dirty only on success.
  bool setByKey(const char* key, const char* value) override;
  /// Copy at most max_len bytes. The value needs max_len + 1 bytes for the terminator.
  bool getByKey(const char* key, char* value, size_t max_len) override;
};
