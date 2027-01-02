#include <FS.h>
#include <Mesh.h>
#include <RoomPost.h>
#include <SHA256.h>
#include <TerminalFlood.h>
#include <algorithm>
#include <cstdlib>
#include <deque>
#include <helpers/BaseSerialInterface.h>
#include <helpers/ReplyEchoGuard.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <iostream>
#include <openssl/hmac.h>
#include <string>
#include <vector>

#define FILESYSTEM fs::FS
#include "definitions.inc"

namespace file_snapshot {
[[noreturn]] void storageError() { std::abort(); }
}
#include <helpers/ClientACL.cpp>

using mesh::Packet;
using Frame = std::vector<uint8_t>;

static void require(bool condition, const char *description) {
  if (!condition) {
    std::cerr << "FAIL " << description << '\n';
    std::exit(1);
  }
}

static uint64_t tick;
static uint64_t arduinoUptimeMillis() {
  return tick;
}

/// Provide wire functions for the host fixture.
namespace mesh {
Identity::Identity() : pub_key{} {}
LocalIdentity::LocalIdentity() : prv_key{} {}
bool Identity::verify(const uint8_t *, const uint8_t *, int) const {
  std::abort();
}
void LocalIdentity::sign(uint8_t *, const uint8_t *, int) const {
  std::abort();
}
void LocalIdentity::calcSharedSecret(uint8_t *secret, const uint8_t *) const {
  memset(secret, 0x5a, PUB_KEY_SIZE);
}

uint32_t RNG::nextInt(uint32_t lower, uint32_t upper) {
  uint32_t value;
  random(reinterpret_cast<uint8_t *>(&value), sizeof(value));
  return value % (upper - lower) + lower;
}

void Utils::sha256(uint8_t *digest, size_t length, const uint8_t *first, int firstLength,
                   const uint8_t *second, int secondLength) {
  SHA256 hash;
  hash.update(first, firstLength);
  hash.update(second, secondLength);
  hash.finalize(digest, length);
}

static void cipher(bool encrypt, const uint8_t *key, uint8_t *dst, const uint8_t *src, int length) {
  EVP_CIPHER_CTX *context = EVP_CIPHER_CTX_new();
  int written = 0;
  int finalLength = 0;
  if (!context || EVP_CipherInit_ex(context, EVP_aes_128_ecb(), nullptr, key, nullptr, encrypt) != 1 ||
      EVP_CIPHER_CTX_set_padding(context, 0) != 1 ||
      EVP_CipherUpdate(context, dst, &written, src, length) != 1 ||
      EVP_CipherFinal_ex(context, dst + written, &finalLength) != 1 || written + finalLength != length) {
    std::abort();
  }
  EVP_CIPHER_CTX_free(context);
}

static void tag(uint8_t *tag, const uint8_t *key, const uint8_t *data, int length) {
  uint8_t digest[EVP_MAX_MD_SIZE];
  unsigned size = 0;
  if (!HMAC(EVP_sha256(), key, PUB_KEY_SIZE, data, length, digest, &size) || size < CIPHER_MAC_SIZE) {
    std::abort();
  }
  memcpy(tag, digest, CIPHER_MAC_SIZE);
}

int Utils::encryptThenMAC(const uint8_t *key, uint8_t *dst, const uint8_t *src, int length) {
  uint8_t padded[MAX_PACKET_PAYLOAD]{};
  const int size = (length + 15) / 16 * 16;
  require(length > 0 && size <= MAX_PACKET_PAYLOAD, "wire input fits");
  memcpy(padded, src, length);
  cipher(true, key, dst + CIPHER_MAC_SIZE, padded, size);
  tag(dst, key, dst + CIPHER_MAC_SIZE, size);
  return CIPHER_MAC_SIZE + size;
}

int Utils::MACThenDecrypt(const uint8_t *key, uint8_t *dst, const uint8_t *src, int length) {
  const int size = length - CIPHER_MAC_SIZE;
  if (size <= 0 || size % 16) return 0;
  uint8_t expected[CIPHER_MAC_SIZE];
  tag(expected, key, src + CIPHER_MAC_SIZE, size);
  if (memcmp(src, expected, sizeof(expected)) != 0) return 0;
  cipher(false, key, dst, src + CIPHER_MAC_SIZE, size);
  return size;
}
} // namespace mesh

struct Time : mesh::MillisecondClock, mesh::RTCClock {
  Time() { ::tick = 0; }
  unsigned long getMillis() override { return static_cast<uint32_t>(::tick); }
  uint32_t getCurrentTime() override { return 1000 + ::tick / 1000; }
  void setCurrentTime(uint32_t) override {}
};

struct Rng : mesh::RNG {
  uint8_t next = 0;
  void random(uint8_t *data, size_t size) override {
    for (size_t i = 0; i < size; ++i)
      data[i] = next++;
  }
};

static Packet decode(const Frame &frame) {
  Packet packet;
  require(packet.readFromRadio(frame.data(), frame.size()), "decode production frame");
  return packet;
}

struct Radio : mesh::Radio {
  using mesh::Radio::setTxAllowed;
  Radio *peer = nullptr;
  std::deque<Frame> incoming;
  std::vector<Frame> sent;
  std::vector<uint64_t> startTimes;
  std::vector<Frame> lost;
  Frame transmitting;
  Radio *downstream = nullptr;
  unsigned losses = 0, dropPosts = 0;
  uint32_t airtime = 10;
  uint64_t started = 0;
  bool deliver = true;

