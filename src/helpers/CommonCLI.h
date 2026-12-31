#pragma once

#include "SettingsValidation.h"

#include "Mesh.h"
#include <helpers/IdentityStore.h>
#include <helpers/SensorManager.h>
#include <helpers/ClientACL.h>
#include <helpers/RegionMap.h>
#include <helpers/ConfigSerializer.h>
#include <helpers/CommonRadioPrefs.h>
#include <helpers/CommonGpsPrefs.h>

#ifdef WITH_RS232_BRIDGE
#define WITH_BRIDGE
#endif

#define ADVERT_LOC_NONE       0
#define ADVERT_LOC_SHARE      1
#define ADVERT_LOC_PREFS      2

#define LOOP_DETECT_OFF       0
#define LOOP_DETECT_MINIMAL   1
#define LOOP_DETECT_MODERATE  2
#define LOOP_DETECT_STRICT    3

/// Serialized settings shared by repeater, room and sensor roles.
class NodePrefs : public ConfigSerializer, public RadioSettings {
public:
  // in-memory backing data
  char node_name[32];
  double node_lat = 0, node_lon = 0;
  char password[16];
  bool meshLogin = true;
  char ethernet_password[sizeof(password)]{};
  uint8_t disable_fwd = 0;
  uint8_t advert_interval = 0;       // minutes / 2
  uint8_t flood_advert_interval = 0; // hours
  char guest_password[16];
  char ro_password[16];
  uint32_t guard;
  uint8_t allow_read_only = 0;
  uint8_t flood_max = 0;
  uint8_t flood_max_unscoped = 0;
  uint8_t flood_max_advert = 0;
  // Bridge settings
  uint8_t bridge_enabled = 0; // boolean
  uint16_t bridge_delay = 0;  // milliseconds (default 500 ms)
  uint8_t bridge_pkt_src = 0; // 0 = logTx, 1 = logRx (default logTx)
  uint32_t bridge_baud = 0;   // RS-232 baud rate (default 115200)
  // Power setting
  uint8_t powersaving_enabled = 0; // boolean
  // Gps settings
  uint8_t gps_enabled = 0;
  uint32_t gps_interval = 0; // in seconds
  uint32_t gps_period = 0; // periodic acquisition interval in seconds
  int32_t gps_fence = -1;   // GPS_GUARD fence in metres, 0 = off, -1 = build default
  int32_t gps_first_fix = -1; // first-fix timeout in seconds, 0 = no limit, -1 = build default
  uint8_t gps_guard = 1;    // GPS_GUARD on/off
  uint8_t advert_loc_policy = 0;
  char owner_info[120];
  uint8_t loop_detect = 0;

private:
  const bool _loginInPrefs;
  CommonRadioPrefs radio;

