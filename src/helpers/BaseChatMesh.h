#pragma once

#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>
#include <helpers/AdvertDataHelpers.h>
#include <helpers/TxtDataHelpers.h>

#include "ContactInfo.h"

#define MAX_SEARCH_RESULTS   24

#define MSG_SEND_FAILED       0
#define MSG_SEND_SENT_FLOOD   1
#define MSG_SEND_SENT_DIRECT  2

#define REQ_TYPE_GET_STATUS      0x01   // same as _GET_STATS

#define RESP_SERVER_LOGIN_OK      0   // response to ANON_REQ

/// Visitor for read-only traversal of saved contacts.
class ContactVisitor {
public:
  /// Receive one contact from a traversal.
  virtual void onContactVisit(const ContactInfo& contact) = 0;
};

class BaseChatMesh;

/// Cursor over saved contact slots that adjusts after removal.
class ContactsIterator {
  int next_idx;
public:
  /// Start a cursor at a contact index.
  ContactsIterator(int start) { next_idx = start; }
  /// Copy the next contact into dest and advance the cursor.
  bool hasNext(const BaseChatMesh* mesh, ContactInfo& dest);
  /// Adjust the cursor after a contact slot is deleted.
  void removed(int index) { if (index < next_idx) --next_idx; }
};

#ifndef MAX_CONTACTS
  #define MAX_CONTACTS  32
#endif

#define MAX_ANON_CONTACTS  8

#ifndef MAX_CONNECTIONS
  #define MAX_CONNECTIONS  16
#endif

/// Remote server membership reported to the client.
struct ConnectionInfo {
  mesh::Identity server_id;
  bool active;
};

#include "ChannelDetails.h"

/// Shared contact, channel, messaging and connection behavior for chat roles.
class BaseChatMesh : public mesh::Mesh {

  friend class ContactsIterator;

  ContactInfo contacts[MAX_CONTACTS+MAX_ANON_CONTACTS];
  int num_contacts;
  int matching_peer_indexes[MAX_SEARCH_RESULTS];
  unsigned long txt_send_timeout;
#ifdef MAX_GROUP_CHANNELS
  ChannelDetails channels[MAX_GROUP_CHANNELS];
  int num_channels;  // only for addChannel()
#endif
  mesh::Packet* _pendingLoopback;
  uint8_t temp_buf[MAX_TRANS_UNIT];
  ConnectionInfo connections[MAX_CONNECTIONS];

  /// Create a plain-text packet and calculate its expected ACK.
  mesh::Packet* composeMsgPacket(const ContactInfo& recipient, uint32_t timestamp, uint8_t attempt, const char *text, uint32_t& expected_ack);
  /// Send an ACK over a saved direct path or a flood fallback.
  void sendAckTo(const ContactInfo& dest, const uint8_t* ack_hash, uint8_t ack_len=4);

protected:
  /// Borrow mesh dependencies and initialize contact and channel state.
  BaseChatMesh(mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::PacketManager& mgr, mesh::MeshTables& tables)
      : mesh::Mesh(radio, ms, rng, rtc, mgr, tables)
  {
    resetContacts();

  #ifdef MAX_GROUP_CHANNELS
    memset(channels, 0, sizeof(channels));
    num_channels = 0;
  #endif
    txt_send_timeout = 0;
    _pendingLoopback = NULL;
    memset(connections, 0, sizeof(connections));
  }

  /// Cancel text timeouts and connection state after TX authorization changes.
  void onTxPermissionChanged() override {
    txt_send_timeout = 0;
    memset(connections, 0, sizeof(connections));
  }

  /// Advance the clock beyond the latest saved contact edit.
  void bootstrapRTCfromContacts();

  /// Insert a durable contact at its saved slot. Returns false when invalid or full.
  bool restoreContactAt(const ContactInfo& contact, uint16_t slot) {
    if (slot > getNumContacts() || getNumContacts() >= MAX_CONTACTS || contact.type == ADV_TYPE_NONE) return false;
    const int pos = MAX_ANON_CONTACTS + slot;
    for (int i = num_contacts; i > pos; --i) contacts[i] = contacts[i - 1];
    contacts[pos] = contact;
    contacts[pos].shared_secret_valid = false;
    ++num_contacts;
    return true;
  }