  int recvRaw(uint8_t *data, int length) override {
    if (incoming.empty()) return 0;
    const auto &frame = incoming.front();
    require(frame.size() <= static_cast<size_t>(length), "receive buffer fits");
    const int size = frame.size();
    memcpy(data, frame.data(), size);
    incoming.pop_front();
    return size;
  }
  uint32_t getEstAirtimeFor(int) override { return airtime; }
  float packetScore(float, int) override { return 1; }
  bool startSendRaw(const uint8_t *data, int length) override {
    require(transmitting.empty(), "one transmission per radio");
    transmitting.assign(data, data + length);
    started = tick;
    startTimes.push_back(tick);
    return true;
  }
  bool isSendComplete() override { return tick - started >= airtime; }
  void onSendFinished() override {
    const auto packet = decode(transmitting);
    sent.push_back(transmitting);
    if ((packet.getPayloadType() == PAYLOAD_TYPE_ACK || packet.getPayloadType() == PAYLOAD_TYPE_PATH) &&
        lost.size() < losses) {
      lost.push_back(transmitting);
    } else if (deliver) {
      const auto type = packet.getPayloadType();
      if (type == PAYLOAD_TYPE_TXT_MSG && dropPosts)
        --dropPosts;
      else
        (downstream && (type == PAYLOAD_TYPE_TXT_MSG || type == PAYLOAD_TYPE_RESPONSE) ? downstream : peer)
            ->incoming.push_back(transmitting);
    }
    transmitting.clear();
  }
  bool isInRecvMode() const override { return true; }
};

#ifdef STOCK_PEER
#include "stock_tables.inc"
#include "stock_utf8.inc"
using PeerTables = StockMeshTables;
#else
using PeerTables = SimpleMeshTables;
#endif

struct Node : mesh::Mesh {
  float dutyFactor = 1;
  Node(Radio &radio, Time &clock, Rng &rng, StaticPoolPacketManager &pool, mesh::MeshTables &tables)
      : Mesh(radio, clock, rng, clock, pool, tables) {}
  float getAirtimeBudgetFactor() const override { return dutyFactor; }
};

struct MyMesh : Node {
  using Node::Node;
  ClientACL acl;
  static bool saveFilter(ClientInfo *);
  PostInfo posts[MAX_UNSYNCED_POSTS]{};
  uint8_t reply_data[MAX_PACKET_PAYLOAD]{};
  int matching_peer_indexes[MAX_CLIENTS]{};
  int next_post_idx = 0;
  int next_client_idx = 0;
  struct Scope {
    bool named = false;
    bool isNull() const { return !named; }
  } default_scope;
  static constexpr unsigned REGION_DENY_FLOOD = 1;
  struct Region {
    unsigned flags = 0;
  };
  struct Regions {
    Region wildcard, named;
    Region *selected = nullptr;
    Region *getDefaultRegion() { return selected; }
    Region &getWildcard() { return wildcard; }
  } region_map;
  unsigned long next_push = 0;
  unsigned long dirty_contacts_expiry = 0;
  unsigned _num_posted = 0;
  unsigned _num_post_pushes = 0;
  ReplyEchoGuard _reply_echo;
  struct {
    unsigned path_hash_mode = 0;
    unsigned flood_max = 64, flood_max_unscoped = 64;
    const char *password = "owner";
    const char *guest_password = "guest";
    bool allow_read_only = false;
  } _prefs;

  void sendFloodReply(Packet *packet, unsigned long delay, uint8_t width) { sendFlood(packet, delay, width); }
  void sendFloodScoped(Scope scope, Packet *packet, uint32_t delay, uint8_t width) {
    uint16_t codes[2] = { 13, 0 };
    if (scope.named) sendFlood(packet, codes, delay, width);
    else sendFlood(packet, delay, width);
  }
  int handleRequest(const Packet &, ClientInfo *, uint32_t, uint8_t *, size_t) { std::abort(); }
  void handleCommand(uint32_t, char *, char *) { std::abort(); }
  void reconcileSync(ClientInfo *, uint32_t);
  void storePost(const mesh::Identity &, const char *);
  void pushPostToClient(ClientInfo *, PostInfo &);
  void cancelPush(ClientInfo &);
  static void cancelClientPush(ClientInfo &, void *);
  void logTx(Packet *, int) override;
  void logTxFail(Packet *, int) override;
  void onTxRejected(Packet *, int, uint32_t) override;
  void resumePush(ClientInfo &);
  static bool matchesPushAck(const ClientInfo &, uint32_t, bool);
  uint8_t getUnsyncedCount(ClientInfo *);
  bool processAck(ClientInfo &, uint32_t);
  void onAnonDataRecv(Packet *, const uint8_t *, const mesh::Identity &, uint8_t *, size_t) override;
  int searchPeersByHash(const uint8_t *) override;
  void getPeerSharedSecret(uint8_t *, int) override;
  void onPeerDataRecv(Packet *, uint8_t, int, const uint8_t *, uint8_t *, size_t) override;
  bool onPeerPathRecv(Packet *, int, const uint8_t *, uint8_t *, uint8_t, uint8_t, uint8_t *,
                      uint8_t) override;
  void onAckRecv(Packet *, uint32_t) override;

  void loop() {
    Mesh::loop();
#include "push_loop.inc"
  }
};

static constexpr int ADV_TYPE_ROOM = 3;
[[maybe_unused]] static constexpr int ADV_TYPE_REPEATER = 2;
static constexpr int MSG_SEND_FAILED = 0;
static constexpr int MSG_SEND_SENT_FLOOD = 1;
static constexpr int MSG_SEND_SENT_DIRECT = 2;

struct ContactInfo {
  int type = ADV_TYPE_ROOM;
  mesh::Identity id;
  uint8_t out_path_len = 0;
  uint8_t out_path[MAX_PATH_SIZE]{};
  uint32_t sync_since = 0;
  uint32_t lastmod = 0;
  bool isEmptySlot() const { return false; }
  uint8_t secret[PUB_KEY_SIZE]{};
  const uint8_t *getSharedSecret(const mesh::LocalIdentity &) const { return secret; }
};

