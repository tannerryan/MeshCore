#pragma once
#include <Arduino.h>
#include <Adafruit_LittleFS.h>

namespace m1 {
/// Mount the primary volume after the page directory and cache are verified.
bool mountPrimary(Adafruit_LittleFS& fs);
/// Mount the companion's secondary volume, creating only on proven blank media.
bool mountSecondary(Adafruit_LittleFS& fs);
/// Mount the recovery volume. Pass false during recovery to prevent creation.
bool mountSpare(Adafruit_LittleFS& fs, bool create);
/// Check whether every mapped recovery block is erased.
bool spareEmpty();
/// Reformat primary and any requested secondary volume. Failure may leave a reset pending.
bool reset(Adafruit_LittleFS& primary, Adafruit_LittleFS* secondary = nullptr, bool rebuild = false);
/// Read the persistent list-presence flag for terminal or companion storage.
bool hasList(bool terminal);
/// Commit a list-presence flag before relying on its contents.
bool markList(bool terminal);
/// Allow identity creation only while the persistent provision flag is set.
bool canProvision();
/// Clear the provision flag after the main identity is verified.
bool identityReady(const uint8_t* key);
/// Return the verified public key until the primary volume is reset.
const uint8_t* verifiedKey();
/// Return whether recovery may use the terminal snapshot.
bool useBackup();
/// Permit a later terminal recovery snapshot after current data is safe.
bool enableBackup();
/// Return false once page I/O or directory validation has failed.
bool healthy();
/// Keep TX off and offer only the explicit USB recovery command.
[[noreturn]] void storageError();
}

/// Mount the primary volume or enter local recovery without starting the mesh.
inline void mountNrf52Filesystem(Adafruit_LittleFS& fs) {
  if (!m1::mountPrimary(fs)) m1::storageError();
}
