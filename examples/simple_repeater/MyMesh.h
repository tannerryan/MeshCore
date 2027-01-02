#pragma once

#include <Arduino.h>
#include <Mesh.h>
#include <RTClib.h>
#include <target.h>

#if defined(NRF52_PLATFORM)
  #include <InternalFileSystem.h>
#elif defined(ESP32)
  #include <LittleFS.h>
  /// Use the ESP32 filesystem handle for repeater log operations.
  using File = fs::File;
#endif

#ifdef WITH_RS232_BRIDGE
#include "helpers/bridges/RS232Bridge.h"
#define WITH_BRIDGE
#endif

#include <helpers/AdvertDataHelpers.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/ClientACL.h>
#include <helpers/ReplyEchoGuard.h>
#include <helpers/CommonCLI.h>
#include <helpers/IdentityStore.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/StatsFormatHelper.h>
#include <helpers/PacketLog.h>
#include <helpers/TxtDataHelpers.h>
#include <helpers/RegionMap.h>
#include <helpers/RoutingPolicy.h>
#include "RateLimiter.h"

#ifdef WITH_BRIDGE
extern AbstractBridge* bridge;
#endif

/// Binary status reply containing power, radio, queue and packet counters.
struct RepeaterStats {
  uint16_t batt_milli_volts;
  uint16_t curr_tx_queue_len;
  int16_t  noise_floor;
  int16_t  last_rssi;
  uint32_t n_packets_recv;
  uint32_t n_packets_sent;
  uint32_t total_air_time_secs;
  uint32_t total_up_time_secs;
  uint32_t n_sent_flood, n_sent_direct;
  uint32_t n_recv_flood, n_recv_direct;
  uint16_t err_events;
  int16_t  last_snr;   // x 4
  uint16_t n_direct_dups, n_flood_dups;
  uint32_t total_rx_air_time_secs;
  uint32_t n_recv_errors;
};

/// Last local reception of a neighbouring repeater.
struct NeighbourInfo {
  mesh::Identity id;
  uint32_t heard_timestamp;
  int8_t snr; // Quarter dB.
};


/// Run repeater routing, remote administration and optional observation services.
class MyMesh : public mesh::Mesh, public CommonCLICallbacks {
  FILESYSTEM* _fs;
  /// Reset advertisement and sampling timers and invalidate the pending discovery tag.
  void onTxPermissionChanged() override;
  unsigned long next_local_advert, next_flood_advert;
  bool _logging;
  NodePrefs _prefs{false};
  ClientACL  acl;
  ReplyEchoGuard _reply_echo;
  CommonCLI _cli;
  uint8_t reply_data[MAX_PACKET_PAYLOAD];
  uint8_t reply_path[MAX_PATH_SIZE];
  uint8_t reply_path_len;
  TransportKeyStore key_store;
  RegionMap region_map, temp_map;
  RegionEntry* load_stack[8];
  RegionEntry* recv_pkt_region;
  TransportKey default_scope;
  uint32_t last_read_time;
  RateLimiter discover_limiter, anon_limiter;
  uint32_t pending_discover_tag;
  unsigned long pending_discover_until;
  bool region_load_active;
  bool region_load_usb = false;
  uint32_t region_load_session = 0;
  unsigned long dirty_contacts_expiry;
#if MAX_NEIGHBOURS
  NeighbourInfo neighbours[MAX_NEIGHBOURS];
#endif
  CayenneLPP telemetry;
  unsigned long set_radio_at, revert_radio_at;
  float pending_freq;
  float pending_bw;
  uint8_t pending_sf;
  uint8_t pending_cr;
  int  matching_peer_indexes[MAX_CLIENTS];
#if defined(WITH_RS232_BRIDGE)
  RS232Bridge bridge;
#endif

  /// Refresh the matching neighbour or replace the least recently heard entry.
  void putNeighbour(const mesh::Identity& id, float snr);
  /// Process an access list or password login and return the reply length, or zero on rejection.
  uint8_t handleLoginReq(const mesh::Identity& sender, const uint8_t* secret, uint32_t sender_timestamp, const uint8_t* data, bool is_flood);
  /// Prepare a rate-limited region list reply using the supplied return path.
  uint8_t handleAnonRegionsReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data, size_t data_len);
  /// Prepare a rate-limited node name and owner reply using the supplied return path.
  uint8_t handleAnonOwnerReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data, size_t data_len);
  /// Prepare a rate-limited clock reply with bridge and forwarding flags.
  uint8_t handleAnonClockReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data, size_t data_len);
  /// Dispatch a tagged client request and return its reply length, or zero for no reply.
  int handleRequest(const mesh::Packet& request, ClientInfo* sender, uint32_t sender_timestamp, uint8_t* payload, size_t payload_len);
  /// Process a typed telemetry subscription or cancellation and return its reply length.
  int handleRequest(ClientInfo *sender, uint32_t sender_timestamp, uint8_t req_type, uint8_t *payload, size_t payload_len);
  /// Build a repeater advertisement from the local identity and current preferences.
  mesh::Packet* createSelfAdvert();

  /// Check local path occurrences against the limit for this path hash width.
  bool isLooped(const mesh::Packet* packet, const uint8_t max_counters[]);
  /// Check monitored readings against the last queued sample.
  bool telemHasChanged(ClientInfo* c);