  /// Clear transient slots and reset saved contact count.
  void resetContacts() {
    memset(contacts, 0, sizeof(contacts[0])*MAX_ANON_CONTACTS);   // set all to have type = ADV_TYPE_NONE(0)
    num_contacts = MAX_ANON_CONTACTS;  // seed the first contacts for anon requests
  }
  /// Replace contact fields from a valid advertisement.
  void populateContactFromAdvert(ContactInfo& ci, const mesh::Identity& id, const AdvertDataParser& parser, uint32_t timestamp);
  /// Allocate transient or saved contact space, using overwrite policy if full.
  ContactInfo* allocateContactSlot(bool transient_only=false); // helper to find slot for new contact

  /// Allocate an ordinary slot before removing any matching temporary entry.
  ContactInfo* prepareSavedContact(ContactInfo* existing);

  /// Return whether this role automatically adds discovered contacts.
  virtual bool isAutoAddEnabled() const { return true; }
  /// Return whether an advertisement type is eligible for auto-add.
  virtual bool shouldAutoAddContactType(uint8_t type) const { return true; }
  /// Notify a role when its contact store is full.
  virtual void onContactsFull() {};
  /// Return whether the oldest non-favourite contact may be replaced.
  virtual bool shouldOverwriteWhenFull() const { return false; }
  /// Return the auto-add hop limit. Zero permits any path.
  virtual uint8_t getAutoAddMaxHops() const { return 0; }  // 0 = no limit, 1 = direct (0 hops), N = up to N-1 hops
  /// Notify a role before replacing a saved contact.
  virtual void onContactOverwrite(const uint8_t* pub_key) {};
  /// Notify a role of a new or changed discovered contact.
  virtual void onDiscoveredContact(ContactInfo& contact, bool is_new, uint8_t path_len, const uint8_t* path) = 0;
  /// Keep the recipient identity stable across contact moves and replacements.
  struct PendingAck {
    uint32_t msg_sent;
    uint32_t ack;
    mesh::Identity peer;
    bool occupied;
    uint32_t room_post_id;  // App timestamp and text, independent of the attempt number.
    uint32_t room_timestamp;  // Companion time used on the wire, zero for direct messages.
  };
  /// Consume a match even when its peer no longer has a route or contact.
  bool consumeAck(PendingAck& entry, const uint8_t* data, ContactInfo*& peer);
  /// Match an incoming ACK and identify its peer if the contact still exists.
  virtual bool processAck(const uint8_t* data, ContactInfo*& peer) = 0;
  /// Report every returned route and whether it changed.
  virtual void onContactPathUpdated(const ContactInfo& contact, bool changed) = 0;
  /// Apply a returned route and optional embedded response.
  virtual bool onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path, uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len);
  /// Notify a role of reception and any sync change.
  virtual void onContactHeard(const ContactInfo&, bool syncChanged) {}
  /// Defer the replay cursor when a room post still needs a host handoff.
  virtual bool deferRoomCursor() const { return false; }
  /// Invalidate ownership metadata before an occupied transient slot is replaced.
  virtual void onTransientContactReuse(const ContactInfo&) {}
  /// Find the sole room represented by an inbox prefix.
  ContactInfo* uniqueInboxRoom(const uint8_t* key, bool includeTransient = false);
  /// Advance the cursor only if the handed-off prefix identifies one room.
  void commitRoomHandoff(const uint8_t* key, uint32_t timestamp);
  /// Return true to acknowledge accepted contact text, false to allow a retry.
  virtual bool onMessageRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char *text) = 0;
  /// Deliver authenticated command data from a contact.
  virtual void onCommandDataRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char *text) = 0;
  /// Handle a contact CLI command into caller-owned reply.
  virtual void onCLICommandRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char *text, char* reply) = 0;
  /// Return true to acknowledge acceptance of a signed post.
  virtual bool onSignedMessageRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const uint8_t *sender_prefix, const char *text) = 0;
  /// Estimate a flood response timeout in milliseconds.
  virtual uint32_t calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const = 0;
  /// Estimate a direct response timeout in milliseconds.
  virtual uint32_t calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const = 0;
  /// Notify a role when text send confirmation expires.
  virtual void onSendTimeout() = 0;
  /// Deliver a decoded group text message.
  virtual void onChannelMessageRecv(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t timestamp, const char *text) = 0;
  /// Deliver a decoded group datagram when supported.
  virtual void onChannelDataRecv(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint16_t data_type,
                                 const uint8_t* data, size_t data_len) {}
  /// Handle a contact request and write a bounded reply.
  virtual uint8_t onContactRequest(const ContactInfo& contact, uint32_t sender_timestamp, const uint8_t* data, uint8_t len, uint8_t* reply) = 0;
  /// Deliver a response from an authenticated contact.
  virtual void onContactResponse(const ContactInfo& contact, const uint8_t* data, uint8_t len) = 0;
  /// Schedule a retry using a newly returned route.
  virtual void handleReturnPathRetry(const ContactInfo& contact, const uint8_t* path, uint8_t path_len);

  /// Flood a packet toward a contact with role-selected scope.
  virtual void sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis=0);
  /// Flood a group packet with role-selected scope.
  virtual void sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis=0);

  /// Load an advert blob by key prefix when storage is available.
  virtual int  getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[], size_t dest_capacity) { return 0; }  // not implemented
  /// Persist an advert blob when storage is available.
  virtual bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], int len) { return false; }

  /// Validate and merge an advertisement into contact state.
  void onAdvertRecv(mesh::Packet* packet, const mesh::Identity& id, uint32_t timestamp, const uint8_t* app_data, size_t app_data_len) override;
  /// Resolve a contact from a public-key hash.
  int searchPeersByHash(const uint8_t* hash) override;
  /// Copy the selected contact shared secret into dest_secret.
  void getPeerSharedSecret(uint8_t* dest_secret, int peer_idx) override;
  /// Dispatch decrypted peer data to message or request handlers.
  void onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len) override;
  /// Re-acknowledge validated text for a retained room post.
  void onPeerTextRetry(mesh::Packet*, int, const uint8_t*, uint8_t*, size_t) override;
  /// Send the normal signed post acknowledgment after validated acceptance.
  void ackSignedPost(const ContactInfo&, mesh::Packet*, const uint8_t*, uint8_t*);
  /// Check whether the matching signed room post is still owned by the inbox.
  virtual bool claimSignedPostRetry(const ContactInfo&, mesh::Packet*, uint32_t, const uint8_t*, const char*) { return false; }
  /// Handle a peer-returned path and optional embedded response.
  bool onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  /// Process an ACK and suppress relaying when addressed here.
  void onAckRecv(mesh::Packet* packet, uint32_t ack_crc) override;
