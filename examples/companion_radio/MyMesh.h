#pragma once

#include <Arduino.h>
#include <Mesh.h>

/*------------ Frame Protocol --------------*/
#define FIRMWARE_VER_CODE 14

#if defined(NRF52_PLATFORM)
#include <InternalFileSystem.h>
#endif

#include "DataStore.h"
#include <helpers/CompanionNodePrefs.h>

#include <RTClib.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/MultiSerialInterface.h>
#include <helpers/IdentityStore.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <target.h>

/* ---------------------------------- CONFIGURATION ------------------------------------- */

#ifndef LORA_BW
#define LORA_BW 250
#endif
#ifndef LORA_SF
#define LORA_SF 10
#endif
#ifndef LORA_CR
#define LORA_CR 5
#endif
#ifndef LORA_TX_POWER
#define LORA_TX_POWER 20
#endif
#ifndef MAX_LORA_TX_POWER
#define MAX_LORA_TX_POWER LORA_TX_POWER
#endif

#ifndef MAX_CONTACTS
#define MAX_CONTACTS 100
#endif

#ifndef OFFLINE_QUEUE_SIZE
#define OFFLINE_QUEUE_SIZE 16
#endif

#ifndef BLE_NAME_PREFIX
#define BLE_NAME_PREFIX "MeshCore-"
#endif

#include <helpers/BaseChatMesh.h>
#include <helpers/TransportKeyStore.h>
#include <helpers/MeshEventListener.h>

/* -------------------------------------------------------------------------------------- */

#define REQ_TYPE_GET_STATUS             0x01 // same as _GET_STATS
#define REQ_TYPE_KEEP_ALIVE             0x02
#define REQ_TYPE_GET_TELEMETRY_DATA     0x03
#define REQ_TYPE_GET_OWNER_INFO         0x07

/// Recent advert identity, path and receive time.
struct AdvertPath {
  uint8_t pubkey_prefix[7];
  uint8_t path_len;
  uint32_t recv_timestamp;
  uint8_t path[MAX_PATH_SIZE];
};

/// Companion mesh role and its client protocol, radio and persistence handlers.
class MyMesh : public BaseChatMesh, public DataStoreHost {
public:
  /// Bind the radio, random source, clock, routing tables and store.
  MyMesh(mesh::Radio &radio, mesh::RNG &rng, mesh::RTCClock &rtc, SimpleMeshTables &tables, DataStore& store);

  /// Restore identity and preferences, initialize contacts and configure radio.
  void begin();
#if defined(ETHERNET_ENABLED) || defined(ENABLE_WIFI_INTERFACE)
  /// Return whether the optional companion TCP listener is enabled.
  bool tcpEnabled() const;
#endif
  /// Attach the local companion transport manager.
  void startInterface(MultiSerialInterface& serial);
  /// Register the UI listener for mesh events.
  void setListener(MeshEventListener* listener) { _listener = listener; }

  /// Return the configured node name.
  const char *getNodeName();
  /// Return the active companion preferences.
  NodePrefs *getNodePrefs();
  /// Return the active six-digit BLE pairing PIN.
  uint32_t getBLEPin();
  /// Set the active BLE pairing PIN for this session.
  void setBLEPin(uint32_t active_pin);

  /// Advance mesh, client, cache and deferred persistence work.
  void loop();
  /// Decode one complete companion command frame by byte length.
  void handleCmdFrame(size_t len);

  /// Switch the local serial console into filesystem rescue mode.
  void enterCLIRescue() override;
  /// Persist active companion preferences through the checked save path.
  bool savePrefs() override { return savePrefsChecked(); }

protected:
  /// Save a BLE PIN and restore the prior value if persistence fails.
  bool savePin(uint32_t pin) {
    const auto previous = _prefs.ble_pin;
    _prefs.ble_pin = pin;
    if (savePrefsChecked()) return true;
    _prefs.ble_pin = previous;
    return false;
  }

  /// Save current preferences and clear dirty state only on success.
  bool savePrefsChecked() {
    _prefs.node_lat = sensors.node_lat;
    _prefs.node_lon = sensors.node_lon;
    prefsFailed = !_store->savePrefs(_prefs);
    if (prefsFailed) return false;
    _prefs.clearDirty();
    return true;
  }

