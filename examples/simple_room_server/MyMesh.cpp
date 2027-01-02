#include "MyMesh.h"
#ifdef WITH_MQTT_OBSERVER
#include <helpers/observer/Observer.h>
#endif
#include <helpers/UTF8Helpers.h>
#include <algorithm>

#define REPLY_DELAY_MILLIS          1500
#define PUSH_NOTIFY_DELAY_MILLIS    2000
#define SYNC_PUSH_INTERVAL          1200

#define PUSH_ACK_TIMEOUT_FLOOD      12000
#define PUSH_TIMEOUT_BASE           4000
#define PUSH_ACK_TIMEOUT_FACTOR     2000

#define POST_SYNC_DELAY_SECS        6

#define FIRMWARE_VER_LEVEL       1

#define REQ_TYPE_GET_STATUS         0x01 // same as _GET_STATS
#define REQ_TYPE_KEEP_ALIVE         0x02
#define REQ_TYPE_GET_TELEMETRY_DATA 0x03
#define REQ_TYPE_GET_ACCESS_LIST    0x05

#define RESP_SERVER_LOGIN_OK        0 // response to ANON_REQ

#define LAZY_CONTACTS_WRITE_DELAY    5000

/// Binary status counters returned to room clients.
struct ServerStats {
  uint16_t batt_milli_volts;
  uint16_t curr_tx_queue_len;
  int16_t noise_floor;
  int16_t last_rssi;
  uint32_t n_packets_recv;
  uint32_t n_packets_sent;
  uint32_t total_air_time_secs;
  uint32_t total_up_time_secs;
  uint32_t n_sent_flood, n_sent_direct;
  uint32_t n_recv_flood, n_recv_direct;
  uint16_t err_events;
  int16_t last_snr;    // x 4
  uint16_t n_direct_dups, n_flood_dups;
  uint16_t n_posted, n_post_push;
};

void MyMesh::reconcileSync(ClientInfo* client, uint32_t since) {
  auto& room = client->extra.room;
  if (since > room.push_post_timestamp ||
      (room.pending_push && !room.sent_mask && since == room.push_post_timestamp)) room.prior_cursor = since;
  if (!posts[0].post_timestamp) {
    const uint32_t now = getRTCClock()->getCurrentTime();
    room.sync_since = since > now ? now : since;
    return;
  }

  if (since == room.sync_since) return;  // A newer push may still be in flight.
  if (since > room.sync_since) {
    // A timestamp already claimed before this push can belong to an earlier boot.
    if (!room.sent_mask || since != room.push_post_timestamp || since == room.prior_cursor) return;
  } else if (since) {
    // Rewind only to a retained post. A password login can also request all posts with zero.
    bool found = false;
    for (const auto& post : posts) {
      if (post.post_timestamp == since && !post.author.matches(client->id)) {
        found = true;
        break;
      }
    }
    if (!found) return;
  }
  room.sync_since = since;
  cancelPush(*client);
}

void MyMesh::cancelPush(ClientInfo& client) {
  auto& room = client.extra.room;
  if (room.pending_push) {
    for (int i = 0; i < _mgr->getOutboundTotal(); ++i) {
      if (_mgr->getOutboundByIdx(i) == room.pending_push) {
        releasePacket(_mgr->removeOutboundByIdx(i));
        break;
      }
    }
  }
  room.pending_push = nullptr;
  room.awaiting_ack = false;
  room.blocked_airtime = 0;
  room.push_failures = room.sent_mask = room.direct_mask = 0;
}

void MyMesh::cancelClientPush(ClientInfo& client, void* context) {
  static_cast<MyMesh*>(context)->cancelPush(client);
}

void MyMesh::resumePush(ClientInfo& client) {
  auto& room = client.extra.room;
  if (room.push_failures >= 3) {
    // Leave room for three attempts without using the reserved value 255.
    room.first_attempt = room.first_attempt >= 250 ? 4 : room.first_attempt + 3;
    room.push_failures = 0;
  }
}

void MyMesh::storePost(const mesh::Identity &author, const char *postData) {
  int idx = next_post_idx;
  if (posts[idx].post_timestamp) {
    for (int i = 0; i < acl.getNumClients(); ++i) {
      auto* client = acl.getClientByIdx(i);
      if (client->extra.room.push_post_timestamp == posts[idx].post_timestamp) cancelPush(*client);
    }
  }

  posts[idx].author = author; // add to cyclic queue
  StrHelper::strncpy(posts[idx].text, postData, sizeof(posts[idx].text));

  const uint32_t timestamp = getRTCClock()->getCurrentTimeUnique();
  if (!posts[0].post_timestamp) {
    // The first post can share the startup second or follow a clock correction.
    for (int i = 0; i < acl.getNumClients(); ++i) {
      auto& cursor = acl.getClientByIdx(i)->extra.room.sync_since;
      if (cursor >= timestamp) cursor = timestamp - 1;
    }
  }
  posts[idx].post_timestamp = timestamp;
  posts[idx].readyAt = arduinoUptimeMillis() + POST_SYNC_DELAY_SECS * 1000;
  MESH_DEBUG_PRINTLN("room.post: storePost idx=%d text=%s", idx, posts[idx].text);
  MESH_DEBUG_PRINTLN("room.post: timestamp=%u", posts[idx].post_timestamp);
  next_post_idx = (next_post_idx + 1) % MAX_UNSYNCED_POSTS;

  if (!next_push && acl.getNumClients()) next_push = futureMillis(PUSH_NOTIFY_DELAY_MILLIS) | 1;
  _num_posted++; // stats
  MESH_DEBUG_PRINTLN("room.post: next_post_idx=%d num_posted=%d push scheduled", next_post_idx, _num_posted);
}

