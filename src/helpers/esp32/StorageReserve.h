#pragma once

#include <esp_littlefs.h>

/// Preserve room across role changes before an optional cache or log write.
inline bool canStoreOptional() {
  // Two 14-sector checkpoints, two 3-sector journals, two copies each of
  // channels, settings, ACL and regions, plus 14 sectors for directory
  // splits, identity, markers and the current write.
  constexpr size_t reserve = (2 * 14 + 2 * 3 + 2 * 4 + 14) * 4096;
  size_t total, used;
  return esp_littlefs_info("spiffs", &total, &used) == ESP_OK &&
         used <= total && total - used >= reserve;
}