  /// Serial bridge settings view backed by the parent.
  class BridgePrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    /// Bind bridge fields to their serialized keys.
    void structure() override {
      def("en", _parent->bridge_enabled); // boolean
      def("delay", _parent->bridge_delay);  // milliseconds (default 500 ms)
      def("src", _parent->bridge_pkt_src); // 0 = logTx, 1 = logRx (default logTx)
      def("baud", _parent->bridge_baud);   // RS-232 baud rate (default 115200)
    }
  public:
    /// Borrow the parent settings object.
    BridgePrefs(NodePrefs* parent) : _parent(parent) { }
  };
  BridgePrefs bridge;

  /// GPS settings view backed by the parent.
  class GPSPrefs : public CommonGpsPrefs {
    NodePrefs* _parent;
  protected:
    /// Bind gps fields to their serialized keys.
    void structure() override {
      def("en", _parent->gps_enabled); // boolean
      defOrDefault("int", _parent->gps_interval, 86400, 0);
      def("period", _parent->gps_period);  // periodic acquisition interval in seconds
      def("adv_loc", _parent->advert_loc_policy);
      defOrDefault("ffix", _parent->gps_first_fix, 86400, -1);
#ifdef GPS_GUARD
      def("fence", _parent->gps_fence);
      def("guard", _parent->gps_guard);
#endif
    }
  public:
    /// Borrow the parent settings object.
    GPSPrefs(NodePrefs* parent) : _parent(parent) { }
    bool isGpsEnabled() const override { return _parent->gps_enabled; }
    void setGpsEnabled(bool enabled) override { _parent->gps_enabled = enabled; markDirty(); }
    uint32_t getGpsPeriod() const override { return _parent->gps_period; }
    void setGpsPeriod(uint32_t seconds) override { _parent->gps_period = seconds; markDirty(); }
    /// Read saved first-fix seconds, or report that the default applies.
    bool getFirstFixTimeout(uint32_t& seconds) const override {
      if (_parent->gps_first_fix < 0) return false;
      seconds = (uint32_t)_parent->gps_first_fix;
      return true;
    }
    /// Set first-fix timeout in seconds.
    void setFirstFixTimeout(uint32_t seconds) override { _parent->gps_first_fix = (int32_t)seconds; markDirty(); }
    /// Read saved GPS guard radius in metres, or use the default.
    bool getGuardFence(uint32_t& metres) const override {
      if (_parent->gps_fence < 0) return false;
      metres = (uint32_t)_parent->gps_fence;
      return true;
    }
    /// Set GPS guard radius in metres.
    void setGuardFence(uint32_t metres) override { _parent->gps_fence = (int32_t)metres; markDirty(); }
    bool getGuardEnabled(bool& enabled) const override {
      enabled = _parent->gps_guard != 0;
      return true;
    }
    void setGuardEnabled(bool enabled) override { _parent->gps_guard = enabled ? 1 : 0; markDirty(); }
    /// Return configured node coordinates as guard reference.
    bool getGuardReference(double& lat, double& lon) const override {
      lat = _parent->node_lat;
      lon = _parent->node_lon;
      return true;
    }
  };
  GPSPrefs gps;

  /// Power settings view backed by the parent.
  class PowerPrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    /// Bind power fields to their serialized keys.
    void structure() override {
      def("pwr_sav_en", _parent->powersaving_enabled);
    }
  public:
    /// Borrow the parent settings object.
    PowerPrefs(NodePrefs* parent) : _parent(parent) { }
  };
  PowerPrefs power;

  /// Forwarding settings view backed by the parent.
  class RepeatPrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    /// Bind repeat fields to their serialized keys.
    void structure() override {
      def("disable", _parent->disable_fwd);
      defRange("f_max", _parent->flood_max, 64);
      defRange("f_max_uns", _parent->flood_max_unscoped, 64);
      defRange("f_max_adv", _parent->flood_max_advert, 64);
      def("loop", _parent->loop_detect);
    }
  public:
    /// Borrow the parent settings object.
    RepeatPrefs(NodePrefs* parent) : _parent(parent) { }
  };
  RepeatPrefs repeat;

  /// Room access settings view backed by the parent.
  class RoomPrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    /// Bind room fields to their serialized keys.
    void structure() override {
      def("rd_only", _parent->allow_read_only);
    }
  public:
    /// Borrow the parent settings object.
    RoomPrefs(NodePrefs* parent) : _parent(parent) { }
  };
  RoomPrefs room;

protected:
  /// Bind top-level settings and nested views to serialized keys.
  void structure() override {
    def("name", node_name, sizeof(node_name));
    if (_context->op() == READ || _context->storePasswords) {
      if (_loginInPrefs) def("pass", password, sizeof(password));
      def("eth_pass", ethernet_password, sizeof(ethernet_password));
      def("guest", guest_password, sizeof(guest_password));
      def("ro_pass", ro_password, sizeof(ro_password));
    }
    def("owner", owner_info, sizeof(owner_info));
    defOrDefault("adv_int", advert_interval, 120, 0, 30);
    defZeroOrRange("f_adv_int", flood_advert_interval, 3, 168);
    defRange("lat", node_lat, -90, 90);
    defRange("lon", node_lon, -180, 180);
    def("radio", radio);
    def("bridge", bridge);
    def("gps", gps);
    def("repeat", repeat);
    def("room", room);
    def("power", power);
  }

public:
  /// Room and sensor logins live in preferences. Repeaters use the identity admin record.
  explicit NodePrefs(bool loginInPrefs = true)
    : ConfigSerializer(), _loginInPrefs(loginInPrefs), radio(this), bridge(this), gps(this), power(this), repeat(this), room(this) {
    node_name[0] = 0;
    password[0] = 0;
    guest_password[0] = 0;
    ro_password[0] = 0;
    owner_info[0] = 0;
  }

  /// Return the owned radio settings view.
  CommonRadioPrefs* getRadioPrefs() { return &radio; }
  /// Return the owned GPS settings view.
  CommonGpsPrefs* getGpsPrefs() { return &gps; }

  /// Return own, radio, or GPS settings dirty state.
  bool isDirty() const override { return ConfigSerializer::isDirty() || radio.isDirty() || gps.isDirty(); }
  /// Clear own, radio, and GPS settings dirty flags.
  void clearDirty() override { ConfigSerializer::clearDirty(); radio.clearDirty(); gps.clearDirty(); }
};

