#pragma once

#include "Mesh.h"
#include <helpers/IdentityStore.h>
#include <helpers/SensorManager.h>
#include <helpers/ClientACL.h>
#include <helpers/RegionMap.h>
#include <helpers/ConfigSerializer.h>
#include <helpers/CommonRadioPrefs.h>
#include <helpers/CommonGpsPrefs.h>
#include <helpers/DynamicConfigSerializer.h>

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
class NodePrefs : public ConfigSerializer {
public:
  // in-memory backing data
  float airtime_factor = 0;
  char node_name[32];
  double node_lat = 0, node_lon = 0;
  char password[16];
  char ethernet_password[sizeof(password)]{};
  float freq = 0;
  int8_t tx_power_dbm = 0;
  uint8_t disable_fwd = 0;
  uint8_t advert_interval = 0;       // minutes / 2
  uint8_t flood_advert_interval = 0; // hours
  float rx_delay_base = 0;
  float tx_delay_factor = 0;
  char guest_password[16];
  char ro_password[16];
  float direct_tx_delay_factor = 0;
  uint32_t guard;
  uint8_t sf = 0;
  uint8_t cr = 0;
  uint8_t allow_read_only = 0;
  uint8_t multi_acks = 0;
  float bw = 0;
  uint8_t flood_max = 0;
  uint8_t flood_max_unscoped = 0;
  uint8_t flood_max_advert = 0;
  uint8_t interference_threshold = 0;
  uint8_t agc_reset_interval = 0; // secs / 4
  // Bridge settings
  uint8_t bridge_enabled = 0; // boolean
  uint16_t bridge_delay = 0;  // milliseconds (default 500 ms)
  uint8_t bridge_pkt_src = 0; // 0 = logTx, 1 = logRx (default logTx)
  uint32_t bridge_baud = 0;   // 9600, 19200, 38400, 57600, 115200 (default 115200)
  uint8_t bridge_channel = 0; // 1-14 (ESP-NOW only)
  char bridge_secret[16]; // for XOR encryption of bridge packets (ESP-NOW only)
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
  uint32_t discovery_mod_timestamp = 0;
  float adc_multiplier = 0;
  char owner_info[120];
  uint8_t rx_boosted_gain = 0; // power settings
  uint8_t radio_fem_rxgain = 0; // LoRa FEM RX gain setting
  uint8_t radio_fem_txgain = 0; // LoRa FEM TX gain setting
  uint8_t path_hash_mode = 1;   // which path mode to use when sending
  uint8_t loop_detect = 0;
  uint8_t cad_enabled = 0;      // hardware Channel Activity Detection before TX (boolean)
  uint8_t extra_sf[4];

private:
  /// Radio settings view backed by the parent preference fields.
  class RadioPrefs : public CommonRadioPrefs {
    NodePrefs* _parent;
  protected:
    /// Bind radio fields to their serialized keys.
    void structure() override {
      def("freq", _parent->freq, 6);
      def("bw", _parent->bw, 6);
      def("sf", _parent->sf);
      def("cr", _parent->cr);
      def("cad", _parent->cad_enabled);
      def("int_thr", _parent->interference_threshold);
      def("rxgain", _parent->rx_boosted_gain);
      def("fem_rxgain", _parent->radio_fem_rxgain);
      def("fem_txgain", _parent->radio_fem_txgain);
      def("tx", _parent->tx_power_dbm);
      def("af", _parent->airtime_factor);
      def("rxdelay", _parent->rx_delay_base);
      def("f_txdelay", _parent->tx_delay_factor);
      def("d_txdelay", _parent->direct_tx_delay_factor);
      def("agc_int", _parent->agc_reset_interval);
      def("hash_mode", _parent->path_hash_mode);
      def("multi_ack", _parent->multi_acks);
    }
  public:
    /// Borrow the parent settings object.
    RadioPrefs(NodePrefs* parent) : _parent(parent) { }
    /// Return saved frequency in MHz.
    float getFreq() const override { return _parent->freq; }
    /// Set saved frequency in MHz and mark it dirty.
    void setFreq(float f) override { _parent->freq = f; markDirty(); }
    /// Return saved bandwidth in kHz.
    float getBandwidth() const override { return _parent->bw; }
    /// Set saved bandwidth in kHz and mark it dirty.
    void setBandwidth(float bw) override { _parent->bw = bw; markDirty(); }
    /// Return saved spreading factor.
    uint8_t getSpreadFactor() const override { return _parent->sf; }
    /// Set saved spreading factor and mark it dirty.
    void setSpreadFactor(uint8_t sf) override { _parent->sf = sf; markDirty(); }
    /// Return saved coding-rate denominator.
    uint8_t getCodingRate() const override { return _parent->cr; }
    /// Set saved coding-rate denominator and mark it dirty.
    void setCodingRate(uint8_t cr) override { _parent->cr = cr; markDirty(); }
    /// Return saved dimensionless airtime factor.
    float getAirtimeFactor() const override { return _parent->airtime_factor; }
    /// Set saved airtime factor and mark it dirty.
    void setAirtimeFactor(float af) override { _parent->airtime_factor = af; markDirty(); }
    /// Return saved channel-activity detection choice.
    bool isCadEnabled() const override { return _parent->cad_enabled; }
    /// Set saved channel-activity detection choice.
    void setCadEnabled(bool en) override { _parent->cad_enabled = en; markDirty(); }
    /// Return saved interference threshold.
    uint8_t getIntThresh() const override { return _parent->interference_threshold; }
    /// Set saved interference threshold.
    void setIntThresh(uint8_t t) override { _parent->interference_threshold = t; markDirty(); }
    /// Return saved boosted RX gain choice.
    uint8_t getRxGain() const override { return _parent->rx_boosted_gain; }
    /// Set saved boosted RX gain choice.
    void setRxGain(uint8_t g) override { _parent->rx_boosted_gain = g; markDirty(); }
    /// Return saved requested TX power in dBm.
    int8_t getTxPower() const override { return _parent->tx_power_dbm; }
    /// Set saved requested TX power in dBm.
    void setTxPower(int8_t dbm) override { _parent->tx_power_dbm = dbm; markDirty(); }
    /// Return saved dimensionless receive-delay base.
    float getRxDelay() const override { return _parent->rx_delay_base; }
    /// Set saved dimensionless receive-delay base.
    void setRxDelay(float d) override { _parent->rx_delay_base = d; markDirty(); }
    /// Return AGC reset interval in seconds.
    uint16_t getAgcResetInt() const override { return _parent->agc_reset_interval * 4; }
    /// Store AGC interval rounded down to four-second steps.
    void setAgcResetInt(uint16_t secs) override { _parent->agc_reset_interval = secs / 4; markDirty(); }
    /// Return saved path hash width mode.
    uint8_t getHashMode() const override { return _parent->path_hash_mode; }
    /// Set saved path hash width mode.
    void setHashMode(uint8_t m) override { _parent->path_hash_mode = m; markDirty(); }
    /// Return saved extra ACK count.
    uint8_t getMultiAcks() const override { return _parent->multi_acks; }
    /// Set saved extra ACK count.
    void setMultiAcks(uint8_t m) override { _parent->multi_acks = m; markDirty(); }
    /// Return saved flood delay factor.
    float getFloodTxDelay() const override { return _parent->tx_delay_factor; }
    /// Set saved flood delay factor.
    void setFloodTxDelay(float d) override { _parent->tx_delay_factor = d; markDirty(); }
    /// Return saved direct delay factor.
    float getDirectTxDelay() const override { return _parent->direct_tx_delay_factor; }
    /// Set saved direct delay factor.
    void setDirectTxDelay(float d) override { _parent->direct_tx_delay_factor = d; markDirty(); }
    /// Return saved front-end RX gain.
    uint8_t getFEMRxGain() const override { return _parent->radio_fem_rxgain; }
    /// Set saved front-end RX gain.
    void setFEMRxGain(uint8_t g) override { _parent->radio_fem_rxgain = g; markDirty(); }
    /// Return saved front-end TX gain.
    uint8_t getFEMTxGain() const override { return _parent->radio_fem_txgain; }
    /// Set saved front-end TX gain.
    void setFEMTxGain(uint8_t g) override { _parent->radio_fem_txgain = g; markDirty(); }
  };
  RadioPrefs radio;