struct Post {
  uint32_t timestamp;
  uint64_t acceptedAt;
  Frame author;
  std::string text;
};

struct BaseChatMesh : Node {
  using Node::Node;
#ifdef STOCK_PEER
  mesh::DispatcherAction onRecvPacket(Packet *pkt) override {
    using mesh::Utils;
    mesh::DispatcherAction action = ACTION_RELEASE;
    auto *_tables = getTables();
    switch (pkt->getPayloadType()) {
#include "stock_receive.inc"
    default:
      std::abort();
    }
    return action;
  }

  Packet *createPathReturn(const uint8_t *, const uint8_t *, const uint8_t *, uint8_t, uint8_t,
                           const uint8_t *, size_t);
  Packet *createPathReturn(const mesh::Identity &, const uint8_t *, const uint8_t *, uint8_t, uint8_t,
                           const uint8_t *, size_t);
  Packet *createAck(const uint8_t *, uint8_t);
  Packet *createDatagram(uint8_t, const mesh::Identity &, const uint8_t *, const uint8_t *, size_t);
  Packet *createAnonDatagram(uint8_t, const mesh::LocalIdentity &, const mesh::Identity &, const uint8_t *,
                             const uint8_t *, size_t);
#endif
  ContactInfo contact;
#ifndef STOCK_PEER
  ContactInfo *contacts = &contact;
  int num_contacts = 1;
  int matching_peer_indexes[1]{};
  static constexpr int ADV_TYPE_NONE = 0;
  static constexpr int OFFLINE_QUEUE_SIZE = 16;
  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
    bool staleRoom;
    bool isChannelMsg() const;
    bool isSignedPost() const;
  };
  struct Serial {
    bool isConnected() const { return true; }
    int connectionGeneration() const { return 1; }
    int writeFrame(const uint8_t *, int length) { return length; }
  } serial;
  Serial *_serial = &serial;
  struct Listener {
    void onMessageRecv(Packet *, const ContactInfo &, int, uint32_t, const char *) {}
    void onQueueSizeChanged(int) {}
  };
  Listener *_listener = nullptr;
  int _serialGeneration = 1;
  Frame offline_queue[OFFLINE_QUEUE_SIZE]{};
  int offline_queue_len = 0;
  uint8_t app_target_ver = 3;
  uint8_t out_frame[MAX_FRAME_SIZE + 1]{};
  bool room_retry_armed = false;
  mesh::Identity room_retry_peer;
  bool deferRoomCursor() const { return true; }
  bool retryDuplicatePeerText() const override;
  bool claimSignedPostRetry(const ContactInfo &, Packet *, uint32_t, const uint8_t *, const char *);
  bool queueMessage(const ContactInfo &, uint8_t, Packet *, uint32_t, const uint8_t *, int,
                    const char *, bool retained = false);
  bool addToOfflineQueue(const uint8_t *, int);
  void finishInboxReply();
  ContactInfo *uniqueInboxRoom(const uint8_t *, bool includeTransient = false);
  void commitRoomHandoff(const uint8_t *, uint32_t);
  void armRoomRetry(const ContactInfo &);
  void ackSignedPost(const ContactInfo &, Packet *, const uint8_t *, uint8_t *);
  void onPeerTextRetry(Packet *, int, const uint8_t *, uint8_t *, size_t) override;
#endif
  unsigned loginReplies = 0;
  struct Receipt {
    uint32_t post, token;
  };
  std::vector<Receipt> receipts;
  std::vector<uint32_t> handoffs;

  /// Explicitly take a signed post at the simulated host boundary.
  void handoff() {
#ifdef STOCK_PEER
    require(!accepted.empty(), "legacy signed post accepted");
    handoffs.push_back(accepted.front().timestamp);
#else
    require(offline_queue_len, "current host sees pending signed post");
    const auto &message = offline_queue[0];
    require(message.isSignedPost() && message.buf[0] == RESP_CODE_CONTACT_MSG_RECV_V3,
            "signed V3 post queued");
    uint32_t timestamp;
    memcpy(&timestamp, &message.buf[12], 4);
    handoffs.push_back(timestamp);
    finishInboxReply();
#endif
  }

  std::vector<Post> accepted;
  std::vector<uint32_t> submissionAcks;

  int searchPeersByHash(const uint8_t *hash) override { return contact.id.isHashMatch(hash); }
  void getPeerSharedSecret(uint8_t *dest, int) override { memcpy(dest, contact.secret, PUB_KEY_SIZE); }
  void sendFloodScoped(const ContactInfo &, Packet *packet, uint32_t delay = 0) { sendFlood(packet, delay); }
  uint32_t calcFloodTimeoutMillisFor(uint32_t) { return 12000; }
  uint32_t calcDirectTimeoutMillisFor(uint32_t, uint8_t) { return 6000; }
  int sendLogin(const ContactInfo &, const char *, uint32_t &);
  Packet *composeMsgPacket(const ContactInfo &, uint32_t, uint8_t, const char *, uint32_t &);
  void sendAckTo(const ContactInfo &, const uint8_t *, uint8_t = 4);
  void onContactHeard(const ContactInfo &, bool) {}
  bool onSignedMessageRecv(const ContactInfo &, Packet *packet, uint32_t timestamp, const uint8_t *author,
                           const char *text) {
#ifndef STOCK_PEER
    const int before = offline_queue_len;
    if (!queueMessage(contact, TXT_TYPE_SIGNED_PLAIN, packet, timestamp, author, 4, text)) return false;
    if (offline_queue_len == before) return true;
#endif
    accepted.push_back({ timestamp, tick, ::Frame(author, author + 4), text });
    return true;
  }
  void onAckRecv(Packet *, uint32_t tag) override { submissionAcks.push_back(tag); }

  void onPeerDataRecv(Packet *packet, uint8_t type, int, const uint8_t *secret, uint8_t *data,
                      size_t len) override {
    if (type == PAYLOAD_TYPE_RESPONSE) {
      require(len >= 13 && data[4] == RESP_SERVER_LOGIN_OK && data[5] == 0,
              "manual login disables keepalive");
      ++loginReplies;
#ifndef STOCK_PEER
      armRoomRetry(contact);
#endif
      return;
    }
    auto &from = contact;
    require(type == PAYLOAD_TYPE_TXT_MSG && len > 9, "receive signed post");
    uint32_t sender_timestamp;
    memcpy(&sender_timestamp, data, sizeof(sender_timestamp));
    const uint8_t flags = data[4] >> 2;
    require(flags == TXT_TYPE_SIGNED_PLAIN, "receive signed room post");
    // Derive the expected token from the peer's decoded bytes before handling the post.
    uint32_t token;
    const auto end = std::find(data + 9, data + len, 0);
    mesh::Utils::sha256(reinterpret_cast<uint8_t *>(&token), sizeof(token), data, end - data,
                        self_id.pub_key, PUB_KEY_SIZE);
    receipts.push_back({ sender_timestamp, token });
#include "signed_post.inc"
  }

  bool onPeerPathRecv(Packet *packet, int index, const uint8_t *secret, uint8_t *path, uint8_t len,
                      uint8_t extraType, uint8_t *extra, uint8_t extraLen) override {
    contact.out_path_len = Packet::copyPath(contact.out_path, path, len);
    if (extraType == PAYLOAD_TYPE_RESPONSE) {
      onPeerDataRecv(packet, extraType, index, secret, extra, extraLen);
      return true;
    }
    return false;
  }
};

