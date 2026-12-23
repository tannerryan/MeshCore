#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mesh { class LocalIdentity; class Dispatcher; }
class RegionMap;
class NodePrefs;

namespace observer {

// All calls below are on the firmware loop task. The observer owns its network tasks.
/// Load persisted reporting settings. Invalid storage leaves all slots disabled.
void loadConfig();
/** Copy the identity and name. Returns true when observer workers are running. */
bool start(const mesh::LocalIdentity& identity, const char* name);
/// Service worker requests and refresh radio and packet statistics on the loop task.
void poll(const mesh::Dispatcher& mesh, uint16_t errors, RegionMap& regions, const NodePrefs& prefs);
/// Handle local MQTT configuration commands and return whether the command was recognized.
bool handleCommand(const char* command);
/// Publish the applied radio profile and forwarding state to worker snapshots.
void reportRadio(bool repeating);
/** Copy the frame and completed radio profile on the loop task before queuing without waiting. */
void capture(const uint8_t* raw, uint8_t length, float snr, float rssi, float score,
             bool transmitted);
/// Return whether at least one reporting worker is configured and running.
bool active();

}