  /// Serial bridge settings view backed by the parent.
  class BridgePrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    /// Bind bridge fields to their serialized keys.
    void structure() override {
      def("en", _parent->bridge_enabled); // boolean
      def("delay", _parent->bridge_delay);  // milliseconds (default 500 ms)
      def("src", _parent->bridge_pkt_src); // 0 = logTx, 1 = logRx (default logTx)
      def("baud", _parent->bridge_baud);   // 9600, 19200, 38400, 57600, 115200 (default 115200)
      def("ch", _parent->bridge_channel); // 1-14 (ESP-NOW only)
      def("secret", _parent->bridge_secret, sizeof(_parent->bridge_secret)); // for XOR encryption of bridge packets (ESP-NOW only)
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
      def("int", _parent->gps_interval);   // interval in seconds
      def("period", _parent->gps_period);  // periodic acquisition interval in seconds
      def("adv_loc", _parent->advert_loc_policy);
      def("ffix", _parent->gps_first_fix);
#ifdef GPS_GUARD
      def("fence", _parent->gps_fence);
      def("guard", _parent->gps_guard);
#endif
    }
  public:
    /// Borrow the parent settings object.
    GPSPrefs(NodePrefs* parent) : _parent(parent) { }
    /// Return saved GPS enable state.
    bool isGpsEnabled() const override { return _parent->gps_enabled; }
    /// Set saved GPS enable state.
    void setGpsEnabled(bool enabled) override { _parent->gps_enabled = enabled; markDirty(); }
    /// Return GPS acquisition period in seconds.
    uint32_t getGpsPeriod() const override { return _parent->gps_period; }
    /// Set GPS acquisition period in seconds.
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
    /// Read the saved GPS guard enable flag.
    bool getGuardEnabled(bool& enabled) const override {
      enabled = _parent->gps_guard != 0;
      return true;
    }
    /// Set the saved GPS guard enable flag.
    void setGuardEnabled(bool enabled) override { _parent->gps_guard = enabled ? 1 : 0; markDirty(); }
    /// Return configured node coordinates as guard reference.
    bool getGuardReference(double& lat, double& lon) const override {
      lat = _parent->node_lat;
      lon = _parent->node_lon;
      return true;
    }
  };
  GPSPrefs gps;

  /// Battery and power settings view backed by the parent.
  class PowerPrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    /// Bind power fields to their serialized keys.
    void structure() override {
      def("adc_mult", _parent->adc_multiplier);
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
      def("f_max", _parent->flood_max);
      def("f_max_uns", _parent->flood_max_unscoped);
      def("f_max_adv", _parent->flood_max_advert);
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

  DynamicConfigSerializer custom;

protected:
  /// Bind top-level settings and nested views to serialized keys.
  void structure() override {
    def("name", node_name, sizeof(node_name));
    def("pass", password, sizeof(password));
    def("eth_pass", ethernet_password, sizeof(ethernet_password));
    def("guest", guest_password, sizeof(guest_password));
    def("ro_pass", ro_password, sizeof(ro_password));
    def("owner", owner_info, sizeof(owner_info));
    def("adv_int", advert_interval);
    def("f_adv_int", flood_advert_interval);
    def("lat", node_lat);
    def("lon", node_lon);
    def("radio", radio);
    def("bridge", bridge);
    def("gps", gps);
    def("repeat", repeat);
    def("room", room);
    def("power", power);
    def("custom", custom);
  }

public:
  /// Initialize settings views and empty text fields.
  NodePrefs() : ConfigSerializer(), bridge(this), gps(this), radio(this), power(this), repeat(this), room(this), custom(&radio) {
    node_name[0] = 0;
    password[0] = 0;
    guest_password[0] = 0;
    ro_password[0] = 0;
    bridge_secret[0] = 0;
    owner_info[0] = 0;
  }

  /// Return the owned radio settings view.
  CommonRadioPrefs* getRadioPrefs() { return &radio; }
  /// Return the owned GPS settings view.
  CommonGpsPrefs* getGpsPrefs() { return &gps; }
  /// Return the owned dynamic setting view.
  KeyValueStore* getCustom() { return &custom; }

  /// Return own, radio, GPS or dynamic settings dirty state.
  bool isDirty() const override { return ConfigSerializer::isDirty() || radio.isDirty() || gps.isDirty() || custom.isDirty(); }
  /// Clear own, radio, GPS and dynamic settings dirty flags.
  void clearDirty() override { ConfigSerializer::clearDirty(); radio.clearDirty(); gps.clearDirty(); custom.clearDirty(); }
};

