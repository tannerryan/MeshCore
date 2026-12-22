#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mesh { class LocalIdentity; class Dispatcher; }
class RegionMap;
class NodePrefs;

namespace observer {

// All calls below are on the firmware loop task. The observer owns its network tasks.
void loadConfig();
/** Copy the identity and name. True when observer workers are running. */
bool start(const mesh::LocalIdentity& identity, const char* name);
void poll(const mesh::Dispatcher& mesh, uint16_t errors, RegionMap& regions, const NodePrefs& prefs);
bool handleCommand(const char* command);
void reportRadio(bool repeating);
/** Copy the frame and completed radio profile on the loop task before queuing without waiting. */
void capture(const uint8_t* raw, uint8_t length, float snr, float rssi, float score,
             bool transmitted);
bool active();

}