#include "roles.inc"
#ifdef STOCK_PEER
using mesh::Identity;
using mesh::LocalIdentity;
using mesh::Utils;
#include "stock_send.inc"
#endif

struct Fixture {
  Time clock;
  Rng serverRng, clientRng;
  Radio sr, cr;
  StaticPoolPacketManager sp{ 32 }, cp{ 32 };
  SimpleMeshTables st;
  PeerTables ct;
  struct Room : MyMesh {
    using MyMesh::MyMesh;
    uint64_t acked102 = 0;

    /// Only a direct ACK applied by the room counts. A login may also move the cursor.
    void onAckRecv(Packet *packet, uint32_t token) override {
      const auto &cursor = acl.getClientByIdx(0)->extra.room.sync_since;
      const auto before = cursor;
      MyMesh::onAckRecv(packet, token);
      if (!acked102 && before != 102 && cursor == 102) acked102 = tick;
    }
  } room{ sr, clock, serverRng, sp, st };
  BaseChatMesh client{ cr, clock, clientRng, cp, ct };
  ClientInfo *listener;
  std::vector<uint32_t> lost;
  const std::string fullText = std::string(147, 'x') + "éλ";

  Radio rr;
  Rng relayRng;
  StaticPoolPacketManager rp{ 32 };
  SimpleMeshTables rt;
  struct Relay : Node {
    using Node::Node;
    bool allowPacketForward(const Packet *) override { return true; }
  } relay{ rr, clock, relayRng, rp, rt };

  Fixture(bool relayed = false) {
    sr.peer = &cr;
    cr.peer = &sr;
    room.self_id.pub_key[0] = 0x11;
    room.self_id.pub_key[1] = 0xaa;
    client.self_id.pub_key[0] = 0x22;
    client.contact.id = room.self_id;
    room.self_id.calcSharedSecret(client.contact.secret, client.self_id);
    listener = room.acl.putClient(client.self_id, PERM_ACL_READ_WRITE);
    listener->last_activity = 1;
    listener->out_path_len = 0;
    memcpy(listener->shared_secret, client.contact.secret, PUB_KEY_SIZE);
    sr.setTxAllowed(true);
    cr.setTxAllowed(true);
    room.begin();
    room.acl.setRemovalHandler(MyMesh::cancelClientPush, &room);
    client.begin();
    if (relayed) {
      relay.self_id.pub_key[0] = 0x33;
      listener->out_path_len = client.contact.out_path_len = 1;
      listener->out_path[0] = client.contact.out_path[0] = 0x33;
      sr.peer = cr.peer = &rr;
      rr.peer = &sr;
      rr.downstream = &cr;
      rr.setTxAllowed(true);
      relay.begin();
    }
  }

  void post(uint32_t timestamp, const std::string &text) {
    auto &post = room.posts[room.next_post_idx++];
    post.post_timestamp = timestamp;
    post.author = room.self_id;
    StrHelper::strncpy(post.text, text.c_str(), sizeof(post.text));
  }

  uint32_t login(const char *password = "guest") {
    uint32_t timeout;
    require(client.sendLogin(client.contact, password, timeout) != MSG_SEND_FAILED, "queue manual login");
#ifndef STOCK_PEER
    client.room_retry_armed = false;
    client.room_retry_peer = client.contact.id;
#endif
    return timeout;
  }

  /// Read the token from a direct ACK or a zero-hop authenticated path return.
  uint32_t ackToken(const Packet &packet) const {
    uint32_t token;
    if (packet.getPayloadType() == PAYLOAD_TYPE_PATH) {
      uint8_t plain[MAX_PACKET_PAYLOAD]{};
      const int size = mesh::Utils::MACThenDecrypt(listener->shared_secret, plain, packet.payload + 2,
                                                   packet.payload_len - 2);
      require(size == 16 && plain[0] == 0 && plain[1] == PAYLOAD_TYPE_ACK,
              "authenticated four-byte path ACK");
      require(std::all_of(plain + 6, plain + size, [](uint8_t byte) { return byte == 0; }),
              "path ACK zero padding");
      memcpy(&token, plain + 2, sizeof(token));
    } else {
      require(packet.getPayloadType() == PAYLOAD_TYPE_ACK && packet.payload_len == sizeof(token),
              "four-byte signed direct ACK");
      memcpy(&token, packet.payload, sizeof(token));
    }
    return token;
  }