/// Role callbacks for CLI actions that affect radio, storage and state.
class CommonCLICallbacks {
public:
  /// Persist role settings and report durable success.
  virtual bool savePrefs() = 0;
  /// Return compiled firmware identifier.
  virtual const char* getFirmwareVer() = 0;
  /// Return compiled build date.
  virtual const char* getBuildDate() = 0;
  /// Return storage and command role identifier.
  virtual const char* getRole() = 0;
  /// Perform explicit role factory reset.
  virtual bool formatFileSystem() = 0;
  /// Schedule a local or flood advertisement after delay_millis.
  virtual void sendSelfAdvertisement(int delay_millis, bool flood) = 0;
  /// Refresh the local advertisement timer.
  virtual void updateAdvertTimer() = 0;
  /// Refresh the flood advertisement timer.
  virtual void updateFloodAdvertTimer() = 0;
  /// Toggle packet logging.
  virtual void setLoggingOn(bool enable) = 0;
  /// Remove persisted packet log.
  virtual void eraseLogFile() = 0;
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
  /// Persist region settings when supported.
  virtual bool saveRegions() {
    return false;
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

  #if defined(USE_LR2021)
  /// Configure optional side-detector spreading factors.
  virtual bool configSideDetectors(const uint8_t sideDetSFs[], uint8_t num, float bw) {
    return false; // Override in wrapper
  } 
  #endif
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
  /// Update one password, rolling it back if persistence fails.
  void savePassword(char (&field)[sizeof(NodePrefs::password)], const char* value, char* reply);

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