/// Role callbacks for CLI actions that affect radio, storage and state.
class CommonCLICallbacks {
public:
  /// Persist role settings and report durable success.
  virtual bool savePrefs() = 0;
  /// Flush pending access changes with the role's normal save filter.
  virtual bool savePendingACL() = 0;
  /// Return compiled firmware identifier.
  virtual const char* getFirmwareVer() = 0;
  /// Return compiled build date.
  virtual const char* getBuildDate() = 0;
  /// Return storage and command role identifier.
  virtual const char* getRole() = 0;
  /// Perform explicit role factory reset.
  virtual bool formatFileSystem() = 0;
  /// Return true if a local or flood advertisement was queued.
  virtual bool sendSelfAdvertisement(int delay_millis, bool flood) = 0;
  /// Refresh the local advertisement timer.
  virtual void updateAdvertTimer() = 0;
  /// Refresh the flood advertisement timer.
  virtual void updateFloodAdvertTimer() = 0;
  /// Toggle packet logging.
  virtual void setLoggingOn(bool enable) = 0;
  /// Remove persisted packet log.
  virtual bool eraseLogFile() = 0;
  /// Print persisted packet log to local console.
  virtual void dumpLogFile() = 0;
  /// Apply requested TX power in dBm.
  virtual void setTxPower(int8_t power_dbm) = 0;
  /// Write neighbor status into reply.
  virtual void formatNeighborsReply(char *reply) = 0;
  /// Remove one neighbor by public-key prefix when supported.
  virtual void removeNeighbor(const uint8_t* pubkey, int key_len) {
    // no op by default
  };
  /// Write core statistics into reply.
  virtual void formatStatsReply(char *reply) = 0;
  /// Write radio statistics into reply.
  virtual void formatRadioStatsReply(char *reply) = 0;
  /// Write packet statistics into reply.
  virtual void formatPacketStatsReply(char *reply) = 0;
  /// Return this role's device identity.
  virtual mesh::LocalIdentity& getSelfId() = 0;
  /// Reset role statistics.
  virtual void clearStats() = 0;
  /// Schedule a temporary radio profile for timeout_mins minutes.
  virtual void applyTempRadioParams(float freq, float bw, uint8_t sf, uint8_t cr, int timeout_mins) = 0;

  /// Begin a temporary region import when supported.
  virtual void startRegionsLoad() {
    // no op by default
  }
  /// Apply a new default transport scope.
  virtual void onDefaultRegionChanged(const RegionEntry* r) {
    // no op by default
  }

  /// Enable or disable an optional bridge.
  virtual void setBridgeState(bool enable) {
    // no op by default
  };

  /// Restart an optional bridge.
  virtual void restartBridge() {
    // no op by default
  };

  /// Apply boosted RX gain and report support.
  virtual bool setRxBoostedGain(bool enable) {
    return false; // CommonCLI reports unsupported if not overridden by wrapper
  };

};

class RadioLibWrapper;

/// Shared local and authenticated mesh command interpreter.
class CommonCLI {
  RadioLibWrapper* driver = nullptr;
  FILESYSTEM* storage = nullptr;
  bool temporary = false;
  mesh::RTCClock* _rtc;
  NodePrefs* _prefs;
  CommonCLICallbacks* _callbacks;
  mesh::MainBoard* _board;
  SensorManager* _sensors;
  RegionMap* _region_map;
  ClientACL* _acl;
  char tmp[PRV_KEY_SIZE*2 + 4];

  /// Return the borrowed mesh clock.
  mesh::RTCClock* getRTCClock() { return _rtc; }
  /// Request role persistence and clear dirty state only on success.
  bool savePrefs();
  /// Report a failed write through the command reply.
  bool savePrefs(char* reply, const char* success = nullptr);
  /// Update one password, rolling it back if persistence fails.
  void savePassword(char (&field)[sizeof(NodePrefs::password)], const char* value, char* reply);

  /// Save the region map with the discovery timestamp for this change.
  bool saveRegions() { return _region_map->save(storage, getRTCClock()->getCurrentTime()); }
  /// Parse and apply a region command into reply.
  void handleRegionCmd(char* command, char* reply);
  /// Read a supported setting into reply.
  void handleGetCmd(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole = false);
  /// Apply a supported setting and write the result to reply.
  void handleSetCmd(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole = false);

public:
  /// Borrow board, clock, sensors, regions, ACL, settings and role callbacks.
  CommonCLI(mesh::MainBoard& board, mesh::RTCClock& rtc, SensorManager& sensors, RegionMap& region_map, ClientACL& acl, NodePrefs* prefs, CommonCLICallbacks* callbacks)
      : _board(&board), _rtc(&rtc), _sensors(&sensors), _region_map(&region_map), _acl(&acl), _prefs(prefs), _callbacks(callbacks) { }

  /// Clear the temporary-radio flag after the saved profile is restored.
  void radioRestored() { temporary = false; }
  /// Load saved settings and return whether a valid TX grant is present.
  bool loadPrefs(FILESYSTEM* fs, RadioLibWrapper& radio);
  /// Persist settings with the current radio profile and TX grant.
  bool savePrefs(FILESYSTEM* _fs);
  /// Dispatch a command and write an operator-facing reply.
  void handleCommand(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole = false);
  /// Encode name and selected location into caller-owned advert bytes.
  uint8_t buildAdvertData(uint8_t node_type, uint8_t* app_data);
};
