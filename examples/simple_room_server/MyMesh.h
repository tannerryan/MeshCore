#pragma once

#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>
#include "RoomPost.h"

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
#include <helpers/PacketLog.h>
#include <helpers/ClientACL.h>
#include <helpers/ReplyEchoGuard.h>
#include <helpers/RegionMap.h>
#include <helpers/RoutingPolicy.h>
#include <RTClib.h>
#include <target.h>

/* ------------------------------ Config -------------------------------- */

#ifndef LORA_BW
  #define LORA_BW     250
#endif
#ifndef LORA_SF
  #define LORA_SF     10
#endif
#ifndef LORA_CR
  #define LORA_CR      5
#endif
#ifndef LORA_TX_POWER
  #define LORA_TX_POWER  20
#endif

#ifndef ADVERT_NAME
  #define  ADVERT_NAME   "Test BBS"
#endif
#ifndef ADVERT_LAT
  #define  ADVERT_LAT  0.0
#endif
#ifndef ADVERT_LON
  #define  ADVERT_LON  0.0
#endif

#ifndef MAX_UNSYNCED_POSTS
  #define MAX_UNSYNCED_POSTS    32
#endif

#ifndef SERVER_RESPONSE_DELAY
  #define SERVER_RESPONSE_DELAY   300
#endif

#ifndef TXT_ACK_DELAY
  #define TXT_ACK_DELAY     200
#endif


/// Room server mesh role with ACL, scoped replies and bounded post delivery.
class MyMesh : public mesh::Mesh, public CommonCLICallbacks {
  FILESYSTEM* _fs;
  /// Refresh advertisement timers and clear pending push state after TX changes.
  void onTxPermissionChanged() override;
  unsigned long next_local_advert, next_flood_advert;
  bool _logging;
  bool region_load_active;
  bool region_load_usb = false;
  uint32_t region_load_session = 0;
  NodePrefs _prefs;
  TransportKeyStore key_store;
  RegionMap region_map, temp_map;
  ClientACL acl;
  ReplyEchoGuard _reply_echo;
  CommonCLI _cli;
  unsigned long dirty_contacts_expiry;
  uint8_t reply_data[MAX_PACKET_PAYLOAD];
  unsigned long next_push;
  uint16_t _num_posted, _num_post_pushes;
  int next_client_idx;  // for round-robin polling
  int next_post_idx;
  /// Bound a startup cursor or resume from a post in the current queue.
  void reconcileSync(ClientInfo* client, uint32_t since);
  /// Release queued work and forget acknowledgments for an obsolete push.
  void cancelPush(ClientInfo& client);
  /// Cancel a push before the ACL removes or reuses its entry.
  static void cancelClientPush(ClientInfo& client, void* context);
  /// Reopen a paused client's retry budget after renewed contact.
  void resumePush(ClientInfo& client);
  PostInfo posts[MAX_UNSYNCED_POSTS];   // cyclic queue
  CayenneLPP telemetry;
  RegionEntry* load_stack[8];
  RegionEntry* recv_pkt_region;
  TransportKey default_scope;
  unsigned long set_radio_at, revert_radio_at;
  float pending_freq;
  float pending_bw;
  uint8_t pending_sf;
  uint8_t pending_cr;
  int  matching_peer_indexes[MAX_CLIENTS];

  /// Assign a unique room timestamp and defer delivery by six seconds.
  void storePost(const mesh::Identity& author, const char* postData);
  /// Send one queued post and record the expected ACK.
  void pushPostToClient(ClientInfo* client, PostInfo& post);
  /// Count posts newer than a client cursor, excluding its own posts.
  uint8_t getUnsyncedCount(ClientInfo* client);
  /// Consume a matching push ACK and advance that client cursor.
  bool processAck(ClientInfo& client, uint32_t ack);
  /// Match a completed attempt for the current post and route.
  static bool matchesPushAck(const ClientInfo& client, uint32_t ack, bool authenticated);
  /// Allocate an advertisement packet for this room identity.
  mesh::Packet* createSelfAdvert();
  /// Write a supported client request response into reply_data.
  int handleRequest(const mesh::Packet& request, ClientInfo* sender, uint32_t sender_timestamp, uint8_t* payload, size_t payload_len);

protected:
  /// Return the dimensionless configured airtime pacing factor.
  float getAirtimeBudgetFactor() const override {
    return _prefs.airtime_factor;
  }

  /// Log received raw RF bytes when packet logging is enabled.
  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;
  /// Log a decoded incoming packet when packet logging is enabled.
  void logRx(mesh::Packet* pkt, int len, float score) override;
  /// Log an outgoing packet when packet logging is enabled.
  void logTx(mesh::Packet* pkt, int len) override;
  /// Log a failed outgoing packet when packet logging is enabled.
  void logTxFail(mesh::Packet* pkt, int len) override;
  /// Pause an oversized post without charging an ACK miss.
  void onTxRejected(mesh::Packet* pkt, int len, uint32_t overBudget) override;

  /// Return receive delay in milliseconds from score and airtime.
  int calcRxDelay(float score, uint32_t air_time) const override;
  /// Return a shared formatted clock string for log entries.
  const char* getLogDateTime() override;
  /// Return scheduled flood retransmit delay in milliseconds.
  uint32_t getRetransmitDelay(const mesh::Packet* packet) override;
  /// Return scheduled direct retransmit delay in milliseconds.
  uint32_t getDirectRetransmitDelay(const mesh::Packet* packet) override;