  void step(uint64_t elapsed = 1) {
    tick += elapsed;
    room.loop();
    client.loop();
    if (rr.downstream) relay.loop();
    const auto &dropped = rr.losses ? rr.lost : cr.lost;
    if (dropped.size() != lost.size()) {
      const auto packet = decode(dropped.back());
      const uint32_t token = ackToken(packet);
      require(client.receipts.size() == lost.size() + 1, "one peer receipt for each dropped ACK");
      const auto &receipt = client.receipts.back();
      require(receipt.token == token, "dropped token matches peer payload");
      require(room.matchesPushAck(*listener, token, packet.getPayloadType() == PAYLOAD_TYPE_PATH) &&
                  listener->extra.room.push_post_timestamp == receipt.post,
              "peer and completed room push agree on dropped ACK");
      lost.push_back(receipt.post);
    }
  }

  void until(uint64_t time) {
    while (tick < time)
      step(std::min<uint64_t>(10, time - tick));
  }

  template <class Predicate> void waitFor(Predicate predicate, uint64_t limit = 500000) {
    const uint64_t end = tick + limit;
    while (!predicate() && tick < end)
      step(1);
    require(predicate(), "simulated event reached before timeout");
  }

  void expectFullText(const Post &post) {
    require(fullText.size() == 151 && post.text == fullText, "all 151 UTF-8 bytes reach the client");
    require(std::equal(post.author.begin(), post.author.end(), room.self_id.pub_key), "author preserved");
  }
};

enum class Renewal { Zero, Handoff, Natural };
enum class Route { Direct, Relay, DropAfterRelay };

/// Both observations must precede eviction. Zero means no eviction was observed.
static constexpr bool deliveredBefore(uint64_t accepted, uint64_t acked, uint64_t eviction) {
  return accepted && acked >= accepted && (!eviction || (accepted < eviction && acked < eviction));
}

static_assert(deliveredBefore(8, 9, 10) && deliveredBefore(8, 9, 0));
static_assert(!deliveredBefore(8, 10, 10) && !deliveredBefore(10, 11, 10));
static_assert(!deliveredBefore(0, 9, 0) && !deliveredBefore(8, 0, 0));

static bool delivery(const std::vector<uint32_t> &expected, Renewal renewal, bool churn = false,
                     Route route = Route::Direct, unsigned posts = 0) {
  const bool relayed = route != Route::Direct;
  Fixture f(relayed);
  auto &downlink = relayed ? f.rr : f.sr;
  auto &uplink = route == Route::DropAfterRelay ? f.rr : f.cr;
  downlink.dropPosts = posts;
  f.post(101, "first");
  f.post(102, f.fullText);
  uplink.losses = expected.size();
  uint64_t evicted101 = 0;
  uint64_t evicted102 = 0;
  unsigned logins = 0;
  bool checkedStale = false;
  const auto &acked = f.room.acked102;
  for (tick = 10; tick <= 3000000; tick += 10) {
    // The first login resumes the paused batch. Renew again after the fourth loss.
    if (tick % 120000 == 0 || (tick == 124000 && renewal == Renewal::Zero && !acked)) {
      if (tick == 124000) {
        require(f.lost == expected && !downlink.dropPosts, "four losses before renewal");
        require(f.listener->extra.room.sync_since == 0, "silence cannot advance the room");
      }
      if (!logins && renewal == Renewal::Handoff) {
        require(f.lost == std::vector<uint32_t>(3, 101), "lose three ACKs for 101 before handoff");
        f.client.handoff();
        require(f.client.handoffs.back() == 101, "take 101 before renewing");
      }
#ifdef STOCK_PEER
      // Only the forced-zero case overrides stock's RF receipt cursor.
      if (renewal == Renewal::Zero && !acked) f.client.contact.sync_since = 0;
#endif
      if (!acked) {
        require(f.client.contact.sync_since == (renewal == Renewal::Zero ? 0 : 101),
                "renew with the requested cursor");
      }
      f.login();
      ++logins;
    }
    if (churn && tick % 60000 == 45000 && f.room._num_posted < MAX_UNSYNCED_POSTS) {
      const auto replaced = f.room.posts[f.room.next_post_idx].post_timestamp;
      f.room.storePost(f.room.self_id, "intervening post");
      if (replaced == 101) evicted101 = tick;
      if (replaced == 102) evicted102 = tick;
    }
    f.step(0);
    const auto &state = f.listener->extra.room;
    if (!checkedStale && !uplink.lost.empty() && state.push_post_timestamp == 102 && state.awaiting_ack) {
      auto old = decode(uplink.lost.front());
      f.room.onAckRecv(&old, f.ackToken(old));
      require(state.sync_since != 102 && state.awaiting_ack, "stale ACK for 101 cannot confirm 102");
      checkedStale = true;
    }
    if (!churn && acked) break;
    if (evicted102 && tick >= evicted102 + 25000) break;
  }
  const auto seen = std::find_if(f.client.accepted.begin(), f.client.accepted.end(),
                                 [](const Post &post) { return post.timestamp == 102; });
  const uint64_t acceptedAt = seen == f.client.accepted.end() ? 0 : seen->acceptedAt;
  if (acceptedAt) f.expectFullText(*seen);
  require(f.lost == expected && !downlink.dropPosts, "requested losses");
  if (acked && !expected.empty()) require(checkedStale, "checked stale ACK during 102");
  const bool ordered = acceptedAt && f.client.accepted.front().timestamp == 101;
  require(f.client.loginReplies == logins || f.client.loginReplies + 1 == logins, "manual logins succeed");
  if (churn) require(evicted101 && evicted101 < evicted102, "observe both evictions in order");
#ifdef STOCK_PEER
  const char *mode = "stock-forced-zero";
#else
  const char *mode = "fork-zero";
  if (ordered) {
    if (f.client.handoffs.empty()) f.client.handoff();
    f.client.handoff();
    require(f.client.handoffs == std::vector<uint32_t>({ 101, 102 }), "ordered host handoff");
  }
#endif
  if (expected.empty()) mode = posts ? "post-loss" : "no-loss";
  if (renewal == Renewal::Handoff) mode = "handoff-101";
  if (renewal == Renewal::Natural) mode = "stock-natural";
  const bool onTime = deliveredBefore(acceptedAt, acked, evicted102);
  const bool retained = ordered && onTime && deliveredBefore(acceptedAt, acked, evicted101);
  const char *outcome = retained ? "retained" : "after-101-eviction";
  if (!onTime) outcome = acceptedAt && acked ? "missed-102-deadline" : "missing";
  const char *path = route == Route::DropAfterRelay ? "relay-room" : relayed ? "peer-relay" : "direct";
  std::cout << (retained ? "PASS" : "FAIL") << " delivery mode=" << mode << " path=" << path
            << " lost_posts=" << posts << " churn=" << churn
            << " outcome=" << outcome << " lost_ack_ids=";
  for (auto id : f.lost) std::cout << id << ',';
  std::cout << " handoffs=";
  for (auto id : f.client.handoffs) std::cout << id << ',';
  std::cout << " accepted_102_ms=" << acceptedAt << " acked_102_ms=" << acked
            << " evicted_101_ms=" << evicted101 << " evicted_102_ms=" << evicted102
            << " client_cursor=" << f.client.contact.sync_since
            << " room_cursor=" << f.listener->extra.room.sync_since
            << " client_direct_duplicates=" << f.ct.getNumDirectDups()
            << " completed_logins=" << f.client.loginReplies << '\n';
  return retained;
}