void MyMesh::pushPostToClient(ClientInfo *client, PostInfo &post) {
  MESH_DEBUG_PRINTLN("room.post: pushPostToClient text=%s", post.text);
  auto& room = client->extra.room;
  if (room.push_post_timestamp != post.post_timestamp) cancelPush(*client);
  room.blocked_airtime = 0;
  if (!room.sent_mask) {
    getRNG()->random(&room.first_attempt, 1);
    room.first_attempt &= 3;
  }
  int len = 0;
  memcpy(&reply_data[len], &post.post_timestamp, 4);
  len += 4; // this is a PAST timestamp... but should be accepted by client

  const uint8_t attempt = room.first_attempt + room.push_failures;
  room.pending_attempt = attempt & 3;
  reply_data[len++] = (TXT_TYPE_SIGNED_PLAIN << 2) | room.pending_attempt;

  // encode prefix of post.author.pub_key
  memcpy(&reply_data[len], post.author.pub_key, 4);
  len += 4; // just first 4 bytes

  int text_len = strlen(post.text);
  memcpy(&reply_data[len], post.text, text_len);
  len += text_len;

  // calc expected ACK reply
  mesh::Utils::sha256((uint8_t *)&room.pending_ack, 4, reply_data, len, client->id.pub_key, PUB_KEY_SIZE);

  // The extended attempt changes the packet hash but is outside the signed post ACK.
  if (room.sent_mask == 0x0F) {
    reply_data[len++] = 0;
    reply_data[len++] = attempt;
  }

  auto reply = createDatagram(PAYLOAD_TYPE_TXT_MSG, client->id, client->shared_secret, reply_data, len);
  if (reply) {
    room.push_post_timestamp = post.post_timestamp;
    room.pending_push = reply;
    const int queued = _mgr->getOutboundTotal();
    // A relay may already have forwarded all four direct ACKs. Request a path return.
    bool flood = client->out_path_len == OUT_PATH_UNKNOWN;
    if (!flood && (client->out_path_len & mesh::Packet::MAX_PATH_HASH_COUNT) &&
        room.direct_mask == 0x0F && room.push_failures == 2 && _prefs.flood_max) {
      const auto* region = region_map.getDefaultRegion();
      flood = region ? !default_scope.isNull() && !(region->flags & REGION_DENY_FLOOD)
                     : default_scope.isNull() && _prefs.flood_max_unscoped &&
                       !(region_map.getWildcard().flags & REGION_DENY_FLOOD);
    }
    if (flood) {
      sendFloodScoped(default_scope, reply, 0, _prefs.path_hash_mode + 1);
    } else {
      sendDirect(reply, client->out_path, client->out_path_len);
    }
    if (_mgr->getOutboundTotal() == queued) room.pending_push = nullptr;
  } else {
    MESH_DEBUG_PRINTLN("Unable to push post to client");
  }
}

uint8_t MyMesh::getUnsyncedCount(ClientInfo *client) {
  uint8_t count = 0;
  for (int k = 0; k < MAX_UNSYNCED_POSTS; k++) {
    if (posts[k].post_timestamp > client->extra.room.sync_since // is new post for this Client?
        && !posts[k].author.matches(client->id)) {   // don't push posts to the author
      count++;
    }
  }
  return count;
}

bool MyMesh::processAck(ClientInfo& client, uint32_t ack) {
  if (!matchesPushAck(client, ack, true)) return false;
  client.extra.room.sync_since = client.extra.room.push_post_timestamp;
  cancelPush(client);
  return true;
}

bool MyMesh::matchesPushAck(const ClientInfo& client, uint32_t ack, bool authenticated) {
  const auto& room = client.extra.room;
  for (uint8_t i = 0; i < sizeof(room.sent_acks) / sizeof(room.sent_acks[0]); ++i) {
    const uint8_t bit = 1U << i;
    if ((room.sent_mask & bit) && (authenticated || (room.direct_mask & bit)) &&
        room.sent_acks[i] == ack) return true;
  }
  return false;
}

mesh::Packet *MyMesh::createSelfAdvert() {
  uint8_t app_data[MAX_ADVERT_DATA_SIZE];
  uint8_t app_data_len = _cli.buildAdvertData(ADV_TYPE_ROOM, app_data);

  return createAdvert(self_id, app_data, app_data_len);
}

int MyMesh::handleRequest(const mesh::Packet& request, ClientInfo *sender, uint32_t sender_timestamp, uint8_t *payload,
                          size_t payload_len) {
  memcpy(reply_data, &sender_timestamp, 4); // reflect sender_timestamp back in response packet (kind of like a 'tag')

  if (payload[0] == REQ_TYPE_GET_STATUS) {
    ServerStats stats;
    stats.batt_milli_volts = board.getBattMilliVolts();
    stats.curr_tx_queue_len = _mgr->getOutboundTotal();
    stats.noise_floor = (int16_t)_radio->getNoiseFloor();
    stats.last_rssi = (int16_t)radio_driver.getLastRSSI();
    stats.n_packets_recv = radio_driver.getPacketsRecv();
    stats.n_packets_sent = radio_driver.getPacketsSent();
    stats.total_air_time_secs = getTotalAirTime() / 1000;
    stats.total_up_time_secs = arduinoUptimeMillis() / 1000;
    stats.n_sent_flood = getNumSentFlood();
    stats.n_sent_direct = getNumSentDirect();
    stats.n_recv_flood = getNumRecvFlood();
    stats.n_recv_direct = getNumRecvDirect();
    stats.err_events = _err_flags;
    stats.last_snr = (int16_t)(radio_driver.getLastSNR() * 4);
    stats.n_direct_dups = std::min<uint32_t>(((SimpleMeshTables *)getTables())->getNumDirectDups(), 0xFFFF);
    stats.n_flood_dups = std::min<uint32_t>(((SimpleMeshTables *)getTables())->getNumFloodDups(), 0xFFFF);
    stats.n_posted = _num_posted;
    stats.n_post_push = _num_post_pushes;

    memcpy(&reply_data[4], &stats, sizeof(stats));
    return 4 + sizeof(stats);
  }
  if (payload[0] == REQ_TYPE_GET_TELEMETRY_DATA) {
    uint8_t perm_mask = ~(payload[1]); // Inverted permission mask

    telemetry.reset();
    telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
    // query other sensors -- target specific
    if ((sender->permissions & PERM_ACL_ROLE_MASK) == PERM_ACL_GUEST) {
      perm_mask = 0x00;  // just base telemetry allowed
    }
    sensors.querySensors(perm_mask, telemetry);

    // This default temperature will be overridden by external sensors (if any)
    float temperature = board.getMCUTemperature();
    if (settings::isFinite(temperature)) {
      telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature); // Built-in MCU Temperature
    }

    uint8_t tlen = telemetry.getSize();
    memcpy(&reply_data[4], telemetry.getBuffer(), tlen);
    return 4 + tlen; // reply_len
  }
  if (payload[0] == REQ_TYPE_GET_ACCESS_LIST && sender->isAdmin() && payload_len >= 3 &&
      payload[1] == 0 && payload[2] == 0) {
    return acl.writeAccessList(reply_data, request, true);
  }
  return 0; // unknown command
}

