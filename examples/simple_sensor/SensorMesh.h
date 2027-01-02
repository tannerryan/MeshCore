#pragma once

#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>

#include "TimeSeriesData.h"

#if defined(NRF52_PLATFORM)
#include <InternalFileSystem.h>
#elif defined(ESP32)
#include <LittleFS.h>
#endif

#include <helpers/ArduinoHelpers.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/IdentityStore.h>
#include <helpers/AdvertDataHelpers.h>
#include <helpers/TxtDataHelpers.h>
#include <helpers/CommonCLI.h>
#include <helpers/StatsFormatHelper.h>
#include <helpers/ClientACL.h>
#include <helpers/ReplyEchoGuard.h>
#include <helpers/RegionMap.h>
#include <RTClib.h>
#include <target.h>

#define PERM_RESERVED1         (1 << 2)
#define PERM_RESERVED2         (1 << 3)
#define PERM_RESERVED3         (1 << 4)
#define PERM_RESERVED4         (1 << 5)
#define PERM_RECV_ALERTS_LO    (1 << 6)   // low priority alerts
#define PERM_RECV_ALERTS_HI    (1 << 7)   // high priority alerts

#define MAX_SEARCH_RESULTS     24
#define MAX_CONCURRENT_ALERTS   4

/// Serve telemetry, subscriptions and alerts for a sensor application.
class SensorMesh : public mesh::Mesh, public CommonCLICallbacks {
public:
  /// Bind mesh services and initialize sensor node defaults.
  SensorMesh(mesh::MainBoard& board, mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::MeshTables& tables);
  /// Load preferences, regions and contacts from the mounted filesystem and start the radio.
  void begin(FILESYSTEM* fs);
  /// Service packets, timed readings, subscriptions, alert retries and deferred saves.
  void loop();
  /// Dispatch a local or peer command with the sender context and USB console flag.
  void handleCommand(ClientInfo* from, uint32_t sender_timestamp, char* command, char* reply, bool usbConsole = false);

  /// Return the firmware version advertised by the CLI.
  const char* getFirmwareVer() override { return FIRMWARE_VERSION; }
  /// Return the build date embedded in this image.
  const char* getBuildDate() override { return FIRMWARE_BUILD_DATE; }
  /// Identify this firmware as a sensor node.
  const char* getRole() override { return "sensor"; }
  /// Borrow the node name from the active preferences.
  const char* getNodeName() { return _prefs.node_name; }
  /// Return mutable preferences owned by the mesh instance.
  NodePrefs* getNodePrefs() { return &_prefs; }
  /// Persist the active node preferences and report success.
  bool savePrefs() override { return _cli.savePrefs(_fs); }
  bool savePendingACL() override { return !dirty_contacts_expiry || acl.save(_fs); }
  /// Erase the node filesystem and report whether the reset succeeded.
  bool formatFileSystem() override;
  /// Queue a local or flooded self-advertisement after the requested millisecond delay.
  bool sendSelfAdvertisement(int delay_millis, bool flood) override;
  /// Schedule or disable local advertisements in two-minute increments.
  void updateAdvertTimer() override;
  /// Schedule or disable flood advertisements in hourly increments.
  void updateFloodAdvertTimer() override;
  /// Ignore logging requests because the sensor role keeps no packet log.
  void setLoggingOn(bool enable) override {  }
  /// Report that this role has no packet log.
  bool eraseLogFile() override { return false; }
  /// Produce no log output for this role.
  void dumpLogFile() override { }
  /// Request the transmit power in dBm from the radio driver.
  void setTxPower(int8_t power_dbm) override;
  /// Report that the sensor role has no neighbour listing.
  void formatNeighborsReply(char *reply) override {
    strcpy(reply, "not supported");
  }
  /// Format board, uptime and queue statistics for the CLI.
  void formatStatsReply(char *reply) override;
  /// Format receiver measurements and radio airtime for the CLI.
  void formatRadioStatsReply(char *reply) override;
  /// Format packet totals and direct and flood counters for the CLI.
  void formatPacketStatsReply(char *reply) override;
  /// Borrow the local identity used for this node.
  mesh::LocalIdentity& getSelfId() override { return self_id; }
  /// Leave counters unchanged for the sensor role.
  void clearStats() override { }
  /// Schedule a radio change after two seconds and restore saved settings after the timeout in minutes.
  void applyTempRadioParams(float freq, float bw, uint8_t sf, uint8_t cr, int timeout_mins) override;
  /// Start assembling a temporary region map for a multiline import.
  void startRegionsLoad() override;
  /// Reject the pending map at the final blank line if the console dropped a line.
  void invalidateRegionsLoad() { if (region_load_active && region_load_usb) load_stack[0] = nullptr; }
  /// Refresh the default flood scope or clear it when the region is removed.
  void onDefaultRegionChanged(const RegionEntry* r) override;