/// A lost return path cannot override a disabled flood or a denied region.
static void restrictedRetries() {
  for (bool named : { false, true }) {
    for (bool denyRegion : { false, true }) {
      Fixture f(true);
      auto &room = f.room;
      auto &map = room.region_map;
      if (named) {
        room.default_scope.named = true;
        map.selected = &map.named;
      }
      if (denyRegion) (named ? map.named : map.wildcard).flags = MyMesh::REGION_DENY_FLOOD;
      else if (named) room._prefs.flood_max = 0;
      else room._prefs.flood_max_unscoped = 0;
      f.post(101, "first");
      f.rr.losses = 4;
      f.until(120000);
#ifdef STOCK_PEER
      f.client.contact.sync_since = 0;
#endif
      f.login();
      f.until(160000);
      require(f.lost == std::vector<uint32_t>(4, 101) && !f.listener->extra.room.sync_since,
              "unconfirmed post stays pending");
      require(room._num_post_pushes == 6, "two batches of three attempts");
      for (const auto &frame : f.sr.sent) require(!decode(frame).isRouteFlood(), "no forbidden floods");
    }
  }
  std::cout << "PASS scoped and unscoped retry restrictions\n";
}

static void readOnlyPolicy() {
  Fixture f;
  auto *_prefs = &f.room._prefs;
  for (bool enable : { true, false }) {
    const char *config = enable ? "allow.read.only on" : "allow.read.only off";
    for (bool success : { false, true }) {
      char reply[64]{};
      auto savePrefs = [&](char *, const char *) {
        require(_prefs->allow_read_only == enable, "save requested read-only policy");
        return success;
      };
#include "read_only.inc"
      require(_prefs->allow_read_only == (success ? enable : !enable), "apply only saved read-only policy");
    }
  }
}

static void temporarySessions() {
  for (bool reader : { false, true }) {
    Fixture f;
    auto &room = f.room;
    auto &client = f.client;
    const auto *key = client.self_id.pub_key;
    require(room.acl.applyPermissions(room.self_id, key, PUB_KEY_SIZE, 0), "start without a grant");
    room._prefs.allow_read_only = reader;
    f.login(reader ? "" : "guest");
    f.waitFor([&] { return client.loginReplies == 1; });
    room._prefs.allow_read_only = false;
    room._prefs.guest_password = "changed";
    f.login("");
    f.waitFor([&] { return client.loginReplies == 2; });
    auto *session = room.acl.getClient(key, PUB_KEY_SIZE);
    require(session && session->permissions == (reader ? PERM_ACL_GUEST : PERM_ACL_READ_WRITE), "keep session role");
    require(room.acl.applyPermissions(room.self_id, key, PUB_KEY_SIZE, 0), "remove session");
    const auto timeout = f.login("");
    f.until(tick + timeout);
    require(client.loginReplies == 2 && !room.acl.getNumClients(), "removed session stays closed");
  }
}

static void roomGrants() {
  Fixture f;
  fs::FS storage;
  auto &room = f.room;
  auto &client = f.client;
  f.login("owner");
  f.waitFor([&] { return client.loginReplies == 1; });
  require(f.listener->isAdmin() && room.acl.save(&storage, MyMesh::saveFilter), "save admin");
  room.dirty_contacts_expiry = 0;
  room._prefs.allow_read_only = true;
  const auto timestamp = f.listener->last_timestamp;
  for (const char *password : { "old", "guest" }) {
    const auto timeout = f.login(password);
    f.until(tick + timeout);
    require(client.loginReplies == 1 && f.listener->isAdmin() && !room.dirty_contacts_expiry &&
            f.listener->last_timestamp == timestamp, "reject demotion without changing the grant");
  }
  require(room.acl.save(&storage, MyMesh::saveFilter), "save after rejected login");
  room.acl.load(&storage, room.self_id);
  auto *saved = room.acl.getClient(client.self_id.pub_key, PUB_KEY_SIZE);
  require(saved && saved->isAdmin(), "admin survives reload");
  require(room.acl.applyPermissions(room.self_id, client.self_id.pub_key, PUB_KEY_SIZE, PERM_ACL_READ_WRITE) &&
          !saved->isAdmin(), "explicit demotion still works");
}

