#pragma once

#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>
#include <helpers/IdentityStore.h>

#define PERM_ACL_ROLE_MASK     3   // lower 2 bits
#define PERM_ACL_GUEST         0
#define PERM_ACL_READ_ONLY     1
#define PERM_ACL_READ_WRITE    2
#define PERM_ACL_ADMIN         3

#define OUT_PATH_UNKNOWN  0xFF

/// One bounded ACL entry with persistent routing and transient session state.
struct ClientInfo {
  mesh::Identity id;
  uint8_t permissions;
  uint8_t out_path_len;
  uint8_t out_path[MAX_PATH_SIZE];
  uint8_t shared_secret[PUB_KEY_SIZE];
  uint32_t last_timestamp;   // by THEIR clock  (transient)
  uint32_t last_req_timestamp;
  uint32_t last_activity;    // by OUR clock    (transient)
  bool shared_login;         // logged in with a guest or read-only password, never saved (transient)
  union  {
    /// Room cursor and retry state. Only sync_since is serialized.
    struct {
      uint32_t sync_since;  // sync messages SINCE this timestamp (by OUR clock)
      mesh::Packet* pending_push;
      uint32_t pending_ack;
      uint32_t blocked_airtime;  // Head post cannot fit the current duty window.
      uint32_t sent_acks[4];
      uint32_t push_post_timestamp;
      uint32_t prior_cursor;  // Reported before the room pushed this timestamp.
      unsigned long ack_timeout;
      uint32_t login_ready;  // Bounded grace for this client's login response.
      uint8_t  push_failures;
      uint8_t  sent_mask;
      uint8_t  direct_mask;
      uint8_t  first_attempt;
      uint8_t  pending_attempt;
      bool awaiting_ack;
      bool lastWasPost;
      uint8_t lastPostFlags;
      uint32_t lastPostHash;
    } room;
    /// Sensor subscription and last transmitted values.
    struct {
      uint32_t sync_since;  // Preserve the room cursor across role changes.
      uint32_t expires_at;  // Seconds since boot.
      uint32_t push_tag;
      uint16_t scope_region_id;  // scope to use when sending telemetry to this client/subscriber
      uint8_t  min_deltas_len;
      uint8_t  min_deltas[14];  // LPP encoded
      uint8_t  prev_telem[14];  // LPP encoded
    } sensor;
  } extra;
  
  /// Apply validated threshold records, preserving samples for an unchanged subscription.
  void subscribe(const uint8_t* deltas, uint8_t len, uint32_t now, uint16_t seconds);
  /// Discard subscriptions that expired, even if the wall clock moved backwards.
  bool subscribed(uint32_t now);
  /// Remember monitored readings only after the outgoing packet was queued.
  void recordTelemetry(const uint8_t* data, uint8_t size);

  /// Test the role bits without granting other permission flags.
  bool isAdmin() const { return (permissions & PERM_ACL_ROLE_MASK) == PERM_ACL_ADMIN; }
};

#ifndef MAX_CLIENTS
  #define MAX_CLIENTS           32
#endif

/// Own a fixed client table and borrow its mounted filesystem after load.
class ClientACL {
  FILESYSTEM* _fs;
  ClientInfo clients[MAX_CLIENTS];
  int num_clients;
  void (*beforeRemove)(ClientInfo&, void*) = nullptr;
  void* removalContext = nullptr;

public:
  /// Start with no clients or attached filesystem.
  ClientACL() { 
    memset(clients, 0, sizeof(clients));
    num_clients = 0;
  }
  /** Load validated primary or backup entries and derive shared secrets.
   * Enter local storage recovery on an unreadable or invalid committed store.
   */
  void load(FILESYSTEM* _fs, const mesh::LocalIdentity& self_id);
  /// Commit saved entries with an optional filter. Transient logins are omitted.
  bool save(FILESYSTEM* _fs, bool (*filter)(ClientInfo*)=NULL);
  /// Notify a role before an entry with pending work leaves the table.
  void setRemovalHandler(void (*handler)(ClientInfo&, void*), void* context) {
    beforeRemove = handler;
    removalContext = context;
  }
  /// Remove both committed copies, then clear RAM only after successful removal.
  bool clear();

  /// Borrow the first prefix match, or return nullptr. Supply key_len from 1 to PUB_KEY_SIZE bytes.
  ClientInfo* getClient(const uint8_t* pubkey, int key_len);
  /** Return an existing or new entry, evicting nonadmins when full.
   * Shared logins never evict saved entries. The returned pointer belongs to this table.
   */
  ClientInfo* putClient(const mesh::Identity& id, uint8_t init_perms, bool shared_login=false);
  /** Add or update a full-key role, or remove a matching prefix for guest.
   * On removal, report the index before compaction if requested.
   * Changes remain in RAM until save succeeds.
   */
  bool applyPermissions(const mesh::LocalIdentity& self_id, const uint8_t* pubkey, int key_len, uint8_t perms,
                        int* removed = nullptr);

  /// Limit a response to the companion frame or the requested flood path return.
  static uint8_t replyCapacity(const mesh::Packet& request);
  /// Append whole rows after a four-byte tag and return the total response length.
  uint8_t writeAccessList(uint8_t (&reply)[MAX_PACKET_PAYLOAD], const mesh::Packet& request, bool adminsOnly) const;

  /// Number of active array positions, including transient entries.
  int getNumClients() const { return num_clients; }
  /// Borrow an entry by an index below getNumClients().
  ClientInfo* getClientByIdx(int idx) { return &clients[idx]; }
};
