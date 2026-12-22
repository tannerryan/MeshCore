#pragma once
#include <Arduino.h>
#include <Adafruit_LittleFS.h>

namespace m1 {
bool mountPrimary(Adafruit_LittleFS& fs);
bool mountSecondary(Adafruit_LittleFS& fs);
/** Mount the recovery volume. Pass false during recovery to prevent creation. */
bool mountSpare(Adafruit_LittleFS& fs, bool create);
bool spareEmpty();
/** Reformat primary and any requested secondary volume. Failure may leave a reset pending. */
bool reset(Adafruit_LittleFS& primary, Adafruit_LittleFS* secondary = nullptr, bool rebuild = false);
bool hasList(bool terminal);
bool markList(bool terminal);
bool canProvision();
bool identityReady();
bool useBackup();
bool enableBackup();
bool healthy();
[[noreturn]] void storageError();
}

inline void mountNrf52Filesystem(Adafruit_LittleFS& fs) {
  if (!m1::mountPrimary(fs)) m1::storageError();
}