void MyMesh::logRxRaw(float snr, float rssi, const uint8_t raw[], int len) {
#if MESH_PACKET_LOGGING
  Serial.print(getLogDateTime());
  Serial.print(" RAW: ");
  mesh::Utils::printHex(Serial, raw, len);
  Serial.println();
#endif
}

void MyMesh::logRx(mesh::Packet *pkt, int len, float score) {
  if (_logging) _logging = packet_log::record(_fs, getLogDateTime(), packet_log::Received, *pkt, len, *_radio, score);
}
void MyMesh::logTx(mesh::Packet *pkt, int len) {
  for (int i = 0; i < acl.getNumClients(); ++i) {
    auto& room = acl.getClientByIdx(i)->extra.room;
    if (room.pending_push != pkt) continue;
    room.pending_push = nullptr;
    const uint8_t bit = 1U << room.pending_attempt;
    room.sent_acks[room.pending_attempt] = room.pending_ack;
    room.sent_mask |= bit;
    const bool flood = pkt->isRouteFlood();
    if (!flood) room.direct_mask |= bit;
    room.ack_timeout = futureMillis(flood ? PUSH_ACK_TIMEOUT_FLOOD :
        PUSH_TIMEOUT_BASE + PUSH_ACK_TIMEOUT_FACTOR * (pkt->getPathHashCount() + 1));
    room.awaiting_ack = true;
    ++_num_post_pushes;
    break;
  }
  if (_logging) _logging = packet_log::record(_fs, getLogDateTime(), packet_log::Sent, *pkt, len, *_radio);
}
void MyMesh::logTxFail(mesh::Packet *pkt, int len) {
  onTxRejected(pkt, len, 0);
}

void MyMesh::onTxRejected(mesh::Packet *pkt, int len, uint32_t overBudget) {
  for (int i = 0; i < acl.getNumClients(); ++i) {
    auto& room = acl.getClientByIdx(i)->extra.room;
    if (room.pending_push == pkt) {
      room.pending_push = nullptr;
      room.blocked_airtime = overBudget;
      break;
    }
  }
  if (_logging) _logging = packet_log::record(_fs, getLogDateTime(), packet_log::Failed, *pkt, len, *_radio);
}

int MyMesh::calcRxDelay(float score, uint32_t air_time) const {
  return rxDelayMillis(_prefs.rx_delay_base, score, air_time);
}

const char *MyMesh::getLogDateTime() {
  static char tmp[32];
  uint32_t now = getRTCClock()->getCurrentTime();
  DateTime dt = DateTime(now);
  sprintf(tmp, "%02d:%02d:%02d - %d/%d/%d U", dt.hour(), dt.minute(), dt.second(), dt.day(), dt.month(),
          dt.year());
  return tmp;
}

uint32_t MyMesh::getRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}
uint32_t MyMesh::getDirectRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.direct_tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}

bool MyMesh::allowPacketForward(const mesh::Packet *packet) {
  if (_prefs.disable_fwd) return false;
  if (packet->isRouteFlood()
      && mesh::isFloodHopLimitExceeded(packet, _prefs.flood_max, _prefs.flood_max_unscoped, _prefs.flood_max_advert)) {
    return false;
  }
  return true;
}

mesh::DispatcherAction MyMesh::onRecvPacket(mesh::Packet* pkt) {
  if (pkt->getRouteType() == ROUTE_TYPE_TRANSPORT_FLOOD) {
    recv_pkt_region = region_map.findMatch(pkt, REGION_DENY_FLOOD);
  } else if (pkt->getRouteType() == ROUTE_TYPE_FLOOD) {
    if (region_map.getWildcard().flags & REGION_DENY_FLOOD) {
      recv_pkt_region = NULL;
    } else {
      recv_pkt_region =  &region_map.getWildcard();
    }
  } else {
    recv_pkt_region = NULL;
  }
  return Mesh::onRecvPacket(pkt);
}