  /// Return configured radio interference threshold.
  int getInterferenceThreshold() const override {
    return _prefs.interference_threshold;
  }
  /// Return whether channel-activity detection is enabled.
  bool getCADEnabled() const override {
    return _prefs.cad_enabled;
  }
  /// Return AGC reset interval in milliseconds.
  int getAGCResetInterval() const override {
    return ((int)_prefs.agc_reset_interval) * 4000;   // milliseconds
  }
  /// Return configured extra ACK transmission count.
  uint8_t getExtraAckTransmitCount() const override {
    return _prefs.multi_acks;
  }

  /// Apply room-specific handling to a received packet.
  mesh::DispatcherAction onRecvPacket(mesh::Packet* pkt) override;

  /// Apply configured forwarding and region policy to a packet.
  bool allowPacketForward(const mesh::Packet* packet) override;
  /// Process an authenticated anonymous request for this room.
  void onAnonDataRecv(mesh::Packet* packet, const uint8_t* secret, const mesh::Identity& sender, uint8_t* data, size_t len) override;
  /// Find a room client by public-key hash.
  int searchPeersByHash(const uint8_t* hash) override ;
  /// Copy the shared secret for a matched client index.
  void getPeerSharedSecret(uint8_t* dest_secret, int peer_idx) override;
  /// Process authenticated client data, posts and requests.
  void onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len) override;
  /// Store a returned client route and consume an embedded ACK.
  bool onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  /// Consume a push ACK and suppress forwarding when it targets this room.
  void onAckRecv(mesh::Packet* packet, uint32_t ack_crc) override;

#if ENV_INCLUDE_GPS == 1
  /// Apply saved GPS preferences to the sensor manager.
  void applyGpsPrefs() {
    sensors.setGpsUpdateInterval(_prefs.gps_interval);
    _prefs.getGpsPrefs()->apply(sensors);
  }
#endif

  /// Select request, default or unscoped transport for a flood reply.
  void sendFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size);

public:
  /// Borrow board, radio, clocks, random source and routing tables.
  MyMesh(mesh::MainBoard& board, mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::MeshTables& tables);

  /// Load room state and configure the radio from persistent preferences.
  void begin(FILESYSTEM* fs);
  /// Return the compiled firmware identifier.
  const char* getFirmwareVer() override { return FIRMWARE_VERSION; }
  /// Return the compiled build date.
  const char* getBuildDate() override { return FIRMWARE_BUILD_DATE; }
  /// Return the room role identifier.
  const char* getRole() override { return "room_server"; }
  /// Return the configured room name.
  const char* getNodeName() { return _prefs.node_name; }
  /// Return mutable room preferences owned by this instance.
  NodePrefs* getNodePrefs() {
    return &_prefs;
  }

  /// Persist room preferences and return write success.
  bool savePrefs() override {
    return _cli.savePrefs(_fs);
  }
  bool savePendingACL() override { return !dirty_contacts_expiry || acl.save(_fs, saveFilter); }

  /// Schedule a flood using the supplied scope and path width.
  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size);

  // CommonCLICallbacks
  /// Schedule a temporary radio profile and later reversion.
  void applyTempRadioParams(float freq, float bw, uint8_t sf, uint8_t cr, int timeout_mins) override;
  /// Erase room storage for an explicit factory reset.
  bool formatFileSystem() override;
  /// Schedule a local or scoped flood advertisement.
  bool sendSelfAdvertisement(int delay_millis, bool flood) override;
  /// Reschedule or stop the local advertisement timer.
  void updateAdvertTimer() override;
  /// Reschedule or stop the flood advertisement timer.
  void updateFloodAdvertTimer() override;

  /// Enable or disable packet logging.
  void setLoggingOn(bool enable) override { _logging = enable; }

  /// Remove the persisted packet log.
  bool eraseLogFile() override {
    return !_fs->exists(packet_log::Path) || _fs->remove(packet_log::Path);
  }

  /// Print the persisted packet log to local serial output.
  void dumpLogFile() override;
  /// Apply requested transmit power in dBm.
  void setTxPower(int8_t power_dbm) override;
  /// Apply boosted RX gain and report driver support.
  bool setRxBoostedGain(bool enable) override;

  /// Report that room neighbor listing is unsupported.
  void formatNeighborsReply(char *reply) override {
    strcpy(reply, "not supported");
  }
  /// Format core statistics into caller-owned reply.
  void formatStatsReply(char *reply) override;
  /// Format radio statistics into caller-owned reply.
  void formatRadioStatsReply(char *reply) override;
  /// Format packet statistics into caller-owned reply.
  void formatPacketStatsReply(char *reply) override;
  /// Start a temporary region-map import.
  void startRegionsLoad() override;
  /// Reject the pending map at the final blank line if the console dropped a line.
  void invalidateRegionsLoad(uint32_t session = 0) {
    if (region_load_active && session == region_load_session && (session || region_load_usb)) load_stack[0] = nullptr;
  }
  /// Discard a partial Ethernet import when its console closes.
  void checkRegionsSession(uint32_t session) {
    if (region_load_session && session != region_load_session) region_load_active = false;
  }
  /// Refresh the default flood transport scope.
  void onDefaultRegionChanged(const RegionEntry* r) override;

  /// Return the room identity owned by the mesh role.
  mesh::LocalIdentity& getSelfId() override { return self_id; }

  /// Persist only administrator ACL entries.
  static bool saveFilter(ClientInfo* client);

  /// Reset radio, mesh and routing statistics.
  void clearStats() override;
  /// Handle a room console command and write its reply.
  void handleCommand(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole = false, uint32_t session = 0);
  /// Service routing, MQTT observer, posts, ACKs and scheduled work.
  void loop();
};