  /// Return the configured RF airtime factor.
  float getAirtimeBudgetFactor() const override;
  /// Return the configured channel interference threshold.
  int getInterferenceThreshold() const override;
  /// Return whether CAD is enabled in active preferences.
  bool getCADEnabled() const override;
  /// Return the configured AGC reset interval in milliseconds.
  int getAGCResetInterval() const override {
    return ((int)_prefs.agc_reset_interval) * 4000;   // milliseconds
  }
  /// Compute receive-based relay delay in milliseconds from score and airtime.
  int calcRxDelay(float score, uint32_t air_time) const override;
  /// Choose a randomized flood retry delay from estimated airtime.
  uint32_t getRetransmitDelay(const mesh::Packet *packet) override;
  /// Choose a randomized direct retry delay from estimated airtime.
  uint32_t getDirectRetransmitDelay(const mesh::Packet *packet) override;
  /// Return the configured number of extra ACK transmissions.
  uint8_t getExtraAckTransmitCount() const override;
  /// Accept floods without an additional companion receive filter.
  bool filterRecvFloodPacket(mesh::Packet* packet) override;
  /// Return the saved repeater forwarding permission.
  bool allowPacketForward(const mesh::Packet* packet) override;

  /// Queue a flood with an explicit scope and configured path width.
  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis);
  /// Queue a contact flood with the selected or default scope.
  void sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis=0) override;
  /// Queue a channel flood with the selected or default scope.
  void sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis=0) override;

  /// Report whether a connected companion requests raw RF frames.
  bool wantsRawRx() const override { return _serial && _serial->isConnected(); }
  /// Forward a bounded raw RF frame and signal values to the companion.
  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;
  /// Return whether all valid unknown adverts may add contacts.
  bool isAutoAddEnabled() const override;
  /// Check the configured auto-add mask for a contact type.
  bool shouldAutoAddContactType(uint8_t type) const override;
  /// Return whether auto-add may replace the oldest eligible contact.
  bool shouldOverwriteWhenFull() const override;
  /// Return the maximum advert hop count accepted for auto-add.
  uint8_t getAutoAddMaxHops() const override;
  /// Notify the companion when contact capacity is exhausted.
  void onContactsFull() override;
  /// Notify the companion when auto-add replaces a contact.
  void onContactOverwrite(const uint8_t* pub_key) override;
  /// Report a matching path discovery or delegate path handling to the base mesh.
  bool onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path, uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  /// Notify listeners and schedule persistence for a discovered contact.
  void onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) override;
  /// Notify the app of returned paths and save changes.
  void onContactPathUpdated(const ContactInfo &contact, bool changed) override;
  /// Match an ACK to an expected message and its contact.
  bool processAck(const uint8_t* data, ContactInfo*& peer) override;
  /// Clear pending ACKs when TX permission changes.
  void onTxPermissionChanged() override {
    BaseChatMesh::onTxPermissionChanged();
    for (auto& entry : expected_ack_table) entry = {};
  }
  /// Accept a new or already queued contact message and notify the client.
  bool queueMessage(const ContactInfo &from, uint8_t txt_type, mesh::Packet *pkt, uint32_t sender_timestamp,
                    const uint8_t *extra, int extra_len, const char *text, bool retained_only = false);

  /// Schedule persistence only when contact sync state changed.
  void onContactHeard(const ContactInfo& from, bool syncChanged) override;
  /// Return true when the companion queues the direct message.
  bool onMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                     const char *text) override;
  /// Deliver received command data to the companion.
  void onCommandDataRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                         const char *text) override;
  /// Handle a received remote CLI command within the reply buffer.
  void onCLICommandRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                         const char *text, char* reply) override;
  /// Defer room cursor advancement beyond RF reception.
  bool deferRoomCursor() const override { return true; }
  /// Return true when the companion queues the signed room post.
  bool onSignedMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                           const uint8_t *sender_prefix, const char *text) override;
  /// Allow locally addressed duplicate text to reach the retained room lookup.
  bool retryDuplicatePeerText() const override;
  /// Permit an ACK for this exact retained room post within the duplicate ACK budget.
  bool claimSignedPostRetry(const ContactInfo&, mesh::Packet*, uint32_t, const uint8_t*, const char*) override;
  /// Arm a duplicate ACK only after a successful login to this room.
  void armRoomRetry(const ContactInfo&);
  /// Invalidate retry ownership while frames from an older contact set remain.
  void invalidateRoomRetry(const uint8_t* key);
  /// A replaced transient contact may have left a signed inbox frame.
  void onTransientContactReuse(const ContactInfo& contact) override {
    if (!contact.isEmptySlot()) invalidateRoomRetry(contact.id.pub_key);
  }
  /// Deliver a received channel text message to the companion.
  void onChannelMessageRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint32_t timestamp,
                            const char *text) override;
  /// Deliver received channel data to the companion.
  void onChannelDataRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint16_t data_type,
                         const uint8_t *data, size_t data_len) override;

  /// Handle a contact request and write a bounded response.
  uint8_t onContactRequest(const ContactInfo &contact, uint32_t sender_timestamp, const uint8_t *data,
                           uint8_t len, uint8_t *reply) override;
  /// Handle a response to a pending contact request.
  void onContactResponse(const ContactInfo &contact, const uint8_t *data, uint8_t len) override;
  /// Deliver received control data to the companion.
  void onControlDataRecv(mesh::Packet *packet) override;
  /// Deliver received raw data to the companion.
  void onRawDataRecv(mesh::Packet *packet) override;
  /// Report received trace route data to the companion.
  void onTraceRecv(mesh::Packet *packet, uint32_t tag, uint32_t auth_code, uint8_t flags,
                   const uint8_t *path_snrs, const uint8_t *path_hashes, uint8_t path_len) override;

  /// Compute a flood acknowledgement timeout in milliseconds.
  uint32_t calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const override;
  /// Compute a direct acknowledgement timeout in milliseconds.
  uint32_t calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const override;
  /// Take no additional action on an outbound send timeout.
  void onSendTimeout() override;

  // DataStoreHost methods
  /// Restore a contact into its saved slot.
  bool onContactLoaded(const ContactInfo& contact, uint16_t slot) override { return restoreContactAt(contact, slot); }
  /// Remove a restored contact by full public key.
  void onContactRemoved(const uint8_t* key) override {
    if (auto* contact = lookupContactByPubKey(key, PUB_KEY_SIZE)) {
      if (removeContact(*contact)) invalidateRoomRetry(key);
    }
  }
  /// Read a contact by index and return false at the end of the list.
  bool getContactForSave(uint32_t idx, ContactInfo& contact) override { return getContactByIdx(idx, contact); }
  /// Restore a channel at its saved index.
  bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) override { return setChannel(channel_idx, ch); }
  /// Read a channel at its saved index.
  bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) override { return getChannel(channel_idx, ch); }

  /// Clear session-bound owner, login and data requests.
  void clearPendingReqs() {
    if (!room_retry_armed) room_retry_peer = {};
    pending_owner = false;
    pending_login = pending_status = pending_telemetry = pending_discovery = pending_req = 0;
  }