protected:
  /// Return the configured airtime budget multiplier.
  float getAirtimeBudgetFactor() const override {
    return _prefs.airtime_factor;
  }

  /// Check forwarding, hop limits, allowed regions and path loops.
  bool allowPacketForward(const mesh::Packet* packet) override;
  /// Format the RTC time in a shared buffer overwritten on the next call.
  const char* getLogDateTime() override;
  /// Print timestamped raw packet bytes to serial when packet logging is compiled in.
  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;

  /// Pass received packets to the configured bridge and log their radio measurements when enabled.
  void logRx(mesh::Packet* pkt, int len, float score) override;
  /// Pass sent packets to the configured bridge and record their metadata when enabled.
  void logTx(mesh::Packet* pkt, int len) override;
  /// Record failed transmissions when packet logging is enabled.
  void logTxFail(mesh::Packet* pkt, int len) override;
  /// Derive the receive delay in milliseconds from packet score and airtime.
  int calcRxDelay(float score, uint32_t air_time) const override;

  /// Randomize the flood retransmission delay using estimated packet airtime.
  uint32_t getRetransmitDelay(const mesh::Packet* packet) override;
  /// Randomize the direct retransmission delay using the direct path factor.
  uint32_t getDirectRetransmitDelay(const mesh::Packet* packet) override;

  /// Return the configured interference threshold for the dispatcher.
  int getInterferenceThreshold() const override {
    return _prefs.interference_threshold;
  }
  /// Report whether channel activity detection is enabled.
  bool getCADEnabled() const override {
    return _prefs.cad_enabled;
  }
  /// Convert the configured automatic gain reset interval to milliseconds.
  int getAGCResetInterval() const override {
    return ((int)_prefs.agc_reset_interval) * 4000;   // milliseconds
  }
  /// Return the number of additional acknowledgment transmissions requested.
  uint8_t getExtraAckTransmitCount() const override {
    return _prefs.multi_acks;
  }

#if ENV_INCLUDE_GPS == 1
  /// Apply the saved coordinate interval and GPS settings.
  void applyGpsPrefs() {
    sensors.setGpsUpdateInterval(_prefs.gps_interval);
    _prefs.getGpsPrefs()->apply(sensors);
  }
#endif

  /// Resolve the incoming flood region before handing the packet to the mesh.
  mesh::DispatcherAction onRecvPacket(mesh::Packet* pkt) override;

  /// Dispatch anonymous login and public information requests and route any response.
  void onAnonDataRecv(mesh::Packet* packet, const uint8_t* secret, const mesh::Identity& sender, uint8_t* data, size_t len) override;
  /// Cache matching access list indexes and return the number of peer candidates.
  int searchPeersByHash(const uint8_t* hash) override;
  /// Copy the shared secret for a candidate from the last peer search.
  void getPeerSharedSecret(uint8_t* dest_secret, int peer_idx) override;
  /// Record directly heard repeater advertisements, excluding shared copies.
  void onAdvertRecv(mesh::Packet* packet, const mesh::Identity& id, uint32_t timestamp, const uint8_t* app_data, size_t app_data_len);
  /// Handle requests, text and CLI messages from a matched client.
  void onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len) override;
  /// Update a known client return path without sending a reciprocal path.
  bool onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  /// Handle filtered discovery requests and match replies to the pending discovery tag.
  void onControlDataRecv(mesh::Packet* packet) override;

  /// Choose the request scope, default scope or an unscoped flood for the reply.
  void sendFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size);

public:
  /// Bind mesh services and initialize role defaults and request rate limits.
  MyMesh(mesh::MainBoard& board, mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::MeshTables& tables);

  /// Load preferences, contacts and regions from the mounted filesystem and configure the radio.
  void begin(FILESYSTEM* fs);
  /// Request nearby repeater identities and accept matching replies for one minute.
  bool sendNodeDiscoverReq();
  /// Return the firmware version advertised by the CLI.
  const char* getFirmwareVer() override { return FIRMWARE_VERSION; }
  /// Return the build date embedded in this image.
  const char* getBuildDate() override { return FIRMWARE_BUILD_DATE; }