static void terminalPosts() {
  for (bool flood : { false, true }) {
    Fixture f;
    Time terminal;
    f.listener->out_path_len = flood ? OUT_PATH_UNKNOWN : 0;
    const auto second = terminal.getCurrentTime();
    for (const char *text : { "first", "second" }) {
      require(terminal.getCurrentTime() == second, "both posts in one second");
      uint32_t expected;
      const auto timestamp = terminal_chat::newMessageTime(terminal, true);
      auto *post = f.client.composeMsgPacket(f.client.contact, timestamp, 0, text, expected);
      require(post, "compose terminal post");
      if (flood) terminal_chat::sendOriginFlood(f.client, post, 0);
      else f.client.sendDirect(post, f.client.contact.out_path, 0);
      f.waitFor([&] { return !f.client.submissionAcks.empty(); });
      require(f.client.submissionAcks.back() == expected, "match terminal ACK");
      f.client.submissionAcks.clear();
    }
    require(f.room._num_posted == 2 && !strcmp(f.room.posts[1].text, "second"), "store both posts");
    require(terminal_chat::newMessageTime(terminal, false) == second, "ordinary peer keeps RTC time");
  }
}

static void duplicates() {
  for (bool flood : { false, true }) {
    Fixture f;
    f.listener->out_path_len = flood ? OUT_PATH_UNKNOWN : 0;
    f.post(101, f.fullText);
    f.waitFor([&] { return f.listener->extra.room.sync_since == 101; });
    require(f.client.accepted.size() == 1 && f.sr.sent.size() == 1 && f.cr.sent.size() == 1,
            "one client acceptance and one ACK");
    f.expectFullText(f.client.accepted[0]);
    const auto packet = decode(f.cr.sent[0]);
    require(packet.getPayloadType() == (flood ? PAYLOAD_TYPE_PATH : PAYLOAD_TYPE_ACK),
            "stock ACK payload type");
    require(f.ackToken(packet) == f.client.receipts.at(0).token, "ACK matches signed post");

    f.cr.incoming.push_back(f.sr.sent[0]);
    f.sr.incoming.push_back(f.cr.sent[0]);
    f.until(tick + 500);
    const unsigned clientDups = flood ? f.ct.getNumFloodDups() : f.ct.getNumDirectDups();
    const unsigned roomDups = flood ? f.st.getNumFloodDups() : f.st.getNumDirectDups();
    require(clientDups == 1 && roomDups == 1, "duplicate tables reject replayed push and ACK");
    require(f.client.accepted.size() == 1 && f.cr.sent.size() == 1 &&
                f.listener->extra.room.sync_since == 101 && !f.listener->extra.room.awaiting_ack,
            "duplicates cause no extra room delivery or cursor transition");
    std::cout << "PASS duplicate push and ACK via " << (flood ? "flood and path return" : "direct") << '\n';
  }

  Fixture f;
  uint32_t expected;
  auto *post = f.client.composeMsgPacket(f.client.contact, 110, 0, f.fullText.c_str(), expected);
  require(post, "compose companion post");
  f.client.sendZeroHop(post);
  f.waitFor([&] { return f.client.submissionAcks.size() == 1; });
  require(f.client.submissionAcks[0] == expected && f.room._num_posted == 1 &&
              f.fullText == f.room.posts[0].text,
          "room accepts complete client post and returns expected ACK");
  f.sr.incoming.push_back(f.cr.sent[0]);
  f.cr.incoming.push_back(f.sr.sent[0]);
  f.until(tick + 1000);
  require(f.st.getNumDirectDups() == 1 && f.ct.getNumDirectDups() == 1 && f.room._num_posted == 1 &&
              f.client.submissionAcks.size() == 1,
          "upload and return ACK duplicates suppressed");

  post = f.client.composeMsgPacket(f.client.contact, 110, 1, f.fullText.c_str(), expected);
  require(post, "compose client retry");
  f.client.sendZeroHop(post);
  f.waitFor([&] { return f.client.submissionAcks.size() == 2; });
  require(f.client.submissionAcks[1] == expected && f.room._num_posted == 1,
          "genuine upload retry receives its ACK and stores the post once");
  std::cout << "PASS client upload, retry and duplicate ACK with 151 UTF-8 bytes\n";
}

/// An idle timer remains idle in the second half of the millisecond cycle.
static void resumeAfterSilence() {
  Fixture f;
  f.step(1);
  tick = 0x90000000ULL;
  f.post(101, "retained");
  f.room.next_push = 0;
  f.waitFor([&] { return f.room._num_post_pushes == 1; }, 2000);
}