public:
#if ENV_INCLUDE_GPS == 1
  /// Apply saved GPS interval and sensor preferences.
  void applyGpsPrefs() {
    sensors.setGpsUpdateInterval(_prefs.gps_interval);
    _prefs.getGpsPrefs()->apply(sensors);
  }
#endif

  /// Keep M1 awake for queued sends and imminent contact saves.
  bool hasPendingWork() const;

private:
  /// Send a successful companion response frame.
  void writeOKFrame();
  /// Send a companion response with the supplied error code.
  void writeErrFrame(uint8_t err_code);
  /// Report that this companion command is disabled.
  void writeDisabledFrame();
  /// Serialize one bounded contact response frame.
  bool writeContactRespFrame(uint8_t code, const ContactInfo &contact);
  /// Decode a contact update and its modification time from a client frame.
  void updateContactFromFrame(ContactInfo &contact, uint32_t& last_mod, const uint8_t *frame, int len);
  /// Return false if the queue is full and no channel message can be replaced.
  bool addToOfflineQueue(const uint8_t frame[], int len);
  /// Read a contact advert from pending changes or durable storage.
  int getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[], size_t dest_capacity) override;
  /// Pending advert cache update for a possible eviction and replacement.
  struct CacheChange {
    uint8_t key[PUB_KEY_SIZE];
    uint8_t bytes[MAX_TRANS_UNIT];
    uint8_t len;  // zero means deletion
  } cacheChanges[2];
  uint8_t cacheCount = 0;
  uint16_t cacheFailures = 0;

  /// Increment the saturated advert cache failure counter.
  void cacheFailed() {
    if (cacheFailures != UINT16_MAX) ++cacheFailures;
  }

  /// Queue one advert cache update without filesystem access in a receive callback.
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], int len) override {
    if (key_len != PUB_KEY_SIZE || len < 0 || len > MAX_TRANS_UNIT) {
      cacheFailed();
      return false;
    }
    uint8_t index = 0;
    while (index < cacheCount && memcmp(cacheChanges[index].key, key, PUB_KEY_SIZE)) ++index;
    if (index == sizeof(cacheChanges) / sizeof(cacheChanges[0])) {
      cacheFailed();
      return false;
    }
    if (index == cacheCount) ++cacheCount;
    auto& pending = cacheChanges[index];
    memcpy(pending.key, key, PUB_KEY_SIZE);
    pending.len = len;
    if (len) memcpy(pending.bytes, src_buf, len);
    return true;  // queued only, no filesystem access from receive callbacks
  }

  /// Persist pending advert cache updates outside receive callbacks.
  void flushCache() {
    for (uint8_t i = 0; i < cacheCount; ++i) {
      const auto& change = cacheChanges[i];
      const bool saved = change.len
          ? _store->putBlobByKey(change.key, PUB_KEY_SIZE, change.bytes, change.len)
          : _store->deleteBlobByKey(change.key, PUB_KEY_SIZE);
      if (!saved) cacheFailed();
    }
    cacheCount = 0;
  }

  /// Parse one local filesystem rescue command.
  void checkCLIRescueCmd();