  /// Read a scalar from the current telemetry snapshot, defaulting to zero when absent.
  float getTelemValue(uint8_t channel, uint8_t type);

  /// Queue a flood with the supplied transport scope, using an ordinary flood for a null scope.
  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size);
  /// Choose the request scope, default scope or an unscoped flood for the reply.
  void sendFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size);

protected:
  /// Read channel voltage in volts.
  float getVoltage(uint8_t channel) { return getTelemValue(channel, LPP_VOLTAGE); }
  /// Read channel current in amperes.
  float getCurrent(uint8_t channel) { return getTelemValue(channel, LPP_CURRENT); }
  /// Read channel power in watts.
  float getPower(uint8_t channel) { return getTelemValue(channel, LPP_POWER); }
  /// Read channel temperature in degrees Celsius.
  float getTemperature(uint8_t channel) { return getTelemValue(channel, LPP_TEMPERATURE); }
  /// Read the relative humidity field through the generic telemetry decoder.
  float getRelativeHumidity(uint8_t channel) { return getTelemValue(channel, LPP_RELATIVE_HUMIDITY); }
  /// Read channel pressure in hectopascals.
  float getBarometricPressure(uint8_t channel) { return getTelemValue(channel, LPP_BAROMETRIC_PRESSURE); }
  /// Read channel altitude in metres.
  float getAltitude(uint8_t channel) { return getTelemValue(channel, LPP_ALTITUDE); }
  /// Copy node coordinates in degrees and altitude in metres for the self channel only.
  bool  getGPS(uint8_t channel, float& lat, float& lon, float& alt);

  /// Select the recipient permission and retry count for an alert.
  enum AlertPriority : uint8_t { LOW_PRI_ALERT, HIGH_PRI_ALERT };

  /// Track one latched alert, its current contact and the acknowledgments expected for each attempt.
  struct Trigger {
    uint32_t timestamp;
    uint32_t expected_acks[4];
    mesh::Identity recipient;
    AlertPriority pri;
    int8_t   curr_contact_idx;
    uint8_t  attempt;
    uint8_t  sent_attempts;
    uint8_t  direct_attempts;
    bool waiting_for_ack;
    unsigned long send_expiry;
    char text[MAX_PACKET_PAYLOAD];

    /// Create an inactive alert with empty text.
    Trigger() { text[0] = 0; }
    /// Report whether the alert remains latched until its condition clears.
    bool isTriggered() const { return text[0] != 0; }
    /// Return the recipient permission required by this alert.
    uint8_t permissionMask() const {
      return pri == HIGH_PRI_ALERT ? PERM_RECV_ALERTS_HI : PERM_RECV_ALERTS_LO;
    }
  };
  /// Queue an eligible new alert or remove and rearm it when the condition clears.
  void alertIf(bool condition, Trigger& t, AlertPriority pri, const char* text);

  /// Process a fresh telemetry snapshot at the supplied local time in milliseconds.
  virtual void onSensorDataRead(uint32_t sample_time_ms) = 0;
  /// Write up to max_num summaries for the requested sample ages in seconds and return the count.
  virtual int querySeriesData(uint32_t start_secs_ago, uint32_t end_secs_ago, MinMaxAvg dest[], int max_num) = 0;

  /// Return the configured airtime budget multiplier.
  float getAirtimeBudgetFactor() const override;
  /// Apply the forwarding preference and flood hop limit.
  bool allowPacketForward(const mesh::Packet* packet) override;
  /// Derive the receive delay in milliseconds from packet score and airtime.
  int calcRxDelay(float score, uint32_t air_time) const override;
  /// Randomize the flood retransmission delay using estimated packet airtime.
  uint32_t getRetransmitDelay(const mesh::Packet* packet) override;
  /// Randomize the direct retransmission delay using the direct path factor.
  uint32_t getDirectRetransmitDelay(const mesh::Packet* packet) override;
  /// Return the configured interference threshold for the dispatcher.
  int getInterferenceThreshold() const override;
  /// Report whether channel activity detection is enabled.
  bool getCADEnabled() const override;
  /// Convert the configured automatic gain reset interval to milliseconds.
  int getAGCResetInterval() const override;
  /// Resolve the incoming flood region before handing the packet to the mesh.
  mesh::DispatcherAction onRecvPacket(mesh::Packet* pkt) override;
  /// Handle an anonymous login request and include a return path for a flooded request.
  void onAnonDataRecv(mesh::Packet* packet, const uint8_t* secret, const mesh::Identity& sender, uint8_t* data, size_t len) override;
  /// Cache matching access list indexes and return the number of peer candidates.
  int searchPeersByHash(const uint8_t* hash) override;
  /// Copy the shared secret for a candidate from the last peer search.
  void getPeerSharedSecret(uint8_t* dest_secret, int peer_idx) override;
  /// Process requests, text and CLI traffic from a matched client.
  void onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len) override;
  /// Store the client return path, process a bundled acknowledgment and decline a reciprocal path.
  bool onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  /// Reply to discovery requests whose role and modification filters match this sensor.
  void onControlDataRecv(mesh::Packet* packet) override;
  /// Advance the current alert when an expected acknowledgment arrives.
  void onAckRecv(mesh::Packet* packet, uint32_t ack_crc) override;

  /// Let the application handle peer text and report whether it should be acknowledged.
  virtual bool handleIncomingMsg(ClientInfo& from, uint32_t timestamp, uint8_t* data, uint8_t flags, size_t len);
  /// Send a text acknowledgment using the client path when available.
  void sendAckTo(const ClientInfo& dest, uint32_t ack_hash, uint8_t path_hash_size);