#ifdef OBSERVER_ONLY
  /// Identify an observer-only build to the CLI.
  const char* getRole() override { return "observer"; }
#else
  /// Identify the repeater role to the CLI.
  const char* getRole() override { return "repeater"; }
#endif
  /// Borrow the node name from the active preferences.
  const char* getNodeName() { return _prefs.node_name; }
  /// Return mutable preferences owned by the mesh instance.
  NodePrefs* getNodePrefs() {
    return &_prefs;
  }
  /// Treat a node with both advertisement schedules disabled as hidden.
  bool isHiddenNode() const {
    return _prefs.advert_interval == 0 && _prefs.flood_advert_interval == 0;
  }

  /// Persist the active node preferences and report success.
  bool savePrefs() override {
    return _cli.savePrefs(_fs);
  }
  bool savePendingACL() override { return !dirty_contacts_expiry || acl.save(_fs); }

  /// Queue a flood with the supplied transport scope, using an ordinary flood for a null scope.
  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size);

  /// Schedule a radio change after two seconds and restore saved settings after the timeout in minutes.
  void applyTempRadioParams(float freq, float bw, uint8_t sf, uint8_t cr, int timeout_mins) override;
  /// Reset role storage. On the M7, restart on success or enter serial recovery on failure.
  bool formatFileSystem() override;
  /// Queue a local or flooded self-advertisement after the requested millisecond delay.
  bool sendSelfAdvertisement(int delay_millis, bool flood) override;
  /// Update the local advertisement timer in repeater builds.
  void updateAdvertTimer() override;
  /// Update the flood advertisement timer in repeater builds.
  void updateFloodAdvertTimer() override;

  /// Enable or disable packet logging to the filesystem.
  void setLoggingOn(bool enable) override { _logging = enable; }

  /// Remove the persisted packet log.
  bool eraseLogFile() override {
    return !_fs->exists(packet_log::Path) || _fs->remove(packet_log::Path);
  }

  /// Stream the packet log to the serial console.
  void dumpLogFile() override;
  /// Request the transmit power in dBm from the radio driver.
  void setTxPower(int8_t power_dbm) override;
  /// Format the neighbour list from most to least recently heard.
  void formatNeighborsReply(char *reply) override;
  /// Clear neighbours matching the supplied public key prefix.
  void removeNeighbor(const uint8_t* pubkey, int key_len) override;
  /// Format board, uptime and queue statistics for the CLI.
  void formatStatsReply(char *reply) override;
  /// Format receiver measurements and radio airtime for the CLI.
  void formatRadioStatsReply(char *reply) override;
  /// Format packet totals and direct and flood counters for the CLI.
  void formatPacketStatsReply(char *reply) override;
  /// Start assembling a temporary region map for a multiline import.
  void startRegionsLoad() override;
  /// Reject the pending map at the final blank line if the console dropped a line.
  void invalidateRegionsLoad(uint32_t session = 0) {
    if (region_load_active && session == region_load_session && (session || region_load_usb)) load_stack[0] = nullptr;
  }
  /// Discard a partial Ethernet import when its console closes.
  void checkRegionsSession(uint32_t session) {
    if (region_load_session && session != region_load_session) region_load_active = false;
  }
  /// Refresh the default flood scope or clear it when the region is removed.
  void onDefaultRegionChanged(const RegionEntry* r) override;

  /// Borrow the local identity used for this node.
  mesh::LocalIdentity& getSelfId() override { return self_id; }

  /// Reset radio, dispatcher and duplicate tracking counters.
  void clearStats() override;

  /// Dispatch CLI commands and region imports, preserving the USB console distinction.
  void handleCommand(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole = false, uint32_t session = 0);
  /// Service the mesh, optional bridge and observer, scheduled radio changes and telemetry.
  void loop();

#if defined(WITH_BRIDGE)
  /// Start or stop the bridge only when its requested state changes.
  void setBridgeState(bool enable) override {
    if (enable == bridge.isRunning()) return;
    if (enable)
    {
      bridge.begin();
    }
    else 
    {
      bridge.end();
    }
  }

  /// Restart the bridge with updated settings if it is already running.
  void restartBridge() override {
    if (!bridge.isRunning()) return;
    bridge.end();
    bridge.begin();
  }
#endif

#if defined(NRF52_PLATFORM)
  /// Keep the board awake for a running bridge or queued transmissions.
  bool hasPendingWork() const;
#else
  /// Return the M7 sleep window, or zero while work needs immediate service.
  uint32_t idleSleepMillis() const;
#endif

  /// Request boosted receive gain and report driver success.
  bool setRxBoostedGain(bool enable) override;


};