void MyMesh::onAnonDataRecv(mesh::Packet *packet, const uint8_t *secret, const mesh::Identity &sender,
                            uint8_t *data, size_t len) {
  if (packet->getPayloadType() == PAYLOAD_TYPE_ANON_REQ) { // received an initial request by a possible admin
                                                           // client (unknown at this stage)
    uint32_t sender_timestamp, sender_sync_since;
    memcpy(&sender_timestamp, data, 4);
    memcpy(&sender_sync_since, &data[4], 4); // sender's "sync messages SINCE x" timestamp

    data[len] = 0;                                        // ensure null terminator

    ClientInfo* client = NULL;
    if (data[8] == 0) {   // blank password, just check if sender is in ACL
      client = acl.getClient(sender.pub_key, PUB_KEY_SIZE);
      if (client == NULL) {
      #if MESH_DEBUG
        MESH_DEBUG_PRINTLN("Login, sender not in ACL");
      #endif
      }
    }
    if (client == NULL) {
      uint8_t perm;
      if (_prefs.password[0] && strcmp((const char*)&data[8], _prefs.password) == 0) { // check for valid admin password
        perm = PERM_ACL_ADMIN;
      } else {
        if (_prefs.guest_password[0] && strcmp((const char*)&data[8], _prefs.guest_password) == 0) {   // check the room/public password
          perm = PERM_ACL_READ_WRITE;
        } else if (_prefs.allow_read_only) {
          perm = PERM_ACL_GUEST;
        } else {
          MESH_DEBUG_PRINTLN("Incorrect room password");
          return; // no response. Client will timeout
        }
      }

      client = acl.putClient(sender, 0);  // add to known clients (if not already known)
      if (client == NULL) return;

      // Only an explicit permission change may demote a saved administrator.
      if (client->isAdmin() && perm != PERM_ACL_ADMIN) return;
      if (sender_timestamp <= client->last_timestamp) {
        MESH_DEBUG_PRINTLN("possible replay attack!");
        return;
      }

      MESH_DEBUG_PRINTLN("Login success!");
      client->last_timestamp = sender_timestamp;
      client->extra.room.lastWasPost = false;
      client->permissions &= ~PERM_ACL_ROLE_MASK;
      client->permissions |= perm;
      memcpy(client->shared_secret, secret, PUB_KEY_SIZE);

      if (!dirty_contacts_expiry && client->isAdmin()) {
        dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY) | 1;
      }
    }
    if (data[8] || sender_sync_since) reconcileSync(client, sender_sync_since);
    resumePush(*client);
    client->last_activity = getRTCClock()->getCurrentTime();

    if (packet->isRouteFlood()) {
      client->extra.room.blocked_airtime = 0;
      client->out_path_len = OUT_PATH_UNKNOWN;  // need to rediscover out_path
    }

    uint32_t now = getRTCClock()->getCurrentTimeUnique();
    memcpy(reply_data, &now, 4); // response packets always prefixed with timestamp

    reply_data[4] = RESP_SERVER_LOGIN_OK;
    reply_data[5] = 0; // Reserved for the legacy keepalive interval
    reply_data[6] = (client->isAdmin() ? 1 : (client->permissions == 0 ? 2 : 0));
    reply_data[7] = client->permissions;
    getRNG()->random(&reply_data[8], 4);   // random blob to help packet-hash uniqueness
    reply_data[12] = FIRMWARE_VER_LEVEL;

    // Repeated logins cannot extend an outstanding grace period.
    auto& ready = client->extra.room.login_ready;
    if (!ready) ready = futureMillis(PUSH_NOTIFY_DELAY_MILLIS) | 1;
    if (!next_push) next_push = ready;

    if (packet->isRouteFlood()) {
      // let this sender know path TO here, so they can use sendDirect(), and ALSO encode the response
      mesh::Packet *path = createPathReturn(sender, client->shared_secret, packet->path, packet->path_len,
                                            PAYLOAD_TYPE_RESPONSE, reply_data, 13);
      if (path) sendFloodReply(path, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
    } else {
      mesh::Packet *reply = createDatagram(PAYLOAD_TYPE_RESPONSE, sender, client->shared_secret, reply_data, 13);
      if (reply) {
        if (client->out_path_len != OUT_PATH_UNKNOWN) { // we have an out_path, so send DIRECT
          sendDirect(reply, client->out_path, client->out_path_len, SERVER_RESPONSE_DELAY);
        } else {
          sendFloodReply(reply, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
        }
      }
    }
  }
}

int MyMesh::searchPeersByHash(const uint8_t *hash) {
  int n = 0;
  for (int i = 0; i < acl.getNumClients(); i++) {
    if (acl.getClientByIdx(i)->id.isHashMatch(hash)) {
      matching_peer_indexes[n++] = i; // store the INDEXES of matching contacts (for subsequent 'peer' methods)
    }
  }
  return n;
}

void MyMesh::getPeerSharedSecret(uint8_t *dest_secret, int peer_idx) {
  int i = matching_peer_indexes[peer_idx];
  if (i >= 0 && i < acl.getNumClients()) {
    // lookup pre-calculated shared_secret
    memcpy(dest_secret, acl.getClientByIdx(i)->shared_secret, PUB_KEY_SIZE);
  } else {
    MESH_DEBUG_PRINTLN("getPeerSharedSecret: Invalid peer idx: %d", i);
  }
}

void MyMesh::onPeerDataRecv(mesh::Packet *packet, uint8_t type, int sender_idx, const uint8_t *secret,
                            uint8_t *data, size_t len) {
  int i = matching_peer_indexes[sender_idx];
  if (i < 0 || i >= acl.getNumClients()) { // get from our known_clients table (sender SHOULD already be known in this context)
    MESH_DEBUG_PRINTLN("onPeerDataRecv: invalid peer idx: %d", i);
    return;
  }
  auto client = acl.getClientByIdx(i);
  if (type == PAYLOAD_TYPE_TXT_MSG && len > 5) { // a CLI command or new Post
    uint32_t sender_timestamp;
    memcpy(&sender_timestamp, data, 4); // timestamp (by sender's RTC clock - which could be wrong)
    uint8_t flags = (data[4] >> 2);        // message attempt number, and other flags

    data[len] = 0;
    const char* text = reinterpret_cast<const char*>(data + 5);
    const size_t textLength = strlen(text);
    if (!(flags == TXT_TYPE_PLAIN || flags == TXT_TYPE_CLI_DATA || flags == TXT_TYPE_CLI_COMMAND)) {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: unsupported command flags received: flags=%02x", (uint32_t)flags);
    } else if (!mesh::isValidUtf8TextAndPadding(&data[5], len - 5) ||
               (flags == TXT_TYPE_PLAIN && !PostInfo::validText(text))) {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: invalid text payload! (id prefix: %02X:%02X)", client->id.pub_key[0], client->id.pub_key[1]);
      _err_flags |= ERR_EVENT_DIAG1;   // report in next Get Stats
    } else if (_reply_echo.matches(data, 5 + textLength)) {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: text is our own CLI reply");
    } else if (sender_timestamp >= client->last_timestamp) { // prevent replay attacks, but send Acks for retries
      if (flags == TXT_TYPE_PLAIN &&
          (!_radio->txAllowed() || (client->permissions & PERM_ACL_ROLE_MASK) < PERM_ACL_READ_WRITE)) return;
      const bool is_retry = sender_timestamp == client->last_timestamp;
      if (is_retry && flags == TXT_TYPE_PLAIN && !client->extra.room.lastWasPost) return;
      if (!is_retry) client->extra.room.lastWasPost = flags == TXT_TYPE_PLAIN;
      client->last_timestamp = sender_timestamp;

      uint32_t now = getRTCClock()->getCurrentTimeUnique();
      client->last_activity = now;
      resumePush(*client);

      uint32_t ack_hash; // calc truncated hash of the message timestamp + text + sender pub_key, to prove to
                         // sender that we got it
      mesh::Utils::sha256((uint8_t *)&ack_hash, 4, data, 5 + textLength, client->id.pub_key,
                          PUB_KEY_SIZE);

      if (flags == TXT_TYPE_PLAIN) {
        auto& room = client->extra.room;
        if (!is_retry) {
          room.lastPostFlags = data[4];
          room.lastPostHash = ack_hash;
        } else {
          // The attempt bits change the wire ACK, but the post must match.
          uint32_t original = ack_hash;
          if (data[4] != room.lastPostFlags) {
            const uint8_t attempt = data[4];
            data[4] = room.lastPostFlags;
            mesh::Utils::sha256((uint8_t*)&original, 4, data, 5 + textLength,
                                client->id.pub_key, PUB_KEY_SIZE);
            data[4] = attempt;
          }
          if (original != room.lastPostHash) return;
        }
      }

      // 5-byte datagram header + 3-byte reflected CLI prefix + 160-byte reply text + NUL
      uint8_t temp[169];
      bool send_ack;
      if (flags == TXT_TYPE_CLI_DATA || flags == TXT_TYPE_CLI_COMMAND) {
        if (client->isAdmin()) {
          if (is_retry) {
            temp[5] = 0; // no reply
          } else {
            // A permission change can move the sender during ACL compaction.
            const mesh::Identity sender = client->id;
            handleCommand(sender_timestamp, (char *)&data[5], (char *)&temp[5]);
            client = acl.getClient(sender.pub_key, PUB_KEY_SIZE);
            if (!client) return;
            temp[4] = (TXT_TYPE_CLI_DATA << 2);
          }
          send_ack = false;
        } else {
          temp[5] = 0;      // no reply
          send_ack = false; // and no ACK...  user shoudn't be sending these
        }
      } else { // TXT_TYPE_PLAIN
        if (!is_retry) storePost(client->id, text);
        temp[5] = 0;
        send_ack = true;
      }

      uint32_t delay_millis;
      if (send_ack) {
        if (client->out_path_len == OUT_PATH_UNKNOWN) {
          mesh::Packet *ack = createAck(ack_hash);
          if (ack) sendFloodReply(ack, TXT_ACK_DELAY, packet->getPathHashSize());
          delay_millis = TXT_ACK_DELAY + REPLY_DELAY_MILLIS;
        } else {
          uint32_t d = TXT_ACK_DELAY;
          auto* ack = createAck(ack_hash);
          if (ack && getExtraAckTransmitCount() > 0) {
            if (auto* extra = createMultiAck(ack_hash, 1)) {
              sendDirect(extra, client->out_path, client->out_path_len, d);
              d += 300;
            }
          }
          if (ack) sendDirect(ack, client->out_path, client->out_path_len, d);
          delay_millis = d + REPLY_DELAY_MILLIS;
        }
      } else {
        delay_millis = 0;
      }

      int text_len = strlen((char *)&temp[5]);
      if (text_len > 0) {
        if (now == sender_timestamp) {
          // Keep reply timestamps distinct so clients identify each response.
          now++;
        }
        memcpy(temp, &now, 4); // mostly an extra blob to help make packet_hash unique
        _reply_echo.note(temp, 5 + text_len);

        // calc expected ACK reply
        // mesh::Utils::sha256((uint8_t *)&expected_ack_crc, 4, temp, 5 + text_len, self_id.pub_key,

        auto reply = createDatagram(PAYLOAD_TYPE_TXT_MSG, client->id, secret, temp, 5 + text_len);
        if (reply) {
          if (client->out_path_len == OUT_PATH_UNKNOWN) {
            sendFloodReply(reply, delay_millis + SERVER_RESPONSE_DELAY, packet->getPathHashSize());
          } else {
            sendDirect(reply, client->out_path, client->out_path_len, delay_millis + SERVER_RESPONSE_DELAY);
          }
        }
      }
    } else {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: possible replay attack detected");
    }
  } else if (type == PAYLOAD_TYPE_REQ && len >= 5) {
    uint32_t sender_timestamp;
    memcpy(&sender_timestamp, data, 4); // timestamp (by sender's RTC clock - which could be wrong)
    if (sender_timestamp < client->last_req_timestamp) { // prevent replay attacks
      MESH_DEBUG_PRINTLN("onPeerDataRecv: possible replay attack detected");
    } else {
      client->last_req_timestamp = sender_timestamp;

      uint32_t now = getRTCClock()->getCurrentTime();
      client->last_activity = now; // <-- THIS will keep client connection alive
      resumePush(*client);

      if (data[4] == REQ_TYPE_KEEP_ALIVE && packet->isRouteDirect()) { // request type
        uint32_t forceSince = 0;
        if (len >= 9) {                     // optional - last post_timestamp client received
          memcpy(&forceSince, &data[5], 4); // NOTE: this may be 0, if part of decrypted PADDING!
        } else {
          memcpy(&data[5], &forceSince, 4); // make sure there are zeroes in payload (for ack_hash calc below)
        }
        if (forceSince > 0) {
          reconcileSync(client, forceSince);
        }

        // RULE: only send keep_alive response DIRECT!
        if (client->out_path_len != OUT_PATH_UNKNOWN) {
          uint32_t ack_hash; // calc ACK to prove to sender that we got request
          mesh::Utils::sha256((uint8_t *)&ack_hash, 4, data, 9, client->id.pub_key, PUB_KEY_SIZE);

          auto reply = createAck(ack_hash);
          if (reply) {
            reply->payload[reply->payload_len++] = getUnsyncedCount(client); // Append unsynced count to the ACK
            sendDirect(reply, client->out_path, client->out_path_len, SERVER_RESPONSE_DELAY);
          }
        }
      } else {
        int reply_len = handleRequest(*packet, client, sender_timestamp, &data[4], len - 4);
        if (reply_len > 0) { // valid command
          if (packet->isRouteFlood()) {
            // let this sender know path TO here, so they can use sendDirect(), and ALSO encode the response
            mesh::Packet *path = createPathReturn(client->id, secret, packet->path, packet->path_len,
                                                  PAYLOAD_TYPE_RESPONSE, reply_data, reply_len);
            if (path) sendFloodReply(path, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
          } else {
            mesh::Packet *reply = createDatagram(PAYLOAD_TYPE_RESPONSE, client->id, secret, reply_data, reply_len);
            if (reply) {
              if (client->out_path_len != OUT_PATH_UNKNOWN) { // we have an out_path, so send DIRECT
                sendDirect(reply, client->out_path, client->out_path_len, SERVER_RESPONSE_DELAY);
              } else {
                sendFloodReply(reply, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
              }
            }
          }
        }
      }
    }
  }
}

bool MyMesh::onPeerPathRecv(mesh::Packet *packet, int sender_idx, const uint8_t *secret, uint8_t *path,
                            uint8_t path_len, uint8_t extra_type, uint8_t *extra, uint8_t extra_len) {
  // Path updates have no independent replay check.
  int i = matching_peer_indexes[sender_idx];

  if (i >= 0 && i < acl.getNumClients()) { // get from our known_clients table (sender SHOULD already be known in this context)
    MESH_DEBUG_PRINTLN("PATH to client, path_len=%d", (uint32_t)path_len);
    auto client = acl.getClientByIdx(i);
    if (client->out_path_len != path_len) client->extra.room.blocked_airtime = 0;
    client->out_path_len = mesh::Packet::copyPath(client->out_path, path, path_len); // store a copy of path, for sendDirect()
    client->last_activity = getRTCClock()->getCurrentTime();
    if (extra_type == PAYLOAD_TYPE_ACK && extra_len >= sizeof(uint32_t)) {
      uint32_t ack;
      memcpy(&ack, extra, sizeof(ack));
      processAck(*client, ack);
    }
  } else {
    MESH_DEBUG_PRINTLN("onPeerPathRecv: invalid peer idx: %d", i);
  }

  // NOTE: no reciprocal path send!!
  return false;
}

void MyMesh::onAckRecv(mesh::Packet *packet, uint32_t ack_crc) {
  ClientInfo* matched = nullptr;
  for (int i = 0; i < acl.getNumClients(); ++i) {
    auto client = acl.getClientByIdx(i);
    if (!matchesPushAck(*client, ack_crc, false)) continue;
    if (matched) return;
    matched = client;
  }
  if (matched && processAck(*matched, ack_crc)) packet->markDoNotRetransmit();
}

MyMesh::MyMesh(mesh::MainBoard &board, mesh::Radio &radio, mesh::MillisecondClock &ms, mesh::RNG &rng,
               mesh::RTCClock &rtc, mesh::MeshTables &tables)
    : mesh::Mesh(radio, ms, rng, rtc, *new StaticPoolPacketManager(32), tables),
      region_map(key_store), temp_map(key_store),
      _cli(board, rtc, sensors, region_map, acl, &_prefs, this),
      telemetry(MAX_PACKET_PAYLOAD - 4)
{
  next_local_advert = next_flood_advert = 0;
  dirty_contacts_expiry = 0;
  _logging = false;
  region_load_active = false;
  set_radio_at = revert_radio_at = 0;
  recv_pkt_region = NULL;

  // defaults
  _prefs.airtime_factor = 1.0;
  _prefs.rx_delay_base = 0.0f;
  _prefs.tx_delay_factor = 0.5f;
  _prefs.direct_tx_delay_factor = 0.2f;
  _prefs.node_lat = ADVERT_LAT;
  _prefs.node_lon = ADVERT_LON;
  _prefs.password[0] = 0;
  _prefs.freq = LORA_FREQ;
  _prefs.sf = LORA_SF;
  _prefs.bw = LORA_BW;
  _prefs.cr = LORA_CR;
  _prefs.tx_power_dbm = LORA_TX_POWER;
  _prefs.disable_fwd = 1;
  _prefs.advert_interval = 0;
  _prefs.flood_advert_interval = 23;
  _prefs.flood_max = 64;
  _prefs.flood_max_unscoped = 64;
  _prefs.flood_max_advert = 8;
  _prefs.interference_threshold = 0; // disabled
  _prefs.cad_enabled = 0;            // Hardware CAD before TX starts off.

  // GPS defaults
  _prefs.gps_enabled = 0;
  _prefs.gps_interval = 0;
  _prefs.advert_loc_policy = ADVERT_LOC_NONE;

#if defined(USE_SX1262) || defined(USE_SX1268)
#ifdef SX126X_RX_BOOSTED_GAIN
  _prefs.rx_boosted_gain = SX126X_RX_BOOSTED_GAIN;
#else
  _prefs.rx_boosted_gain = 1; // This role defaults to boosted RX gain.
#endif
#endif

  next_post_idx = 0;
  next_client_idx = 0;
  next_push = 0;
  memset(posts, 0, sizeof(posts));
  _num_posted = _num_post_pushes = 0;

  memset(default_scope.key, 0, sizeof(default_scope.key));
}

void MyMesh::begin(FILESYSTEM *fs) {
  _fs = fs;
  makeFactoryNodeName(_prefs.node_name, ADVERT_NAME, self_id.pub_key);
  // load persisted prefs
  const bool restoreTx = _cli.loadPrefs(_fs, radio_driver);
  mesh::Mesh::begin();

  acl.load(_fs, self_id);
  acl.setRemovalHandler(cancelClientPush, this);
  for (int i = 0; i < acl.getNumClients(); ++i) {
    auto* client = acl.getClientByIdx(i);
    reconcileSync(client, client->extra.room.sync_since);
  }
  region_map.load(_fs);

  // establish default-scope
  {
    RegionEntry* r = region_map.getDefaultRegion();
    if (r) {
      region_map.getTransportKeysFor(*r, &default_scope, 1);
    } else {
#ifdef DEFAULT_FLOOD_SCOPE_NAME
      r = region_map.findByName(DEFAULT_FLOOD_SCOPE_NAME);
      if (r == NULL) {
        r = region_map.putRegion(DEFAULT_FLOOD_SCOPE_NAME, 0);  // auto-create the default scope region
        if (r) { r->flags = 0; }   // Allow-flood
      }
      if (r) {
        region_map.setDefaultRegion(r);
        region_map.getTransportKeysFor(*r, &default_scope, 1);
      }
#endif
    }
  }

  radio_driver.configure(LoRaProfile::from(_prefs), restoreTx);
  if (!radio_driver.setRxBoostedGainMode(_prefs.rx_boosted_gain)) {
    Serial.println("Error: could not apply saved RX gain");
  }

  updateAdvertTimer();
  updateFloodAdvertTimer();

#if ENV_INCLUDE_GPS == 1
  applyGpsPrefs();
#endif
}

void MyMesh::sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size) {
  if (scope.isNull()) {
    sendFlood(pkt, delay_millis, path_hash_size);
  } else {
    uint16_t codes[2];
    codes[0] = scope.calcTransportCode(pkt);
    codes[1] = 0;
    sendFlood(pkt, codes, delay_millis, path_hash_size);
  }
}

void MyMesh::sendFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size) {
  TransportKey req_scope;
  bool is_wildcard = recv_pkt_region != NULL && recv_pkt_region->isWildcard();
  bool req_scope_known = recv_pkt_region != NULL && !is_wildcard
                      && region_map.getTransportKeysFor(*recv_pkt_region, &req_scope, 1) > 0;

  switch (mesh::chooseReplyScope(req_scope_known, is_wildcard, !default_scope.isNull())) {
    case mesh::REPLY_SCOPE_REQUEST:
      sendFloodScoped(req_scope, packet, delay_millis, path_hash_size);   // reply with same scope as request
      break;
    case mesh::REPLY_SCOPE_DEFAULT:
      // requester's scope is unknown: DIRECT request (no transport codes), or code matched no Region.
      // un-scoped would be dropped at hop 0 by repeaters running flood.max.unscoped=0
      sendFloodScoped(default_scope, packet, delay_millis, path_hash_size);
      break;
    case mesh::REPLY_SCOPE_NONE:
      sendFlood(packet, delay_millis, path_hash_size);   // send un-scoped
      break;
  }
}

void MyMesh::applyTempRadioParams(float freq, float bw, uint8_t sf, uint8_t cr, int timeout_mins) {
  set_radio_at = futureMillis(2000) | 1; // give CLI reply some time to be sent back, before applying temp radio params
  pending_freq = freq;
  pending_bw = bw;
  pending_sf = sf;
  pending_cr = cr;

  revert_radio_at = futureMillis(2000 + timeout_mins * 60 * 1000) | 1; // schedule when to revert radio params
}

bool MyMesh::formatFileSystem() {
#if defined(NRF52_PLATFORM)
  return m1::reset(InternalFS);
#elif defined(ESP32)
  if (m7::eraseServerStorage()) board.reboot();
  Serial.println("Erase incomplete. TX off.");
  m7::recovery();
#else
#error "need to implement file system erase"
  return false;
#endif
}

bool MyMesh::sendSelfAdvertisement(int delay_millis, bool flood) {
  mesh::Packet *pkt = createSelfAdvert();
  if (pkt) {
    if (flood) {
      sendFloodScoped(default_scope, pkt, delay_millis, _prefs.path_hash_mode + 1);
    } else {
      sendZeroHop(pkt, delay_millis);
    }
    return true;
  }
  return false;
}

void MyMesh::onTxPermissionChanged() {
  next_push = 0;
  updateAdvertTimer();
  updateFloodAdvertTimer();
  for (int i = 0; i < acl.getNumClients(); ++i) {
    auto client = acl.getClientByIdx(i);
    cancelPush(*client);
    client->extra.room.login_ready = 0;
    client->last_activity = 0;
  }
}

void MyMesh::updateAdvertTimer() {
  if (_prefs.advert_interval > 0) { // schedule local advert timer
    next_local_advert = futureMillis((uint32_t)_prefs.advert_interval * 2 * 60 * 1000);
  } else {
    next_local_advert = 0; // stop the timer
  }
}
void MyMesh::updateFloodAdvertTimer() {
  if (_prefs.flood_advert_interval > 0) { // schedule flood advert timer
    next_flood_advert = futureMillis(((uint32_t)_prefs.flood_advert_interval) * 60 * 60 * 1000);
  } else {
    next_flood_advert = 0; // stop the timer
  }
}

void MyMesh::dumpLogFile() {
  File f = _fs->open(packet_log::Path);
  if (f) {
    while (f.available()) {
      int c = f.read();
      if (c < 0) break;
      Serial.print((char)c);
    }
    f.close();
  }
}

void MyMesh::setTxPower(int8_t power_dbm) {
  radio_driver.setTxPower(power_dbm);
}

bool MyMesh::setRxBoostedGain(bool enable) {
  return radio_driver.setRxBoostedGainMode(enable);
}

void MyMesh::startRegionsLoad() {
  temp_map.resetFrom(region_map);   // rebuild regions in a temp instance
  memset(load_stack, 0, sizeof(load_stack));
  load_stack[0] = &temp_map.getWildcard();
  region_load_active = true;
}

void MyMesh::onDefaultRegionChanged(const RegionEntry* r) {
  memset(default_scope.key, 0, sizeof(default_scope.key));
  if (r) {
    region_map.getTransportKeysFor(*r, &default_scope, 1);
  }
}

void MyMesh::clearStats() {
  radio_driver.resetStats();
  resetStats();
  ((SimpleMeshTables *)getTables())->resetStats();
}

void MyMesh::formatStatsReply(char *reply) {
  StatsFormatHelper::formatCoreStats(reply, board, _err_flags, _mgr);
}

void MyMesh::formatRadioStatsReply(char *reply) {
  StatsFormatHelper::formatRadioStats(reply, _radio, radio_driver, getTotalAirTime(), getReceiveAirTime());
}

void MyMesh::formatPacketStatsReply(char *reply) {
  StatsFormatHelper::formatPacketStats(reply, radio_driver, getNumSentFlood(), getNumSentDirect(), 
                                       getNumRecvFlood(), getNumRecvDirect());
}

void MyMesh::handleCommand(uint32_t sender_timestamp, char *command, char *reply, bool usbConsole, uint32_t session) {
  if (region_load_active) {
    if (region_load_session != session || region_load_usb != usbConsole) {
      strcpy(reply, "Err - region import busy");
      return;
    }
    if (StrHelper::isBlank(command)) {
      region_load_active = false;
      if (!load_stack[0]) {
        strcpy(reply, "Err - import discarded");
        return;
      }
      temp_map.resolveReferences();
      region_map = temp_map;
      onDefaultRegionChanged(region_map.getDefaultRegion());
      sprintf(reply, "OK - loaded %d regions", region_map.getCount());
    } else if (!load_stack[0] || !temp_map.importLine(command, load_stack, region_map)) {
      load_stack[0] = nullptr;
      strcpy(reply, "Err - invalid region import");
    } else {
      reply[0] = 0;
    }
    return;
  }

  if (!*command) {
    reply[0] = 0;
    return;
  }
  while (*command == ' ')
    command++; // skip leading spaces

  if (strlen(command) > 4 && command[2] == '|') { // optional prefix (for companion radio CLI)
    memcpy(reply, command, 3);                    // reflect the prefix back
    reply += 3;
    command += 3;
  }

  // handle ACL related commands
  if (memcmp(command, "setperm ", 8) == 0) {   // format:  setperm {pubkey-hex} {permissions-int8}
    char* hex = &command[8];
    char* sp = strchr(hex, ' ');   // look for separator char
    if (sp == NULL) {
      strcpy(reply, "Err - bad params");
    } else {
      *sp++ = 0;   // replace space with null terminator

      uint8_t pubkey[PUB_KEY_SIZE];
      const size_t hex_len = strlen(hex);
      long perms;
      if (hex_len == 0 || hex_len > PUB_KEY_SIZE * 2 || (hex_len & 1) ||
          !mesh::Utils::fromHex(pubkey, hex_len / 2, hex)) {
        strcpy(reply, "Err - bad pubkey");
      } else if (!settings::parseUnsigned(sp, PERM_ACL_ROLE_MASK, perms)) {
        strcpy(reply, "Err - invalid params");
      } else {
        if (acl.applyPermissions(self_id, pubkey, hex_len / 2, static_cast<uint8_t>(perms))) {
          const bool saved = acl.save(_fs, MyMesh::saveFilter);
          dirty_contacts_expiry = saved ? 0 : futureMillis(LAZY_CONTACTS_WRITE_DELAY) | 1;
          strcpy(reply, saved ? "OK" : "Err - permissions changed but not saved");
        } else {
          strcpy(reply, "Err - invalid params");
        }
      }
    }
  } else if (sender_timestamp == 0 && strcmp(command, "get acl") == 0) {
    if (!usbConsole) {
      strcpy(reply, "Read the ACL from the USB console");
      return;
    }
    Serial.println("ACL:");
    for (int i = 0; i < acl.getNumClients(); i++) {
      auto c = acl.getClientByIdx(i);
      if (c->permissions == 0) continue;  // skip deleted (or guest) entries

      Serial.printf("%02X ", c->permissions);
      mesh::Utils::printHex(Serial, c->id.pub_key, PUB_KEY_SIZE);
      Serial.printf("\n");
    }
    reply[0] = 0;
  } else if (strncmp(command, "room.post", 9) == 0) {
    char* msg = command + 9;
    while (*msg == ' ') msg++;
    if (!_radio->txAllowed()) {
      strcpy(reply, "Error: LoRa TX off");
    } else if (!PostInfo::validText(msg)) {
      strcpy(reply, "ERR - use 1 to 151 bytes of UTF-8 text");
    } else {
      storePost(self_id, msg);
      strcpy(reply, "OK");
    }
  } else if (memcmp(command, "set repeat on", 13) == 0) {
    strcpy(reply, "ERR - repeat now deprecated");
  } else{
    _cli.handleCommand(sender_timestamp, command, reply, usbConsole);  // common CLI commands
    if (region_load_active) {
      region_load_session = session;
      region_load_usb = usbConsole;
    }
  }
}

bool MyMesh::saveFilter(ClientInfo* client) {
  return client->isAdmin();    // only save Admins
}

void MyMesh::loop() {
  mesh::Mesh::loop();
#ifdef WITH_MQTT_OBSERVER
  observer::poll(*this, _err_flags, region_map, _prefs);
#endif

  if (!acl.getNumClients()) next_push = 0;
  if (_radio->txAllowed() && (!next_push || millisHasNowPassed(next_push)) && acl.getNumClients() > 0) {
    // check for ACK timeouts
    for (int i = 0; i < acl.getNumClients(); i++) {
      auto c = acl.getClientByIdx(i);
      if (c->extra.room.awaiting_ack && millisHasNowPassed(c->extra.room.ack_timeout)) {
        c->extra.room.push_failures++;
        c->extra.room.awaiting_ack = false;
        MESH_DEBUG_PRINTLN("pending ACK timed out: push_failures: %d", (uint32_t)c->extra.room.push_failures);
      }
    }
    // check next Round-Robin client, and sync next new post
    if (next_client_idx >= acl.getNumClients()) next_client_idx = 0;
    auto client = acl.getClientByIdx(next_client_idx++);
    bool did_push = false;
    auto& ready = client->extra.room.login_ready;
    if (ready && millisHasNowPassed(ready)) ready = 0;
    if (!ready && !client->extra.room.pending_push && !client->extra.room.awaiting_ack && client->last_activity != 0 &&
        client->extra.room.push_failures < 3) { // not already waiting for ACK, AND not evicted, AND retries not max
      MESH_DEBUG_PRINTLN("loop - checking for client %02X", (uint32_t)client->id.pub_key[0]);
      const uint64_t uptime = arduinoUptimeMillis();
      for (int k = 0, idx = next_post_idx; k < MAX_UNSYNCED_POSTS; k++) {
        auto p = &posts[idx];
        if (uptime >= p->readyAt &&
            p->post_timestamp > client->extra.room.sync_since // is new post for this Client?
            && !p->author.matches(client->id)) {   // don't push posts to the author
          // Keep posts ordered while the oldest one exceeds a full duty window.
          const auto& room = client->extra.room;
          if (room.blocked_airtime && room.push_post_timestamp == p->post_timestamp &&
              room.blocked_airtime > maxTxBudget()) break;
          pushPostToClient(client, *p);
          did_push = true;
          MESH_DEBUG_PRINTLN("loop - pushed to client %02X: %s", (uint32_t)client->id.pub_key[0], p->text);
          break;
        }
        idx = (idx + 1) % MAX_UNSYNCED_POSTS; // wrap to start of cyclic queue
      }
    } else {
      MESH_DEBUG_PRINTLN("loop - skipping busy (or evicted) client %02X", (uint32_t)client->id.pub_key[0]);
    }

    if (did_push) {
      next_push = futureMillis(SYNC_PUSH_INTERVAL) | 1;
    } else {
      // were no unsynced posts for curr client, so process next client much quicker! (in next loop())
      next_push = futureMillis(SYNC_PUSH_INTERVAL / 8) | 1;
    }
  }

  if (_radio->txAllowed() && _prefs.flood_advert_interval && millisHasNowPassed(next_flood_advert)) {
    mesh::Packet *pkt = createSelfAdvert();
    uint32_t delay_millis = 0;
    if (pkt) sendFloodScoped(default_scope, pkt, delay_millis, _prefs.path_hash_mode + 1);

    updateFloodAdvertTimer(); // schedule next flood advert
    updateAdvertTimer();      // also schedule local advert (so they don't overlap)
  } else if (_radio->txAllowed() && _prefs.advert_interval && millisHasNowPassed(next_local_advert)) {
    mesh::Packet *pkt = createSelfAdvert();
    if (pkt) sendZeroHop(pkt);

    updateAdvertTimer(); // schedule next local advert
  }

  if (set_radio_at && millisHasNowPassed(set_radio_at)) { // apply pending (temporary) radio params
    set_radio_at = 0;                                     // clear timer
    radio_driver.setParams(pending_freq, pending_bw, pending_sf, pending_cr);
    MESH_DEBUG_PRINTLN("Temp radio params");
  }

  if (revert_radio_at && millisHasNowPassed(revert_radio_at)) { // revert radio params to orig
    revert_radio_at = 0;                                        // clear timer
    radio_driver.setParams(_prefs.freq, _prefs.bw, _prefs.sf, _prefs.cr);
    _cli.radioRestored();
    MESH_DEBUG_PRINTLN("Radio params restored");
  }

  // is pending dirty contacts write needed?
  if (dirty_contacts_expiry && millisHasNowPassed(dirty_contacts_expiry)) {
    dirty_contacts_expiry = acl.save(_fs, MyMesh::saveFilter) ? 0 : futureMillis(LAZY_CONTACTS_WRITE_DELAY) | 1;
  }
}
