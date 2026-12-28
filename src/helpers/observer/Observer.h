#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mesh { class LocalIdentity; class Dispatcher; }
class RegionMap;
class NodePrefs;

namespace observer {

// All calls below are on the firmware loop task. The observer owns its network tasks.
/// Inhibit capture and new connections before a storage reset.
void stop();
/// Load settings for a verified identity. Return true while running or retrying startup.
bool start(const mesh::LocalIdentity& identity, const char* name, bool repeater);
/// Service worker requests and refresh radio and packet statistics on the loop task.
void poll(const mesh::Dispatcher& mesh, uint16_t errors, RegionMap& regions, const NodePrefs& prefs);
/// Handle local MQTT configuration commands and return whether the command was recognized.
bool handleCommand(const char* command);
/// Publish the applied radio profile and forwarding state to worker snapshots.
void reportRadio(bool repeating);
/** Copy the frame and completed radio profile on the loop task before queuing without waiting. */
void capture(const uint8_t* raw, uint8_t length, float snr, float rssi, float score,
             bool transmitted);
/// Return whether reporting or a pending allocation retry needs the board awake.
bool active();

}
