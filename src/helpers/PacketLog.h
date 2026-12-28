#pragma once

#include <Mesh.h>
#include <helpers/IdentityStore.h>
#if defined(ESP32)
#include <helpers/esp32/StorageReserve.h>
#endif

namespace packet_log {
constexpr char Path[] = "/packet_log";
enum Event { Received, Sent, Failed };

#if defined(NRF52_PLATFORM)
constexpr size_t MaxBytes = 4 * 1024;
#else
constexpr size_t MaxBytes = 64 * 1024;
#endif

/// Check the committed size because neither board reports errors from close().
inline bool append(FILESYSTEM* fs, const char* line, size_t length) {
#if defined(NRF52_PLATFORM)
  File file = fs->open(Path, FILE_O_WRITE);
#else
  if (!canStoreOptional()) return false;
  File file = fs->open(Path, "a", true);
#endif
  if (!file) return false;
  const size_t start = file.size();
  const bool written = start <= MaxBytes && length <= MaxBytes - start &&
      file.write(reinterpret_cast<const uint8_t*>(line), length) == length;
  file.close();
  if (!written) return false;
  File check = fs->open(Path);
  if (!check) return false;
  const bool complete = check.size() == start + length;
  check.close();
  return complete;
}

/// Append one record or stop logging on the first capacity or write failure.
inline bool record(FILESYSTEM* fs, const char* time, Event event, const mesh::Packet& packet,
                   int length, const mesh::Radio& radio, float score = 0) {
  char line[160];
  const auto type = packet.getPayloadType();
  int n = snprintf(line, sizeof(line), "%s: %s, len=%d (type=%d, route=%s, payload_len=%d)",
                   time, event == Received ? "RX" : event == Sent ? "TX" : "TX FAIL!", length,
                   type, packet.isRouteDirect() ? "D" : "F", packet.payload_len);
  if (event == Received && n > 0 && size_t(n) < sizeof(line)) {
    n += snprintf(line + n, sizeof(line) - n, " SNR=%d RSSI=%d score=%d",
                  int(radio.getLastSNR()), int(radio.getLastRSSI()), int(score * 1000));
  }
  if (event != Failed && n > 0 && size_t(n) < sizeof(line) && packet.payload_len >= 2 &&
      (type == PAYLOAD_TYPE_PATH || type == PAYLOAD_TYPE_REQ ||
       type == PAYLOAD_TYPE_RESPONSE || type == PAYLOAD_TYPE_TXT_MSG)) {
    n += snprintf(line + n, sizeof(line) - n, " [%02X -> %02X]", packet.payload[1], packet.payload[0]);
  }
  if (n > 0 && size_t(n) < sizeof(line)) {
    line[n++] = '\n';
    if (append(fs, line, n)) return true;
  }
  Serial.println("Packet logging stopped. Check free space or erase the log.");
  return false;
}
} // namespace packet_log