private:
  FILESYSTEM* _fs;
  /// Reschedule advertisements and sampling, and clear queued alerts after a permission change.
  void onTxPermissionChanged() override;
  void logTx(mesh::Packet* pkt, int len) override;
  void logTxFail(mesh::Packet* pkt, int len) override;
  /// Close a queued attempt without waiting for an impossible ACK.
  void onTxRejected(mesh::Packet* pkt, int len, uint32_t overBudget) override;
  mesh::Packet* pendingAlert = nullptr;
  unsigned long next_local_advert, next_flood_advert;
  NodePrefs _prefs;
  ClientACL  acl;
  ReplyEchoGuard _reply_echo;
  CommonCLI _cli;
  uint8_t reply_data[MAX_PACKET_PAYLOAD];
  unsigned long dirty_contacts_expiry;
  CayenneLPP telemetry;
  TransportKeyStore key_store;
  RegionMap region_map, temp_map;
  RegionEntry* recv_pkt_region;
  RegionEntry* load_stack[8];
  TransportKey default_scope;
  uint32_t last_read_ms;
  int matching_peer_indexes[MAX_SEARCH_RESULTS];
  int num_alert_tasks;
  Trigger* alert_tasks[MAX_CONCURRENT_ALERTS];
  unsigned long set_radio_at, revert_radio_at;
  float pending_freq;
  float pending_bw;
  uint8_t pending_sf;
  uint8_t pending_cr;
  bool region_load_active;
  bool region_load_usb = false;

  /// Check monitored readings against the last queued sample.
  bool telemHasChanged(ClientInfo* c);
  /// Process an access list or password login and return the reply length, or zero on rejection.
  uint8_t handleLoginReq(const mesh::Identity& sender, const uint8_t* secret, uint32_t sender_timestamp, const uint8_t* data, bool is_flood);
  /// Dispatch a client request and return the response length, or zero for no reply.
  uint8_t handleRequest(const mesh::Packet& request, ClientInfo* from, uint32_t sender_timestamp, uint8_t req_type, uint8_t* payload, size_t payload_len);
  /// Build a sensor advertisement using this node identity and current preferences.
  mesh::Packet* createSelfAdvert();

  /// Queue one delivery attempt and record its expected acknowledgment.
  void sendAlert(const ClientInfo* c, Trigger* t);
  /// Forget the current send and remove it if it has not started.
  void cancelPendingAlert();
  /// Stop pending sends and retries for the current recipient.
  void cancelRecipient();
  /// Match a path-return ACK to its sender, or match a bare ACK to a direct send.
  bool processAlertAck(uint32_t ack, const ClientInfo* from);

  #if ENV_INCLUDE_GPS == 1
  /// Apply the saved coordinate interval and GPS settings.
  void applyGpsPrefs() {
    sensors.setGpsUpdateInterval(_prefs.gps_interval);
    _prefs.getGpsPrefs()->apply(sensors);
  }
#endif
};