#ifndef ENABLE_USB_INTERFACE
  /// Process local serial commissioning when USB companion mode is absent.
  void checkLocalProvisioning();
#endif
  /// Parse a local or remote text command into a bounded reply.
  bool handleCommand(const char* text, uint32_t sender_timestamp, char* reply, bool local = false);
  /// Service companion transport input, output and sync.
  void checkSerialInterface();
  /// Check a requested client radio frequency against supported bands.
  bool isValidClientRepeatFreq(uint32_t f) const;

  /// Persist and verify all channel slots.
  bool saveChannels() { return _store->saveChannels(this); }
  /// Save pending contacts and schedule a bounded retry after failure.
  bool saveContacts();
  bool flushPendingContacts() override { return !dirty_contacts_expiry || saveContacts(); }
  /// Cancel pending writes and start an explicit storage erase.
  bool eraseStorage(bool rebuild = false);

  DataStore* _store;
  NodePrefs _prefs;
  uint32_t pending_login;
  uint32_t pending_status;
  uint32_t pending_telemetry, pending_discovery;   // pending _TELEMETRY_REQ
  uint32_t pending_req;   // pending _BINARY_REQ
  bool pending_owner = false;
  MultiSerialInterface* _serial;
  uint32_t _serialGeneration = 0;
  bool roomReplyPending = false;
  MeshEventListener* _listener;

  ContactsIterator _iter;
  uint32_t _iter_filter_since;
  uint32_t _iter_started_at;
  uint32_t _most_recent_lastmod;
  uint32_t _active_ble_pin;
  bool _iter_started;
  bool _cli_rescue;
  bool send_unscoped;   // force un-scoped flood (instead of using send_scope)
  bool identityRestored = false;
  char cli_command[MAX_FRAME_SIZE];
  char reply_buf[166];
  uint8_t app_target_ver;
  uint8_t *sign_data;
  uint32_t sign_data_len;
  unsigned long dirty_contacts_expiry;
  bool contactsFailed = false, prefsFailed = false;
  /// Schedule the next contact save after a real edit.
  void scheduleContacts(const uint8_t* key);
  /// Report whether requested radio settings took effect.
  void reportRadioApply(bool accepted, bool wasGranted);

  TransportKey send_scope;

  uint8_t cmd_frame[MAX_FRAME_SIZE + 1];
  uint8_t out_frame[MAX_FRAME_SIZE + 1];
  CayenneLPP telemetry;

  /// Bounded companion frame retained while the client is disconnected.
  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
    bool staleRoom;

    /// Identify whether this queued frame contains a channel message.
    bool isChannelMsg() const;
    /// Identify signed text fetched from a room.
    bool isSignedPost() const;
  };
  mesh::Identity room_retry_peer{};
  bool room_retry_armed = false;
  /// Retire the inbox head and record its completed room handoff.
  void finishInboxReply();
  int offline_queue_len;
  Frame offline_queue[OFFLINE_QUEUE_SIZE];

  #define EXPECTED_ACK_TABLE_SIZE 8
  PendingAck expected_ack_table[EXPECTED_ACK_TABLE_SIZE]{}; // circular table
  int next_ack_idx;

  #define ADVERT_PATH_TABLE_SIZE   16
  AdvertPath advert_paths[ADVERT_PATH_TABLE_SIZE]; // circular table
};

extern MyMesh the_mesh;