/// An oversized post holds its place without consuming retries or delaying other clients.
static void duty() {
  {
    Fixture f;
    f.room.dutyFactor = 999;
    f.room.begin();
    f.sr.airtime = 6000;
    f.post(101, f.fullText);
    f.post(102, "short");
    auto& state = f.listener->extra.room;
    f.waitFor([&] { return state.blocked_airtime == 6000; });
    const auto draws = f.serverRng.next;
    f.until(tick + 12000);
    require(f.serverRng.next == draws && !state.push_failures && f.sr.sent.empty(),
            "oversized post waits without rebuilding or skipping");
    f.room.dutyFactor = 1;
    f.waitFor([&] { return f.room._num_post_pushes == 1; }, 20000);
    require(state.push_post_timestamp == 101, "a budget increase resumes the oldest post");
  }
  resumeAfterSilence();
  for (bool constrained : { false, true }) {
    for (bool flood : { false, true }) {
      Fixture f;
      auto &state = f.listener->extra.room;
      f.listener->out_path_len = flood ? OUT_PATH_UNKNOWN : 0;
      f.room.dutyFactor = constrained ? 999 : 1;
      f.room.begin();
      f.sr.airtime = 500;
      f.cr.losses = 3;
      // Consume the startup airtime credit before making a post available.
      const unsigned warmup = constrained ? 7 : 0;
      for (unsigned i = 0; i < warmup; ++i) {
        f.room.sendZeroHop(f.room.createAck(200 + i));
        f.waitFor([&] { return f.sr.sent.size() == i + 1; });
      }
      f.room.storePost(f.room.self_id, f.fullText.c_str());
      const auto ready = f.room.posts[0].readyAt;
      f.until(ready - 1);
      require(f.sp.getOutboundTotal() == 0 && f.room._num_post_pushes == 0, "six-second post delay");
      f.waitFor([&] { return state.pending_push != nullptr; });
      const auto queued = tick;
      require(!f.room.processAck(*f.listener, state.pending_ack),
              "matching token while queued is ineligible");
      if (constrained) {
        f.until(tick + 19000);
        require(state.pending_push && !state.awaiting_ack && state.push_failures == 0 &&
                    f.sr.sent.size() == warmup,
                "duty queue delay consumes no ACK misses");
      }

      for (unsigned i = 0; i < 3; ++i) {
        f.waitFor([&] { return f.sr.startTimes.size() == warmup + i + 1; });
        require(!f.room.processAck(*f.listener, state.pending_ack), "matching token on air is ineligible");
        f.waitFor([&] { return state.awaiting_ack; });
        require(state.push_failures == i && state.ack_timeout == tick + (flood ? 12000 : 6000),
                "TX completion starts the selected route's ACK window");
        f.until(state.ack_timeout);
        require(state.awaiting_ack && state.push_failures == i, "window open at exact deadline");
        f.waitFor([&] { return state.push_failures == i + 1; });
      }
      const uint64_t pausedAt = tick;
      f.until(tick + 600000);
      require(f.room._num_post_pushes == 3 && f.client.receipts.size() == 3 &&
                  f.lost == std::vector<uint32_t>(3, f.room.posts[0].post_timestamp) &&
                  state.push_failures == 3 && !state.pending_push && !state.awaiting_ack &&
                  state.sync_since == 0,
              "three actual misses pause further delivery");
#ifdef STOCK_PEER
      f.client.contact.sync_since = 0;
#endif
      f.login();
      f.waitFor([&] { return f.room._num_post_pushes == 4; });
      require(state.push_failures == 0, "manual login resumes pushes after three misses");
      std::cout << "PASS " << (constrained ? "0.1%" : "50%") << ' ' << (flood ? "flood" : "direct")
                << " queue_ms=" << queued << " first_tx_ms=" << f.sr.startTimes[warmup]
                << " paused_ms=" << pausedAt << " resumed_ms=" << tick << '\n';
    }
  }
}

static void rewind() {
  Fixture f;
  auto &state = f.listener->extra.room;
  f.sr.deliver = false;
  for (uint32_t stamp = 90; stamp <= 92; ++stamp)
    f.post(stamp, f.fullText);
  state.sync_since = 91;
  f.room.next_push = 2000;
  f.client.contact.sync_since = 92;
  f.login();
  f.until(2500);
  require(state.sync_since == 91 && state.push_post_timestamp == 92,
          "stale claim cannot advance queued room");
  f.client.contact.sync_since = 92;
  f.login();
  f.until(5000);
  require(state.sync_since == 91 && state.awaiting_ack,
          "exact forward claim cannot stand in for ACK after TX");
  f.client.contact.sync_since = 90;
  f.login();
  f.until(7500);
  require(state.sync_since == 90 && state.push_post_timestamp == 91,
          "retained rewind resumes at the next post");
  f.client.contact.sync_since = 0;
  f.login();
  f.until(10000);
  require(state.sync_since == 0 && state.push_post_timestamp == 90,
          "password zero requests all retained posts");
  std::cout << "PASS stale reports, retained rewind and password zero replay\n";
}

int main(int argc, char **argv) {
  require(argc == 2, "select room fixture case");
  const std::string scenario = argv[1];
  if (scenario == "controls") {
    readOnlyPolicy();
    temporarySessions();
    roomGrants();
    terminalPosts();
    restrictedRetries();
    bool good = delivery({}, Renewal::Zero);
    good &= delivery({ 101, 101, 101 }, Renewal::Handoff);
    good &= delivery({ 101, 101, 101, 102 }, Renewal::Handoff);
#ifdef STOCK_PEER
    good &= delivery({ 101, 101, 101, 102 }, Renewal::Natural);
    good &= delivery({ 101, 101, 101, 102 }, Renewal::Natural, false, Route::Relay);
#endif
    return good ? 0 : 1;
  }
  if (scenario == "four-loss" || scenario == "four-loss-churn") {
    const bool churn = scenario == "four-loss-churn";
    bool good = true;
    for (auto route : { Route::Direct, Route::Relay, Route::DropAfterRelay }) {
      good &= delivery({ 101, 101, 101, 101 }, Renewal::Zero, churn, route);
      if (route != Route::DropAfterRelay) good &= delivery({}, Renewal::Zero, churn, route, 4);
    }
    return good ? 0 : 1;
  }
  if (scenario == "duplicates")
    duplicates();
  else if (scenario == "duty")
    duty();
  else if (scenario == "rewind")
    rewind();
  else
    require(false, "unknown case");
}