#ifdef MAX_GROUP_CHANNELS
  /// Return matching group channels up to max_matches.
  int searchChannelsByHash(const uint8_t* hash, mesh::GroupChannel channels[], int max_matches) override;
#endif
  /// Decode and deliver group text or data.
  void onGroupDataRecv(mesh::Packet* packet, uint8_t type, const mesh::GroupChannel& channel, uint8_t* data, size_t len) override;

  /// Record a successful server login.
  bool startConnection(const ContactInfo& contact);
  /// Forget a server login by full public key.
  void stopConnection(const uint8_t* pub_key);
  /// Return whether a full public key has a connection slot.
  bool hasConnectionTo(const uint8_t* pub_key);

public:
  /// Create a local chat advertisement with a name.
  mesh::Packet* createSelfAdvert(const char* name);
  /// Create a local chat advertisement with location.
  mesh::Packet* createSelfAdvert(const char* name, double lat, double lon);
  /// Send contact text for attempts 0 through 254 and return status, timeout and ACK.
  int  sendMessage(const ContactInfo& recipient, uint32_t timestamp, uint8_t attempt, const char* text, uint32_t& expected_ack, uint32_t& est_timeout);
  /// Send a contact command and return MSG_SEND status and timeout.
  int  sendCommandData(const ContactInfo& recipient, uint32_t timestamp, uint8_t attempt, uint8_t txt_type, const char* text, uint32_t& est_timeout);
  /// Send bounded text to a group channel.
  bool sendGroupMessage(uint32_t timestamp, mesh::GroupChannel& channel, const char* sender_name, const char* text, int text_len);
  /// Send bounded binary data to a group channel.
  bool sendGroupData(mesh::GroupChannel& channel, uint8_t* path, uint8_t path_len, uint16_t data_type, const uint8_t* data, int data_len);
  /// Send an anonymous encrypted login request and report routing status.
  int  sendLogin(const ContactInfo& recipient, const char* password, uint32_t& est_timeout);
  /// Send an anonymous request and report tag and timeout.
  int  sendAnonReq(const ContactInfo& recipient, const uint8_t* data, uint8_t len, uint32_t& tag, uint32_t& est_timeout);
  /// Send a typed contact request and report tag and timeout.
  int  sendRequest(const ContactInfo& recipient, uint8_t req_type, uint32_t& tag, uint32_t& est_timeout);
  /// Send raw contact request bytes and report tag and timeout.
  int  sendRequest(const ContactInfo& recipient, const uint8_t* req_data, uint8_t data_len, uint32_t& tag, uint32_t& est_timeout);
  /// Share one contact advertisement locally without relay hops.
  bool shareContactZeroHop(const ContactInfo& contact);
  /// Copy a contact advertisement into dest_buf. Returns byte length.
  uint8_t exportContact(const ContactInfo& contact, uint8_t dest_buf[], size_t dest_capacity);
  /// Import a valid contact advertisement into local state.
  bool importContact(const uint8_t src_buf[], uint8_t len);
  /// Clear the saved outgoing route to a contact.
  void resetPathTo(ContactInfo& recipient);
  /// Visit up to last_n contacts ordered by recent advertisement.
  void scanRecentContacts(int last_n, ContactVisitor* visitor);
  /// Find a contact by name prefix.
  ContactInfo* searchContactsByPrefix(const char* name_prefix);
  /// Find a contact by a public-key prefix.
  ContactInfo* lookupContactByPubKey(const uint8_t* pub_key, int prefix_len);
  /// Delete a saved contact and adjust an active iterator.
  bool  removeContact(ContactInfo& contact, ContactsIterator* active = nullptr);
  /// Add a saved contact if capacity remains.
  bool  addContact(const ContactInfo& contact);
  /// Return saved plus transient contact slots in use.
  int getTotalContactSlots() const { return num_contacts; }
  /// Return saved contact count, excluding transient slots.
  int getNumContacts() const { return num_contacts - MAX_ANON_CONTACTS; }  // don't include the reserved slots at start
  /// Copy a contact by full storage index, including transient slots.
  bool getContactByIdx(uint32_t idx, ContactInfo& contact);
  /// Construct an iterator over saved contacts.
  ContactsIterator startContactsIterator();
  /// Add a group channel and return its stored slot.
  ChannelDetails* addChannel(const char* name, const char* psk_base64);
  /// Copy one group channel by index.
  bool getChannel(int idx, ChannelDetails& dest);
  /// Replace one group channel by index.
  bool setChannel(int idx, const ChannelDetails& src);
  /// Return the index of a matching group channel.
  int findChannelIdx(const mesh::GroupChannel& ch);

  /// Request persistence from a concrete chat role and report success.
  virtual bool savePrefs() { return false; }
  /// Return false if pending contact edits prevent an orderly shutdown.
  virtual bool flushPendingContacts() { return true; }
  /// Enter role-specific command recovery mode.
  virtual void enterCLIRescue() { }

  /// Service mesh packets, text timeouts and pending loopback.
  void loop();
};
