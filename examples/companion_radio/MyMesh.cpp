#include "MyMesh.h"
#include <helpers/IdentityBackup.h>
#include <helpers/AirtimePrefs.h>
#if defined(ETHERNET_ENABLED) || defined(ENABLE_WIFI_INTERFACE)
#include <helpers/LocalListener.h>
#if defined(BLE_PIN_CODE)
static const LocalListener tcp("/tcp", "ble");
#elif defined(ETHERNET_ENABLED)
static const LocalListener tcp("/tcp", "ethernet");
#else
static const LocalListener tcp("/tcp", "wifi");
#endif

bool MyMesh::tcpEnabled() const { return tcp.enabled(_store->getPrimaryFS()); }
#endif
#include <helpers/SerialCommandReader.h>

#include <Arduino.h> // needed for PlatformIO
#ifdef ENABLE_WIFI_INTERFACE
#include <WiFi.h>
#endif
#include <Mesh.h>

#define CMD_APP_START                 1
#define CMD_SEND_TXT_MSG              2
#define CMD_SEND_CHANNEL_TXT_MSG      3
#define CMD_GET_CONTACTS              4 // with optional 'since' (for efficient sync)
#define CMD_GET_DEVICE_TIME           5
#define CMD_SET_DEVICE_TIME           6
#define CMD_SEND_SELF_ADVERT          7
#define CMD_SET_ADVERT_NAME           8
#define CMD_ADD_UPDATE_CONTACT        9
#define CMD_SYNC_NEXT_MESSAGE         10
#define CMD_SET_RADIO_PARAMS          11
#define CMD_SET_RADIO_TX_POWER        12
#define CMD_RESET_PATH                13
#define CMD_SET_ADVERT_LATLON         14
#define CMD_REMOVE_CONTACT            15
#define CMD_SHARE_CONTACT             16
#define CMD_EXPORT_CONTACT            17
#define CMD_IMPORT_CONTACT            18
#define CMD_REBOOT                    19
#define CMD_GET_BATT_AND_STORAGE      20   // was CMD_GET_BATTERY_VOLTAGE
#define CMD_SET_TUNING_PARAMS         21
#define CMD_DEVICE_QUERY              22
#define CMD_EXPORT_PRIVATE_KEY        23
#define CMD_IMPORT_PRIVATE_KEY        24
#define CMD_SEND_RAW_DATA             25
#define CMD_SEND_LOGIN                26
#define CMD_SEND_STATUS_REQ           27
#define CMD_HAS_CONNECTION            28
#define CMD_LOGOUT                    29 // 'Disconnect'
#define CMD_GET_CONTACT_BY_KEY        30
#define CMD_GET_CHANNEL               31
#define CMD_SET_CHANNEL               32
#define CMD_SIGN_START                33
#define CMD_SIGN_DATA                 34
#define CMD_SIGN_FINISH               35
#define CMD_SEND_TRACE_PATH           36
#define CMD_SET_DEVICE_PIN            37
#define CMD_SET_OTHER_PARAMS          38
#define CMD_SEND_TELEMETRY_REQ        39
#define CMD_GET_CUSTOM_VARS           40
#define CMD_SET_CUSTOM_VAR            41
#define CMD_GET_ADVERT_PATH           42
#define CMD_GET_TUNING_PARAMS         43
// NOTE: CMD range 44..49 parked, potentially for WiFi operations
#define CMD_SEND_BINARY_REQ           50
#define CMD_FACTORY_RESET             51
#define CMD_SEND_PATH_DISCOVERY_REQ   52
#define CMD_SET_FLOOD_SCOPE_KEY       54   // v8+
#define CMD_SEND_CONTROL_DATA         55   // v8+
#define CMD_GET_STATS                 56   // v8+, second byte is stats type
#define CMD_SEND_ANON_REQ             57
#define CMD_SET_AUTOADD_CONFIG        58
#define CMD_GET_AUTOADD_CONFIG        59
#define CMD_GET_ALLOWED_REPEAT_FREQ   60
#define CMD_SET_PATH_HASH_MODE        61
#define CMD_SEND_CHANNEL_DATA         62
#define CMD_SET_DEFAULT_FLOOD_SCOPE   63
#define CMD_GET_DEFAULT_FLOOD_SCOPE   64
#define CMD_SEND_RAW_PACKET           65
#define CMD_RUN_CLI_COMMAND           66  // v14+

// Stats sub-types for CMD_GET_STATS
#define STATS_TYPE_CORE               0
#define STATS_TYPE_RADIO              1
#define STATS_TYPE_PACKETS             2

#define RESP_CODE_OK                  0
#define RESP_CODE_ERR                 1
#define RESP_CODE_CONTACTS_START      2  // first reply to CMD_GET_CONTACTS
#define RESP_CODE_CONTACT             3  // multiple of these (after CMD_GET_CONTACTS)
#define RESP_CODE_END_OF_CONTACTS     4  // last reply to CMD_GET_CONTACTS
#define RESP_CODE_SELF_INFO           5  // reply to CMD_APP_START
#define RESP_CODE_SENT                6  // reply to CMD_SEND_TXT_MSG
#define RESP_CODE_CONTACT_MSG_RECV    7  // a reply to CMD_SYNC_NEXT_MESSAGE (ver < 3)
#define RESP_CODE_CHANNEL_MSG_RECV    8  // a reply to CMD_SYNC_NEXT_MESSAGE (ver < 3)
#define RESP_CODE_CURR_TIME           9  // a reply to CMD_GET_DEVICE_TIME
#define RESP_CODE_NO_MORE_MESSAGES    10 // a reply to CMD_SYNC_NEXT_MESSAGE
#define RESP_CODE_EXPORT_CONTACT      11
#define RESP_CODE_BATT_AND_STORAGE    12 // a reply to a CMD_GET_BATT_AND_STORAGE
#define RESP_CODE_DEVICE_INFO         13 // a reply to CMD_DEVICE_QUERY
#define RESP_CODE_DISABLED            15
#define RESP_CODE_CONTACT_MSG_RECV_V3 16 // a reply to CMD_SYNC_NEXT_MESSAGE (ver >= 3)
#define RESP_CODE_CHANNEL_MSG_RECV_V3 17 // a reply to CMD_SYNC_NEXT_MESSAGE (ver >= 3)
#define RESP_CODE_CHANNEL_INFO        18 // a reply to CMD_GET_CHANNEL
#define RESP_CODE_SIGN_START          19
#define RESP_CODE_SIGNATURE           20
#define RESP_CODE_CUSTOM_VARS         21
#define RESP_CODE_ADVERT_PATH         22
#define RESP_CODE_TUNING_PARAMS       23
#define RESP_CODE_STATS               24   // v8+, second byte is stats type
#define RESP_CODE_AUTOADD_CONFIG      25
#define RESP_ALLOWED_REPEAT_FREQ      26
#define RESP_CODE_CHANNEL_DATA_RECV   27
#define RESP_CODE_DEFAULT_FLOOD_SCOPE 28
#define RESP_CODE_CLI_REPLY           29  // v14+, a reply to CMD_RUN_CLI_COMMAND

#define MAX_CHANNEL_DATA_LENGTH       (MAX_FRAME_SIZE - 9)

#define SEND_TIMEOUT_BASE_MILLIS        500
#define FLOOD_SEND_TIMEOUT_FACTOR       16.0f
#define DIRECT_SEND_PERHOP_FACTOR       6.0f
#define DIRECT_SEND_PERHOP_EXTRA_MILLIS 250
#define LAZY_CONTACTS_WRITE_DELAY       5000

#define PUBLIC_GROUP_PSK                "izOH6cXN6mrJ5e26oRXNcg=="

// these are _pushed_ to client app at any time
#define PUSH_CODE_ADVERT                0x80
#define PUSH_CODE_PATH_UPDATED          0x81
#define PUSH_CODE_SEND_CONFIRMED        0x82
#define PUSH_CODE_MSG_WAITING           0x83
#define PUSH_CODE_RAW_DATA              0x84
#define PUSH_CODE_LOGIN_SUCCESS         0x85
#define PUSH_CODE_LOGIN_FAIL            0x86
#define PUSH_CODE_STATUS_RESPONSE       0x87
#define PUSH_CODE_LOG_RX_DATA           0x88
#define PUSH_CODE_TRACE_DATA            0x89
#define PUSH_CODE_NEW_ADVERT            0x8A
#define PUSH_CODE_TELEMETRY_RESPONSE    0x8B
#define PUSH_CODE_BINARY_RESPONSE       0x8C
#define PUSH_CODE_PATH_DISCOVERY_RESPONSE 0x8D
#define PUSH_CODE_CONTROL_DATA          0x8E   // v8+
#define PUSH_CODE_CONTACT_DELETED       0x8F // used to notify client app of deleted contact when overwriting oldest
#define PUSH_CODE_CONTACTS_FULL         0x90 // used to notify client app that contacts storage is full

#define ERR_CODE_UNSUPPORTED_CMD        1
#define ERR_CODE_NOT_FOUND              2
#define ERR_CODE_TABLE_FULL             3
#define ERR_CODE_BAD_STATE              4
#define ERR_CODE_FILE_IO_ERROR          5
#define ERR_CODE_ILLEGAL_ARG            6

#define MAX_SIGN_DATA_LEN               (8 * 1024) // 8K

// Auto-add config bitmask
// Bit 0: If set, overwrite oldest non-favourite contact when contacts file is full
// Bits 1-4: these indicate which contact types to auto-add when manual_contact_mode = 0x01
#define AUTO_ADD_OVERWRITE_OLDEST (1 << 0)  // 0x01 - overwrite oldest non-favourite when full
#define AUTO_ADD_CHAT             (1 << 1)  // 0x02 - auto-add Chat (Companion) (ADV_TYPE_CHAT)
#define AUTO_ADD_REPEATER         (1 << 2)  // 0x04 - auto-add Repeater (ADV_TYPE_REPEATER)
#define AUTO_ADD_ROOM_SERVER      (1 << 3)  // 0x08 - auto-add Room Server (ADV_TYPE_ROOM)
#define AUTO_ADD_SENSOR           (1 << 4)  // 0x10 - auto-add Sensor (ADV_TYPE_SENSOR)

void MyMesh::writeOKFrame() {
  uint8_t buf[1];
  buf[0] = RESP_CODE_OK;
  _serial->writeFrame(buf, 1);
}
void MyMesh::writeErrFrame(uint8_t err_code) {
  uint8_t buf[2];
  buf[0] = RESP_CODE_ERR;
  buf[1] = err_code;
  _serial->writeFrame(buf, 2);
}

void MyMesh::writeDisabledFrame() {
  uint8_t buf[1];
  buf[0] = RESP_CODE_DISABLED;
  _serial->writeFrame(buf, 1);
}

bool MyMesh::writeContactRespFrame(uint8_t code, const ContactInfo &contact) {
  int i = 0;
  out_frame[i++] = code;
  memcpy(&out_frame[i], contact.id.pub_key, PUB_KEY_SIZE);
  i += PUB_KEY_SIZE;
  out_frame[i++] = contact.type;
  out_frame[i++] = contact.flags;
  out_frame[i++] = contact.out_path_len;
  memcpy(&out_frame[i], contact.out_path, MAX_PATH_SIZE);
  i += MAX_PATH_SIZE;
  StrHelper::strzcpy((char *)&out_frame[i], contact.name, 32);
  i += 32;
  memcpy(&out_frame[i], &contact.last_advert_timestamp, 4);
  i += 4;
  memcpy(&out_frame[i], &contact.gps_lat, 4);
  i += 4;
  memcpy(&out_frame[i], &contact.gps_lon, 4);
  i += 4;
  memcpy(&out_frame[i], &contact.lastmod, 4);
  i += 4;
  return _serial->writeFrame(out_frame, i) == i;
}

void MyMesh::updateContactFromFrame(ContactInfo &contact, uint32_t& last_mod, const uint8_t *frame, int len) {
  int i = 0;
  uint8_t code = frame[i++]; // eg. CMD_ADD_UPDATE_CONTACT
  memcpy(contact.id.pub_key, &frame[i], PUB_KEY_SIZE);
  i += PUB_KEY_SIZE;
  contact.type = frame[i++];
  contact.flags = frame[i++];
  contact.out_path_len = frame[i++];
  memcpy(contact.out_path, &frame[i], MAX_PATH_SIZE);
  i += MAX_PATH_SIZE;
  memcpy(contact.name, &frame[i], 32);
  contact.name[sizeof(contact.name) - 1] = 0;   // the app is not trusted to NUL-terminate
  i += 32;
  memcpy(&contact.last_advert_timestamp, &frame[i], 4);
  i += 4;
  if (len >= i + 8) { // optional fields
    memcpy(&contact.gps_lat, &frame[i], 4);
    i += 4;
    memcpy(&contact.gps_lon, &frame[i], 4);
    i += 4;
    if (len >= i + 4) {
      memcpy(&last_mod, &frame[i], 4);
    }
  }
}

bool MyMesh::Frame::isChannelMsg() const {
  return buf[0] == RESP_CODE_CHANNEL_MSG_RECV || buf[0] == RESP_CODE_CHANNEL_MSG_RECV_V3 ||
         buf[0] == RESP_CODE_CHANNEL_DATA_RECV;
}

bool MyMesh::Frame::isSignedPost() const {
  if (buf[0] != RESP_CODE_CONTACT_MSG_RECV && buf[0] != RESP_CODE_CONTACT_MSG_RECV_V3) return false;
  const int type = (buf[0] == RESP_CODE_CONTACT_MSG_RECV_V3 ? 4 : 1) + 7;
  return len >= type + 5 && buf[type] == TXT_TYPE_SIGNED_PLAIN;
}

void MyMesh::finishInboxReply() {
  const auto& message = offline_queue[0];
  if (message.isSignedPost() && !message.staleRoom) {
    const int sender = message.buf[0] == RESP_CODE_CONTACT_MSG_RECV_V3 ? 4 : 1;
    uint32_t timestamp;
    memcpy(&timestamp, &message.buf[sender + 8], sizeof(timestamp));
    commitRoomHandoff(&message.buf[sender], timestamp);
  }
  --offline_queue_len;
  memmove(offline_queue, offline_queue + 1, offline_queue_len * sizeof(offline_queue[0]));
  if (_listener) _listener->onQueueSizeChanged(offline_queue_len);
}

bool MyMesh::addToOfflineQueue(const uint8_t frame[], int len) {
  if (offline_queue_len >= OFFLINE_QUEUE_SIZE) {
    MESH_DEBUG_PRINTLN("WARN: offline_queue is full!");
    int pos = 0;
    while (pos < offline_queue_len && !offline_queue[pos].isChannelMsg()) ++pos;
    if (pos == offline_queue_len) {
      MESH_DEBUG_PRINTLN("INFO: no channel messages to remove from queue.");
      return false;
    }
    --offline_queue_len;
    for (int i = pos; i < offline_queue_len; i++) {
      offline_queue[i] = offline_queue[i + 1];
    }
    MESH_DEBUG_PRINTLN("INFO: removed oldest channel message from queue.");
  }
  offline_queue[offline_queue_len].len = len;
  offline_queue[offline_queue_len].staleRoom = false;
  memcpy(offline_queue[offline_queue_len].buf, frame, len);
  offline_queue_len++;
  return true;
}

float MyMesh::getAirtimeBudgetFactor() const {
  return _prefs.airtime_factor;
}

int MyMesh::getInterferenceThreshold() const {
  return _prefs.interference_threshold;
}
bool MyMesh::getCADEnabled() const {
  return _prefs.cad_enabled;
}

int MyMesh::calcRxDelay(float score, uint32_t air_time) const {
  if (_prefs.rx_delay_base <= 0.0f) return 0;
  return (int)((pow(_prefs.rx_delay_base, 0.85f - score) - 1.0) * air_time);
}

uint32_t MyMesh::getRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}
uint32_t MyMesh::getDirectRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.direct_tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}

uint8_t MyMesh::getExtraAckTransmitCount() const {
  return _prefs.multi_acks;
}

void MyMesh::logRxRaw(float snr, float rssi, const uint8_t raw[], int len) {
  if (_serial->isConnected() && len + 3 <= MAX_FRAME_SIZE) {
    int i = 0;
    out_frame[i++] = PUSH_CODE_LOG_RX_DATA;
    out_frame[i++] = (int8_t)(snr * 4);
    out_frame[i++] = (int8_t)(rssi);
    memcpy(&out_frame[i], raw, len);
    i += len;

    _serial->writeFrame(out_frame, i);
  }
}

bool MyMesh::isAutoAddEnabled() const {
  return (_prefs.manual_add_contacts & 1) == 0;
}

bool MyMesh::shouldAutoAddContactType(uint8_t contact_type) const {
  if ((_prefs.manual_add_contacts & 1) == 0) {
    return true;
  }

  uint8_t type_bit = 0;
  switch (contact_type) {
    case ADV_TYPE_CHAT:
      type_bit = AUTO_ADD_CHAT;
      break;
    case ADV_TYPE_REPEATER:
      type_bit = AUTO_ADD_REPEATER;
      break;
    case ADV_TYPE_ROOM:
      type_bit = AUTO_ADD_ROOM_SERVER;
      break;
    case ADV_TYPE_SENSOR:
      type_bit = AUTO_ADD_SENSOR;
      break;
    default:
      return false;  // Unknown type, don't auto-add
  }

  return (_prefs.autoadd_config & type_bit) != 0;
}

bool MyMesh::shouldOverwriteWhenFull() const {
  return (_prefs.autoadd_config & AUTO_ADD_OVERWRITE_OLDEST) != 0;
}

uint8_t MyMesh::getAutoAddMaxHops() const {
  return _prefs.autoadd_max_hops;
}

int MyMesh::getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[], size_t dest_capacity) {
  if (key_len != PUB_KEY_SIZE) return 0;
  auto* contact = lookupContactByPubKey(key, key_len);
  if (!contact) return 0;
  uint8_t i = 0;
  while (i < cacheCount && memcmp(cacheChanges[i].key, key, key_len)) ++i;
  int len;
  if (i < cacheCount) {
    len = cacheChanges[i].len;
    if (len > dest_capacity) return 0;
    memcpy(dest_buf, cacheChanges[i].bytes, len);
  } else {
    len = _store->getBlobByKey(key, key_len, dest_buf, dest_capacity);
  }
  // Disk cache indexes are prefixes. Never share a collision or an older advert.
  mesh::Packet packet;
  if (!len || !packet.readFrom(dest_buf, len) || packet.getPayloadType() != PAYLOAD_TYPE_ADVERT ||
      packet.payload_len < PUB_KEY_SIZE + 4 + SIGNATURE_SIZE ||
      memcmp(packet.payload, key, PUB_KEY_SIZE)) return 0;
  uint32_t timestamp;
  memcpy(&timestamp, packet.payload + PUB_KEY_SIZE, 4);
  return timestamp == contact->last_advert_timestamp ? len : 0;
}

void MyMesh::onContactOverwrite(const uint8_t* pub_key) {
  invalidateRoomRetry(pub_key);
  _store->markContact(pub_key);
  putBlobByKey(pub_key, PUB_KEY_SIZE, nullptr, 0);
  if (_serial && _serial->isConnected()) {
    out_frame[0] = PUSH_CODE_CONTACT_DELETED;
    memcpy(&out_frame[1], pub_key, PUB_KEY_SIZE);
    _serial->writeFrame(out_frame, 1 + PUB_KEY_SIZE);
  }
}

void MyMesh::onContactsFull() {
  if (_serial && _serial->isConnected()) {
    out_frame[0] = PUSH_CODE_CONTACTS_FULL;
    _serial->writeFrame(out_frame, 1);
  }
}

void MyMesh::onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) {
  if (_serial->isConnected()) {
    if (is_new) {
      writeContactRespFrame(PUSH_CODE_NEW_ADVERT, contact);
    } else {
      out_frame[0] = PUSH_CODE_ADVERT;
      memcpy(&out_frame[1], contact.id.pub_key, PUB_KEY_SIZE);
      _serial->writeFrame(out_frame, 1 + PUB_KEY_SIZE);
    }
  }

  // add inbound-path to mem cache
  if (path && mesh::Packet::isValidPathLen(path_len)) {  // check path is valid
    AdvertPath* p = advert_paths;
    uint32_t oldest = 0xFFFFFFFF;
    for (int i = 0; i < ADVERT_PATH_TABLE_SIZE; i++) {   // check if already in table, otherwise evict oldest
      if (memcmp(advert_paths[i].pubkey_prefix, contact.id.pub_key, sizeof(AdvertPath::pubkey_prefix)) == 0) {
        p = &advert_paths[i];   // found
        break;
      }
      if (advert_paths[i].recv_timestamp < oldest) {
        oldest = advert_paths[i].recv_timestamp;
        p = &advert_paths[i];
      }
    }

    memcpy(p->pubkey_prefix, contact.id.pub_key, sizeof(p->pubkey_prefix));
    p->recv_timestamp = getRTCClock()->getCurrentTime();
    p->path_len = mesh::Packet::copyPath(p->path, path, path_len);
  }

  if (_listener) _listener->onDiscoveredContact(contact, is_new, path_len, path);

  if (!is_new) scheduleContacts(contact.id.pub_key); // only schedule lazy write for contacts that are in contacts[]
}

void MyMesh::onContactPathUpdated(const ContactInfo &contact, bool changed) {
  out_frame[0] = PUSH_CODE_PATH_UPDATED;
  memcpy(&out_frame[1], contact.id.pub_key, PUB_KEY_SIZE);
  _serial->writeFrame(out_frame, 1 + PUB_KEY_SIZE); // NOTE: app may not be connected

  if (changed && contact.type != ADV_TYPE_NONE) scheduleContacts(contact.id.pub_key);
}

bool MyMesh::processAck(const uint8_t* data, ContactInfo*& peer) {
  if (_listener) {
    uint32_t ack_crc;
    memcpy(&ack_crc, data, 4);
    _listener->onACKRecv(ack_crc);
  }
  for (auto& entry : expected_ack_table) {
    if (consumeAck(entry, data, peer)) {
      out_frame[0] = PUSH_CODE_SEND_CONFIRMED;
      memcpy(&out_frame[1], data, 4);
      uint32_t trip_time = _ms->getMillis() - entry.msg_sent;
      memcpy(&out_frame[5], &trip_time, 4);
      _serial->writeFrame(out_frame, 9);
      return true;
    }
  }
  peer = nullptr;
  return false;
}

bool MyMesh::queueMessage(const ContactInfo &from, uint8_t txt_type, mesh::Packet *pkt,
                          uint32_t sender_timestamp, const uint8_t *extra, int extra_len, const char *text,
                          bool retained_only) {
  int i = 0;
  if (app_target_ver >= 3) {
    out_frame[i++] = RESP_CODE_CONTACT_MSG_RECV_V3;
    out_frame[i++] = (int8_t)(pkt->getSNR() * 4);
    out_frame[i++] = 0; // reserved1
    out_frame[i++] = 0; // reserved2
  } else {
    out_frame[i++] = RESP_CODE_CONTACT_MSG_RECV;
  }
  const int sender_offset = i;
  memcpy(&out_frame[i], from.id.pub_key, 6);
  i += 6; // just 6-byte prefix
  out_frame[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;
  const int message_offset = i;
  out_frame[i++] = txt_type;
  memcpy(&out_frame[i], &sender_timestamp, 4);
  i += 4;
  if (extra_len > 0) {
    memcpy(&out_frame[i], extra, extra_len);
    i += extra_len;
  }
  int tlen = strlen(text);
  if (i + tlen > MAX_FRAME_SIZE) {
    if (retained_only) return false;
    tlen = MAX_FRAME_SIZE - i;
  }
  memcpy(&out_frame[i], text, tlen);
  i += tlen;

  bool duplicate = false;
  if (txt_type == TXT_TYPE_PLAIN || txt_type == TXT_TYPE_SIGNED_PLAIN) {
    // SNR and route can change on a retry. Match the sender and message fields.
    const int message_len = i - message_offset;
    for (int j = 0; j < offline_queue_len; ++j) {
      const auto& queued = offline_queue[j];
      if (queued.staleRoom) continue;
      const auto code = queued.buf[0];
      if (code != RESP_CODE_CONTACT_MSG_RECV && code != RESP_CODE_CONTACT_MSG_RECV_V3) continue;
      const int queued_sender = code == RESP_CODE_CONTACT_MSG_RECV_V3 ? 4 : 1;
      const int queued_message = queued_sender + 7;  // Skip the sender prefix and path length.
      if (queued.len - queued_message == message_len &&
          memcmp(&queued.buf[queued_sender], &out_frame[sender_offset], 6) == 0 &&
          memcmp(&queued.buf[queued_message], &out_frame[message_offset], message_len) == 0) {
        duplicate = true;
        break;
      }
    }
  }
  if (retained_only) return duplicate;
  if (!duplicate && !addToOfflineQueue(out_frame, i)) return false;

  if (_serial->isConnected()) {
    uint8_t frame[1];
    frame[0] = PUSH_CODE_MSG_WAITING; // send push 'tickle'
    _serial->writeFrame(frame, 1);
  }

  if (_listener && !duplicate) {
    _listener->onMessageRecv(pkt, from, txt_type, sender_timestamp, text);
    _listener->onQueueSizeChanged(offline_queue_len);
  }
  return true;
}

bool MyMesh::retryDuplicatePeerText() const {
  return room_retry_armed && _serial->isConnected() &&
         _serialGeneration == _serial->connectionGeneration();
}

bool MyMesh::claimSignedPostRetry(const ContactInfo& from, mesh::Packet* packet, uint32_t timestamp,
                                  const uint8_t* author, const char* text) {
  if (!retryDuplicatePeerText() || !room_retry_peer.matches(from.id) ||
      uniqueInboxRoom(from.id.pub_key, true) != &from ||
      !queueMessage(from, TXT_TYPE_SIGNED_PLAIN, packet, timestamp, author, 4, text, true)) return false;
  room_retry_armed = false;
  return true;
}

void MyMesh::invalidateRoomRetry(const uint8_t* key) {
  if (!key || room_retry_peer.matches(key)) room_retry_armed = false;
  for (int i = 0; i < offline_queue_len; ++i) {
    auto& message = offline_queue[i];
    if (!message.isSignedPost()) continue;
    const int sender = message.buf[0] == RESP_CODE_CONTACT_MSG_RECV_V3 ? 4 : 1;
    if (!key || memcmp(&message.buf[sender], key, 6) == 0) message.staleRoom = true;
  }
}

void MyMesh::armRoomRetry(const ContactInfo& contact) {
  room_retry_armed = contact.type == ADV_TYPE_ROOM && room_retry_peer.matches(contact.id);
}

bool MyMesh::filterRecvFloodPacket(mesh::Packet* packet) {

  //    if unknown, fallback to finding Region from transport_codes[0], the 'scope' used by Sender
  return false;
}

bool MyMesh::allowPacketForward(const mesh::Packet* packet) {
  return _prefs.isRepeatEn();
}

void MyMesh::sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis) {
  if (scope.isNull()) {
    sendFlood(pkt, delay_millis, _prefs.path_hash_mode + 1);
  } else {
    uint16_t codes[2];
    codes[0] = scope.calcTransportCode(pkt);
    codes[1] = 0;
    sendFlood(pkt, codes, delay_millis, _prefs.path_hash_mode + 1);
  }
}

void MyMesh::sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis) {

  if (send_unscoped) {
    sendFlood(pkt, delay_millis, _prefs.path_hash_mode + 1);  // app has explicitly requested un-scoped
  } else {
    TransportKey default_scope;
    memcpy(&default_scope.key, _prefs.default_scope_key, sizeof(default_scope.key));

    auto scope = send_scope.isNull() ? &default_scope : &send_scope;
    sendFloodScoped(*scope, pkt, delay_millis);
  }
}
void MyMesh::sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis) {

  if (send_unscoped) {
    sendFlood(pkt, delay_millis, _prefs.path_hash_mode + 1);  // app has explicitly requested un-scoped
  } else {
    TransportKey default_scope;
    memcpy(&default_scope.key, _prefs.default_scope_key, sizeof(default_scope.key));

    auto scope = send_scope.isNull() ? &default_scope : &send_scope;
    sendFloodScoped(*scope, pkt, delay_millis);
  }
}

void MyMesh::onContactHeard(const ContactInfo& from, bool syncChanged) {
  if (from.type == ADV_TYPE_NONE) return;
  if (syncChanged) scheduleContacts(from.id.pub_key);
  else _store->markContact(from.id.pub_key);
}

bool MyMesh::onMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                           const char *text) {
  return queueMessage(from, TXT_TYPE_PLAIN, pkt, sender_timestamp, NULL, 0, text);
}

void MyMesh::onCommandDataRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp, const char *text) {
  queueMessage(from, TXT_TYPE_CLI_DATA, pkt, sender_timestamp, NULL, 0, text);
}

void MyMesh::onCLICommandRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                               const char *text, char* reply) {
  if (from.isRemoteCLIAllowed()) {
    if (!handleCommand(text, sender_timestamp, reply)) {
      strcat(reply, "Unknown command");   // reply may have cmd prefix from 'text'
    }
  } else {
    queueMessage(from, TXT_TYPE_CLI_COMMAND, pkt, sender_timestamp, NULL, 0, text);
  }
}

bool MyMesh::onSignedMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                                 const uint8_t *sender_prefix, const char *text) {
  return queueMessage(from, TXT_TYPE_SIGNED_PLAIN, pkt, sender_timestamp, sender_prefix, 4, text);
}

void MyMesh::onChannelMessageRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint32_t timestamp,
                                  const char *text) {
  int i = 0;
  if (app_target_ver >= 3) {
    out_frame[i++] = RESP_CODE_CHANNEL_MSG_RECV_V3;
    out_frame[i++] = (int8_t)(pkt->getSNR() * 4);
    out_frame[i++] = 0; // reserved1
    out_frame[i++] = 0; // reserved2
  } else {
    out_frame[i++] = RESP_CODE_CHANNEL_MSG_RECV;
  }

  uint8_t channel_idx = findChannelIdx(channel);
  out_frame[i++] = channel_idx;
  uint8_t path_len = out_frame[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;

  out_frame[i++] = TXT_TYPE_PLAIN;
  memcpy(&out_frame[i], &timestamp, 4);
  i += 4;
  int tlen = strlen(text);
  if (i + tlen > MAX_FRAME_SIZE) {
    tlen = MAX_FRAME_SIZE - i;
  }
  memcpy(&out_frame[i], text, tlen);
  i += tlen;
  addToOfflineQueue(out_frame, i);

  if (_serial->isConnected()) {
    uint8_t frame[1];
    frame[0] = PUSH_CODE_MSG_WAITING; // send push 'tickle'
    _serial->writeFrame(frame, 1);
  }
  if (_listener) {
    // Get the channel name from the channel index
    ChannelDetails channel_details;
    if (!getChannel(channel_idx, channel_details)) {
      strcpy(channel_details.name, "Unknown");
    }
    _listener->onChannelMessageRecv(pkt, channel_details, text);
    _listener->onQueueSizeChanged(offline_queue_len);
  }
}

void MyMesh::onChannelDataRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint16_t data_type,
                               const uint8_t *data, size_t data_len) {
  if (data_len > MAX_CHANNEL_DATA_LENGTH) {
    MESH_DEBUG_PRINTLN("onChannelDataRecv: dropping payload_len=%d exceeds frame limit=%d",
                       (uint32_t)data_len, (uint32_t)MAX_CHANNEL_DATA_LENGTH);
    return;
  }

  int i = 0;
  out_frame[i++] = RESP_CODE_CHANNEL_DATA_RECV;
  out_frame[i++] = (int8_t)(pkt->getSNR() * 4);
  out_frame[i++] = 0; // reserved1
  out_frame[i++] = 0; // reserved2

  uint8_t channel_idx = findChannelIdx(channel);
  out_frame[i++] = channel_idx;
  out_frame[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;
  out_frame[i++] = (uint8_t)(data_type & 0xFF);
  out_frame[i++] = (uint8_t)(data_type >> 8);
  out_frame[i++] = (uint8_t)data_len;

  int copy_len = (int)data_len;
  if (copy_len > 0) {
    memcpy(&out_frame[i], data, copy_len);
    i += copy_len;
  }
  addToOfflineQueue(out_frame, i);

  if (_serial->isConnected()) {
    uint8_t frame[1];
    frame[0] = PUSH_CODE_MSG_WAITING; // send push 'tickle'
    _serial->writeFrame(frame, 1);
  }
  if (_listener) {
    _listener->onChannelDataRecv(pkt, channel, data_type, data, data_len);
  }
}

uint8_t MyMesh::onContactRequest(const ContactInfo &contact, uint32_t sender_timestamp, const uint8_t *data,
                                 uint8_t len, uint8_t *reply) {
  if (data[0] == REQ_TYPE_GET_TELEMETRY_DATA) {
    uint8_t permissions = 0;
    uint8_t cp = contact.flags >> 1; // LSB used as 'favourite' bit (so only use upper bits)

    if (_prefs.telemetry_mode_base == TELEM_MODE_ALLOW_ALL) {
      permissions = TELEM_PERM_BASE;
    } else if (_prefs.telemetry_mode_base == TELEM_MODE_ALLOW_FLAGS) {
      permissions = cp & TELEM_PERM_BASE;
    }

    if (_prefs.telemetry_mode_loc == TELEM_MODE_ALLOW_ALL) {
      permissions |= TELEM_PERM_LOCATION;
    } else if (_prefs.telemetry_mode_loc == TELEM_MODE_ALLOW_FLAGS) {
      permissions |= cp & TELEM_PERM_LOCATION;
    }

    if (_prefs.telemetry_mode_env == TELEM_MODE_ALLOW_ALL) {
      permissions |= TELEM_PERM_ENVIRONMENT;
    } else if (_prefs.telemetry_mode_env == TELEM_MODE_ALLOW_FLAGS) {
      permissions |= cp & TELEM_PERM_ENVIRONMENT;
    }

    uint8_t perm_mask = ~(data[1]);    // NEW: first reserved byte (of 4), is now inverse mask to apply to permissions
    permissions &= perm_mask;

    if (permissions & TELEM_PERM_BASE) { // only respond if base permission bit is set
      telemetry.reset();
      telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
      // query other sensors -- target specific
      sensors.querySensors(permissions, telemetry);

      float temperature = board.getMCUTemperature();
      if (settings::isFinite(temperature)) {
        telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature); // Built-in MCU Temperature
      }

      memcpy(reply, &sender_timestamp,
             4); // reflect sender_timestamp back in response packet (kind of like a 'tag')

      uint8_t tlen = telemetry.getSize();
      memcpy(&reply[4], telemetry.getBuffer(), tlen);
      return 4 + tlen;
    }
  } else if (_listener) {
    return _listener->onUnhandledRequest(contact, sender_timestamp, data, len, reply);
  }
  return 0; // unknown
}

void MyMesh::onContactResponse(const ContactInfo &contact, const uint8_t *data, uint8_t len) {
  if (len < 4) return;
  uint32_t tag;
  memcpy(&tag, data, 4);

  if (pending_login && memcmp(&pending_login, contact.id.pub_key, 4) == 0) { // check for login response
    // yes, is response to pending sendLogin()
    if (len < 6 || (data[4] == RESP_SERVER_LOGIN_OK && len < 13)) return;
    pending_login = 0;

    int i = 0;
    if (memcmp(&data[4], "OK", 2) == 0) { // legacy Repeater login OK response
      out_frame[i++] = PUSH_CODE_LOGIN_SUCCESS;
      out_frame[i++] = 0; // legacy: is_admin = false
      memcpy(&out_frame[i], contact.id.pub_key, 6);
      i += 6;                                     // pub_key_prefix
    } else if (data[4] == RESP_SERVER_LOGIN_OK) { // new login response
      armRoomRetry(contact);
      if (data[5]) startConnection(contact);
      out_frame[i++] = PUSH_CODE_LOGIN_SUCCESS;
      out_frame[i++] = data[6]; // permissions (eg. is_admin)
      memcpy(&out_frame[i], contact.id.pub_key, 6);
      i += 6; // pub_key_prefix
      memcpy(&out_frame[i], &tag, 4);
      i += 4; // NEW: include server timestamp
      out_frame[i++] = data[7]; // NEW (v7): ACL permissions
      out_frame[i++] = data[12]; // FIRMWARE_VER_LEVEL
    } else {
      out_frame[i++] = PUSH_CODE_LOGIN_FAIL;
      out_frame[i++] = 0; // reserved
      memcpy(&out_frame[i], contact.id.pub_key, 6);
      i += 6; // pub_key_prefix
    }
    _serial->writeFrame(out_frame, i);
  } else if (len > 4 && // check for status response
             pending_status &&
             memcmp(&pending_status, contact.id.pub_key, 4) == 0 // legacy matching scheme

  ) {
    if (len > MAX_FRAME_SIZE - 4) return;
    pending_status = 0;

    int i = 0;
    out_frame[i++] = PUSH_CODE_STATUS_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], contact.id.pub_key, 6);
    i += 6; // pub_key_prefix
    memcpy(&out_frame[i], &data[4], len - 4);
    i += (len - 4);
    _serial->writeFrame(out_frame, i);
  } else if (len > 4 && tag == pending_telemetry) {  // check for matching response tag
    if (len > MAX_FRAME_SIZE - 4) return;
    pending_telemetry = 0;

    int i = 0;
    out_frame[i++] = PUSH_CODE_TELEMETRY_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], contact.id.pub_key, 6);
    i += 6; // pub_key_prefix
    memcpy(&out_frame[i], &data[4], len - 4);
    i += (len - 4);
    _serial->writeFrame(out_frame, i);
  } else if (len > 4 && tag == pending_req) {  // check for matching response tag
    // Only the text reply has unambiguous zero padding after the owner field.
    if (pending_owner) {
      while (len > MAX_FRAME_SIZE - 2 && data[len - 1] == 0) --len;
    }
    if (len > MAX_FRAME_SIZE - 2) return;
    pending_owner = false;
    pending_req = 0;

    int i = 0;
    out_frame[i++] = PUSH_CODE_BINARY_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], &tag, 4);   // app needs to match this to RESP_CODE_SENT.tag
    i += 4;
    memcpy(&out_frame[i], &data[4], len - 4);
    i += (len - 4);
    _serial->writeFrame(out_frame, i);
  } else {
    bool handled;
    if (_listener && len > 4) {
      handled = _listener->onUnhandledResponse(contact, tag, &data[4], len - 4);
    } else {
      handled = false;
    }
    if (!handled) {   // let the app know about unknown/unhandled responses (eg. push telemetry packets)
      if (len > MAX_FRAME_SIZE - 2) return;
      int i = 0;
      out_frame[i++] = PUSH_CODE_BINARY_RESPONSE;
      out_frame[i++] = 0; // reserved
      memcpy(&out_frame[i], data, len);
      i += len;
      _serial->writeFrame(out_frame, i);
    }
  }
}

bool MyMesh::onContactPathRecv(ContactInfo& contact, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path, uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) {
  if (extra_type == PAYLOAD_TYPE_RESPONSE && extra_len > 4) {
    uint32_t tag;
    memcpy(&tag, extra, 4);

    if (tag == pending_discovery) {  // check for matching response tag)
      pending_discovery = 0;

      if (!mesh::Packet::isValidPathLen(in_path_len) || !mesh::Packet::isValidPathLen(out_path_len)) {
        MESH_DEBUG_PRINTLN("onContactPathRecv, invalid path sizes: %d, %d", in_path_len, out_path_len);
      } else {
        int i = 0;
        out_frame[i++] = PUSH_CODE_PATH_DISCOVERY_RESPONSE;
        out_frame[i++] = 0; // reserved
        memcpy(&out_frame[i], contact.id.pub_key, 6);
        i += 6; // pub_key_prefix
        out_frame[i++] = out_path_len;
        i += mesh::Packet::writePath(&out_frame[i], out_path, out_path_len);
        out_frame[i++] = in_path_len;
        i += mesh::Packet::writePath(&out_frame[i], in_path, in_path_len);
        // NOTE: telemetry data in 'extra' is discarded at present

        _serial->writeFrame(out_frame, i);
      }
      return false;  // DON'T send reciprocal path!
    }
  }
  // let base class handle received path and data
  return BaseChatMesh::onContactPathRecv(contact, in_path, in_path_len, out_path, out_path_len, extra_type, extra, extra_len);
}

void MyMesh::onControlDataRecv(mesh::Packet *packet) {
  if (packet->payload_len + 4 > sizeof(out_frame)) {
    MESH_DEBUG_PRINTLN("onControlDataRecv(), payload_len too long: %d", packet->payload_len);
    return;
  }
  int i = 0;
  out_frame[i++] = PUSH_CODE_CONTROL_DATA;
  out_frame[i++] = (int8_t)(_radio->getLastSNR() * 4);
  out_frame[i++] = (int8_t)(_radio->getLastRSSI());
  out_frame[i++] = packet->path_len;
  memcpy(&out_frame[i], packet->payload, packet->payload_len);
  i += packet->payload_len;

  if (_serial->isConnected()) {
    _serial->writeFrame(out_frame, i);
  } else {
    MESH_DEBUG_PRINTLN("onControlDataRecv(), data received while app offline");
  }

  if (_listener) _listener->onControlDataRecv(packet);
}

void MyMesh::onRawDataRecv(mesh::Packet *packet) {
  if (packet->payload_len + 4 > sizeof(out_frame)) {
    MESH_DEBUG_PRINTLN("onRawDataRecv(), payload_len too long: %d", packet->payload_len);
    return;
  }
  int i = 0;
  out_frame[i++] = PUSH_CODE_RAW_DATA;
  out_frame[i++] = (int8_t)(_radio->getLastSNR() * 4);
  out_frame[i++] = (int8_t)(_radio->getLastRSSI());
  out_frame[i++] = 0xFF; // reserved (possibly path_len in future)
  memcpy(&out_frame[i], packet->payload, packet->payload_len);
  i += packet->payload_len;

  if (_serial->isConnected()) {
    _serial->writeFrame(out_frame, i);
  } else {
    MESH_DEBUG_PRINTLN("onRawDataRecv(), data received while app offline");
  }
  if (_listener) {
    _listener->onRawDataRecv(packet);
  }
}

void MyMesh::onTraceRecv(mesh::Packet *packet, uint32_t tag, uint32_t auth_code, uint8_t flags,
                         const uint8_t *path_snrs, const uint8_t *path_hashes, uint8_t path_len) {
  uint8_t path_sz = flags & 0x03;  // NEW v1.11+
  if (12 + path_len + (path_len >> path_sz) + 1 > sizeof(out_frame)) {
    MESH_DEBUG_PRINTLN("onTraceRecv(), path_len is too long: %d", (uint32_t)path_len);
    return;
  }
  int i = 0;
  out_frame[i++] = PUSH_CODE_TRACE_DATA;
  out_frame[i++] = 0; // reserved
  out_frame[i++] = path_len;
  out_frame[i++] = flags;
  memcpy(&out_frame[i], &tag, 4);
  i += 4;
  memcpy(&out_frame[i], &auth_code, 4);
  i += 4;
  memcpy(&out_frame[i], path_hashes, path_len);
  i += path_len;

  memcpy(&out_frame[i], path_snrs, path_len >> path_sz);
  i += path_len >> path_sz;
  out_frame[i++] = (int8_t)(packet->getSNR() * 4); // extra/final SNR (to this node)

  if (_serial->isConnected()) {
    _serial->writeFrame(out_frame, i);
  } else {
    MESH_DEBUG_PRINTLN("onTraceRecv(), data received while app offline");
  }
  if (_listener) {
    _listener->onTraceRecv(packet, tag, auth_code, flags, path_snrs, path_hashes, path_len);
  }
}

uint32_t MyMesh::calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const {
  return SEND_TIMEOUT_BASE_MILLIS + (FLOOD_SEND_TIMEOUT_FACTOR * pkt_airtime_millis);
}
uint32_t MyMesh::calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const {
  uint8_t path_hash_count = path_len & 63;
  return SEND_TIMEOUT_BASE_MILLIS +
         ((pkt_airtime_millis * DIRECT_SEND_PERHOP_FACTOR + DIRECT_SEND_PERHOP_EXTRA_MILLIS) *
          (path_hash_count + 1));
}

void MyMesh::onSendTimeout() {}

MyMesh::MyMesh(mesh::Radio &radio, mesh::RNG &rng, mesh::RTCClock &rtc, SimpleMeshTables &tables, DataStore& store)
    : BaseChatMesh(radio, *new ArduinoMillis(), rng, rtc, *new StaticPoolPacketManager(16), tables),
      _serial(NULL), telemetry(MAX_PACKET_PAYLOAD - 4), _store(&store), _listener(NULL), _iter(0) {
  _iter_started = false;
  _cli_rescue = false;
  cli_command[0] = 0;
  offline_queue_len = 0;
  app_target_ver = 0;
  clearPendingReqs();
  next_ack_idx = 0;
  sign_data = NULL;
  dirty_contacts_expiry = 0;
  memset(advert_paths, 0, sizeof(advert_paths));
  memset(send_scope.key, 0, sizeof(send_scope.key));
  send_unscoped = false;

  // defaults
  _prefs.airtime_factor = 1.0;
  _prefs.tx_delay_factor = 0.5f;
  _prefs.direct_tx_delay_factor = 0.2f;
  strcpy(_prefs.node_name, "NONAME");
  _prefs.freq = LORA_FREQ;
  _prefs.sf = LORA_SF;
  _prefs.bw = LORA_BW;
  _prefs.cr = LORA_CR;
  _prefs.tx_power_dbm = LORA_TX_POWER;
  _prefs.gps_enabled = 0;       // GPS disabled by default
  _prefs.gps_interval = 0;      // Use the default update interval.
  _prefs.setRepeatEn(false);
#if defined(USE_SX1262) || defined(USE_SX1268)
#ifdef SX126X_RX_BOOSTED_GAIN
  _prefs.rx_boosted_gain = SX126X_RX_BOOSTED_GAIN;
#else
  _prefs.rx_boosted_gain = 1; // enabled by default
#endif
#endif
}

void MyMesh::begin() {
  if (!_store->loadMainIdentity(self_id)) {
    file_snapshot::storageError();
  }

#ifdef ADVERT_NAME
  strcpy(_prefs.node_name, ADVERT_NAME);
#else
  // use hex of first 4 bytes of identity public key as default node name
  char pub_key_hex[10];
  mesh::Utils::toHex(pub_key_hex, self_id.pub_key, 4);
  strcpy(_prefs.node_name, pub_key_hex);
#endif

  // if build provides default-scope, init with that
#ifdef DEFAULT_FLOOD_SCOPE_NAME
  strcpy(_prefs.default_scope_name, DEFAULT_FLOOD_SCOPE_NAME);
  {
    TransportKeyStore temp;
    TransportKey key;
    temp.getAutoKeyFor(0, "#" DEFAULT_FLOOD_SCOPE_NAME, key);
    memcpy(_prefs.default_scope_key, key.key, sizeof(key.key));
  }
#endif

  // load persisted prefs
  const bool restoreTx = _store->loadPrefs(_prefs);
  if (!identity_backup::loadAdmin(_store->getPrimaryFS(), _prefs.password, _prefs.meshLogin)) {
    file_snapshot::storageError();
  }
  BaseChatMesh::begin();
  sensors.node_lat = _prefs.node_lat;
  sensors.node_lon = _prefs.node_lon;

  // sanitise bad pref values
  _prefs.tx_delay_factor = constrain(_prefs.tx_delay_factor, 0, 2.0f);
  _prefs.direct_tx_delay_factor = constrain(_prefs.direct_tx_delay_factor, 0, 2.0f);
  _prefs.gps_enabled = constrain(_prefs.gps_enabled, 0, 1);  // Ensure boolean 0 or 1
  _prefs.gps_interval = constrain(_prefs.gps_interval, 0, 86400);  // Max 24 hours

  _active_ble_pin = _prefs.ble_pin;

  resetContacts();
  _store->loadContacts(this);
  bootstrapRTCfromContacts();
  addChannel("Public", PUBLIC_GROUP_PSK); // pre-configure public channel
  _store->loadChannels(this);

  radio_driver.configure(LoRaProfile::from(_prefs), restoreTx);
  if (!radio_driver.setRxBoostedGainMode(_prefs.rx_boosted_gain)) {
    Serial.println("Error: could not apply saved RX gain");
  }

  MESH_DEBUG_PRINTLN("RX Boosted Gain Mode: %s",
                     radio_driver.getRxBoostedGainMode() ? "Enabled" : "Disabled");
}

const char *MyMesh::getNodeName() {
  return _prefs.node_name;
}
NodePrefs *MyMesh::getNodePrefs() {
  return &_prefs;
}
uint32_t MyMesh::getBLEPin() {
  return _active_ble_pin;
}
void MyMesh::setBLEPin(uint32_t active_pin) {
  _active_ble_pin = active_pin;
}

/// Allowed frequency interval for client radio settings.
struct FreqRange {
  uint32_t lower_freq, upper_freq;
};

static FreqRange repeat_freq_ranges[] = {
  #ifdef ALLOWED_REPEAT_FREQ_RANGE
  ALLOWED_REPEAT_FREQ_RANGE
  #else
  { 433000, 433000 },
  { 869495, 869495 },
  { 918000, 918000 }
  #endif
};

bool MyMesh::isValidClientRepeatFreq(uint32_t f) const {
  for (int i = 0; i < sizeof(repeat_freq_ranges)/sizeof(repeat_freq_ranges[0]); i++) {
    auto r = &repeat_freq_ranges[i];
    if (f >= r->lower_freq && f <= r->upper_freq) return true;
  }
  return false;
}

void MyMesh::startInterface(MultiSerialInterface& serial) {
  _serial = &serial;
#if defined(ETHERNET_ENABLED) || defined(ENABLE_WIFI_INTERFACE)
  serial.setNetworkEnabled(tcpEnabled());
#endif
  serial.enable();
}

void MyMesh::reportRadioApply(bool accepted, bool wasGranted) {
  if ((accepted || wasGranted) && !savePrefsChecked()) {
    radio_driver.disableTx();
    writeErrFrame(ERR_CODE_FILE_IO_ERROR);
  } else if (accepted) {
    writeOKFrame();
  } else {
    radio_driver.disableTx();
    writeErrFrame(ERR_CODE_BAD_STATE);
  }
}

void MyMesh::handleCmdFrame(size_t len) {
  if (len == 0 || len > MAX_FRAME_SIZE) return;
  if (!_radio->txAllowed()) {
    switch (cmd_frame[0]) {
      case CMD_SEND_TELEMETRY_REQ:
        if (len == 4) break;  // local sensor query
        // fall through
      case CMD_SEND_TXT_MSG:
      case CMD_SEND_CHANNEL_TXT_MSG:
      case CMD_SEND_CHANNEL_DATA:
      case CMD_SEND_SELF_ADVERT:
      case CMD_SHARE_CONTACT:
      case CMD_SEND_RAW_DATA:
      case CMD_SEND_LOGIN:
      case CMD_SEND_ANON_REQ:
      case CMD_SEND_STATUS_REQ:
      case CMD_SEND_PATH_DISCOVERY_REQ:
      case CMD_SEND_BINARY_REQ:
      case CMD_SEND_TRACE_PATH:
      case CMD_SEND_CONTROL_DATA:
      case CMD_SEND_RAW_PACKET:
        writeErrFrame(ERR_CODE_BAD_STATE);
        return;
    }
  }
  if (cmd_frame[0] == CMD_DEVICE_QUERY && len >= 2) { // sent when app establishes connection
    app_target_ver = cmd_frame[1];                    // which version of protocol does app understand

    int i = 0;
    out_frame[i++] = RESP_CODE_DEVICE_INFO;
    out_frame[i++] = FIRMWARE_VER_CODE;
    out_frame[i++] = MAX_CONTACTS / 2;   // v3+
    out_frame[i++] = MAX_GROUP_CHANNELS; // v3+
    const InterfaceType type = _serial->activeType();
    const uint32_t pin = (type == InterfaceType::Bluetooth || type == InterfaceType::USB) ? _prefs.ble_pin : 0;
    memcpy(&out_frame[i], &pin, 4);
    i += 4;
    memset(&out_frame[i], 0, 12);
    strcpy((char *)&out_frame[i], FIRMWARE_BUILD_DATE);
    i += 12;
    StrHelper::strzcpy((char *)&out_frame[i], board.getManufacturerName(), 40);
    i += 40;
    StrHelper::strzcpy((char *)&out_frame[i], FIRMWARE_VERSION, 20);
    i += 20;
    out_frame[i++] = _prefs.isRepeatEn() ? 1 : 0;   // v9+
    out_frame[i++] = _prefs.path_hash_mode;  // v10+
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_APP_START &&
             len >= 8) { // sent when app establishes connection, respond with node ID
    //  cmd_frame[1..7]  reserved future
    char *app_name = (char *)&cmd_frame[8];
    cmd_frame[len] = 0; // make app_name null terminated
    MESH_DEBUG_PRINTLN("App %s connected", app_name);

    _iter_started = false; // stop any left-over ContactsIterator
    int i = 0;
    out_frame[i++] = RESP_CODE_SELF_INFO;
    out_frame[i++] = ADV_TYPE_CHAT;
    out_frame[i++] = _prefs.tx_power_dbm;
    out_frame[i++] = MAX_LORA_TX_POWER;
    memcpy(&out_frame[i], self_id.pub_key, PUB_KEY_SIZE);
    i += PUB_KEY_SIZE;

    int32_t lat, lon;
    lat = (sensors.node_lat * 1000000.0);
    lon = (sensors.node_lon * 1000000.0);
    memcpy(&out_frame[i], &lat, 4);
    i += 4;
    memcpy(&out_frame[i], &lon, 4);
    i += 4;
    out_frame[i++] = _prefs.multi_acks; // new v7+
    out_frame[i++] = _prefs.advert_loc_policy;
    out_frame[i++] = (_prefs.telemetry_mode_env << 4) | (_prefs.telemetry_mode_loc << 2) |
                     (_prefs.telemetry_mode_base); // v5+
    out_frame[i++] = _prefs.manual_add_contacts;

    uint32_t freq = lroundf(_prefs.freq * 1000);
    memcpy(&out_frame[i], &freq, 4);
    i += 4;
    uint32_t bw = _prefs.bw * 1000;
    memcpy(&out_frame[i], &bw, 4);
    i += 4;
    out_frame[i++] = _prefs.sf;
    out_frame[i++] = _prefs.cr;

    int tlen = strlen(_prefs.node_name);
    memcpy(&out_frame[i], _prefs.node_name, tlen);
    i += tlen;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_RUN_CLI_COMMAND && len >= 3) { // V14+
    int i = 1;
    char *text = (char *)&cmd_frame[i];
    int tlen = len - i;
    text[tlen] = 0; // ensure null

    reply_buf[0] = 0;
    if (!handleCommand(text, 0, reply_buf, _serial->activeType() == InterfaceType::USB && strlen(text) == size_t(tlen))) {
      strcat(reply_buf, "Unknown command");   // reply_buf may have cmd prefix from 'text'
    }
    out_frame[0] = RESP_CODE_CLI_REPLY;
    int rlen = strlen(reply_buf);
    memcpy(&out_frame[1], reply_buf, rlen);
    if (identityRestored) _serial->writeFinalUsbFrame(out_frame, 1 + rlen);
    else _serial->writeFrame(out_frame, 1 + rlen);
    IdentityStore::clearBytes(text, tlen);
    IdentityStore::clearBytes(reply_buf, rlen);
    IdentityStore::clearBytes(out_frame + 1, rlen);
  } else if (cmd_frame[0] == CMD_SEND_TXT_MSG && len >= 14) {
    int i = 1;
    uint8_t txt_type = cmd_frame[i++];
    uint8_t attempt = cmd_frame[i++];
    uint32_t msg_timestamp;
    memcpy(&msg_timestamp, &cmd_frame[i], 4);
    i += 4;
    uint8_t *pub_key_prefix = &cmd_frame[i];
    i += 6;
    ContactInfo *recipient = lookupContactByPubKey(pub_key_prefix, 6);
    if (recipient && (txt_type == TXT_TYPE_PLAIN || txt_type == TXT_TYPE_CLI_DATA || txt_type == TXT_TYPE_CLI_COMMAND)) {
      char *text = (char *)&cmd_frame[i];
      int tlen = len - i;
      uint32_t est_timeout;
      text[tlen] = 0; // ensure null
      int result;
      uint32_t expected_ack;
      uint32_t post_id = 0, post_timestamp = 0;
      if (txt_type == TXT_TYPE_CLI_DATA || txt_type == TXT_TYPE_CLI_COMMAND) {
        msg_timestamp = getRTCClock()->getCurrentTimeUnique(); // Use node's RTC instead of app timestamp to avoid tripping replay protection
        result = sendCommandData(*recipient, msg_timestamp, attempt, txt_type, text, est_timeout);
        expected_ack = 0; // no Ack expected
      } else {
        if (recipient->type == ADV_TYPE_ROOM) {
          if (tlen > MAX_POST_TEXT_LEN || strlen(text) != size_t(tlen)) {
            writeErrFrame(ERR_CODE_ILLEGAL_ARG);
            return;
          }
          // Login and new posts share one clock. Retries must keep the first post's time.
          mesh::Utils::sha256((uint8_t*)&post_id, sizeof(post_id), &cmd_frame[3], 4, &cmd_frame[i], tlen);
          if (attempt == 0) {
            msg_timestamp = getRTCClock()->getCurrentTimeUnique();
          } else {
            for (const auto& entry : expected_ack_table) {
              if (entry.room_post_id == post_id && entry.peer.matches(recipient->id) &&
                  entry.room_timestamp > post_timestamp) post_timestamp = entry.room_timestamp;
            }
            if (post_timestamp) msg_timestamp = post_timestamp;
          }
          post_timestamp = msg_timestamp;
        }
        result = sendMessage(*recipient, msg_timestamp, attempt, text, expected_ack, est_timeout);
      }

      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        if (txt_type == TXT_TYPE_PLAIN) {
          expected_ack_table[next_ack_idx] = {uint32_t(_ms->getMillis()), expected_ack, recipient->id, true,
                                              post_id, post_timestamp};
          next_ack_idx = (next_ack_idx + 1) % EXPECTED_ACK_TABLE_SIZE;
        }

        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &expected_ack, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(recipient == NULL
                        ? ERR_CODE_NOT_FOUND
                        : ERR_CODE_UNSUPPORTED_CMD); // unknown recipient, or unsupported TXT_TYPE_*
    }
  } else if (cmd_frame[0] == CMD_SEND_CHANNEL_TXT_MSG && len >= 7) { // send GroupChannel text msg
    // Seven bytes cover code, type, channel and timestamp. Text may be empty.
    // Without this the text length below is computed as len - 7 and turns negative.
    int i = 1;
    uint8_t txt_type = cmd_frame[i++]; // should be TXT_TYPE_PLAIN
    uint8_t channel_idx = cmd_frame[i++];
    uint32_t msg_timestamp;
    memcpy(&msg_timestamp, &cmd_frame[i], 4);
    i += 4;
    const char *text = (char *)&cmd_frame[i];

    if (txt_type != TXT_TYPE_PLAIN) {
      writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
    } else {
      ChannelDetails channel;
      bool success = getChannel(channel_idx, channel);
      if (success && sendGroupMessage(msg_timestamp, channel.channel, _prefs.node_name, text, len - i)) {
        writeOKFrame();
      } else {
        writeErrFrame(ERR_CODE_NOT_FOUND); // bad channel_idx
      }
    }
  } else if (cmd_frame[0] == CMD_SEND_CHANNEL_DATA) { // send GroupChannel datagram
    // Command, channel, packed path length and two data type bytes.
    constexpr size_t fixed_size = 5;
    if (len < fixed_size) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    const uint8_t channel_idx = cmd_frame[1];
    const uint8_t path_len = cmd_frame[2];
    const bool flood = path_len == OUT_PATH_UNKNOWN;

    if (!flood && !mesh::Packet::isValidPathLen(path_len)) {
      MESH_DEBUG_PRINTLN("CMD_SEND_CHANNEL_DATA invalid path size: %d", path_len);
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }

    const size_t path_bytes = flood ? 0 : mesh::Packet::getPathByteLen(path_len);
    if (path_bytes > len - fixed_size) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }

    uint8_t* path = &cmd_frame[3];
    const uint8_t* data_type_bytes = path + path_bytes;
    const uint16_t data_type = data_type_bytes[0] | (static_cast<uint16_t>(data_type_bytes[1]) << 8);
    const uint8_t* payload = data_type_bytes + 2;
    const int payload_len = static_cast<int>(len - fixed_size - path_bytes);

    ChannelDetails channel;
    if (!getChannel(channel_idx, channel)) {
      writeErrFrame(ERR_CODE_NOT_FOUND); // bad channel_idx
    } else if (data_type == DATA_TYPE_RESERVED) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else if (payload_len > MAX_GROUP_DATA_LENGTH) {
      MESH_DEBUG_PRINTLN("CMD_SEND_CHANNEL_DATA payload too long: %d > %d", payload_len, MAX_GROUP_DATA_LENGTH);
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else if (sendGroupData(channel.channel, path, path_len, data_type, payload, payload_len)) {
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else if (cmd_frame[0] == CMD_GET_CONTACTS) { // get Contact list
    if (_iter_started) {
      writeErrFrame(ERR_CODE_BAD_STATE); // iterator is currently busy
    } else {
      _iter_started_at = getRTCClock()->getCurrentTime();
      if (len >= 5) { // has optional 'since' param
        memcpy(&_iter_filter_since, &cmd_frame[1], 4);
        // A restored client cursor can predate a clock reset. Resend the entire list.
        if (_iter_filter_since > _iter_started_at) _iter_filter_since = 0;
      } else {
        _iter_filter_since = 0;
      }

      uint8_t reply[5];
      reply[0] = RESP_CODE_CONTACTS_START;
      uint32_t count = getNumContacts(); // total, NOT filtered count
      memcpy(&reply[1], &count, 4);
      if (_serial->writeFrame(reply, sizeof(reply)) != sizeof(reply)) return;

      // start iterator
      _iter = startContactsIterator();
      _iter_started = true;
      _most_recent_lastmod = _iter_filter_since;
    }
  } else if (cmd_frame[0] == CMD_SET_ADVERT_NAME && len >= 2) {
    int nlen = len - 1;
    if (nlen > sizeof(_prefs.node_name) - 1) nlen = sizeof(_prefs.node_name) - 1; // max len
    memcpy(_prefs.node_name, &cmd_frame[1], nlen);
    _prefs.node_name[nlen] = 0; // null terminator
    if (savePrefsChecked()) writeOKFrame();
    else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
  } else if (cmd_frame[0] == CMD_SET_ADVERT_LATLON) {
    if (len < 9 || (len > 9 && len < 13)) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    int32_t lat, lon;
    memcpy(&lat, &cmd_frame[1], 4);
    memcpy(&lon, &cmd_frame[5], 4);
    if (lat >= -90000000 && lat <= 90000000 && lon >= -180000000 && lon <= 180000000) {
      sensors.node_lat = ((double)lat) / 1000000.0;
      sensors.node_lon = ((double)lon) / 1000000.0;
      if (savePrefsChecked()) writeOKFrame();
      else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG); // invalid geo coordinate
    }
  } else if (cmd_frame[0] == CMD_GET_DEVICE_TIME) {
    uint8_t reply[5];
    reply[0] = RESP_CODE_CURR_TIME;
    uint32_t now = getRTCClock()->getCurrentTime();
    memcpy(&reply[1], &now, 4);
    _serial->writeFrame(reply, 5);
  } else if (cmd_frame[0] == CMD_SET_DEVICE_TIME && len >= 5) {
    uint32_t secs;
    memcpy(&secs, &cmd_frame[1], 4);
    uint32_t curr = getRTCClock()->getCurrentTime();
    if (secs >= curr) {
      getRTCClock()->setCurrentTime(secs);
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_SEND_SELF_ADVERT) {
    mesh::Packet* pkt;
    if (_prefs.advert_loc_policy == ADVERT_LOC_SHARE) {
      pkt = createSelfAdvert(_prefs.node_name, sensors.node_lat, sensors.node_lon);
    } else {
      pkt = createSelfAdvert(_prefs.node_name);
    }
    if (pkt) {
      if (len >= 2 && cmd_frame[1] == 1) { // optional param (1 = flood, 0 = zero hop)
        unsigned long delay_millis = 0;
        TransportKey default_scope;
        memcpy(&default_scope.key, _prefs.default_scope_key, sizeof(default_scope.key));
        sendFloodScoped(default_scope, pkt, delay_millis);
      } else {
        sendZeroHop(pkt);
      }
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else if (cmd_frame[0] == CMD_RESET_PATH && len >= 1 + 32) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      if (recipient->out_path_len != OUT_PATH_UNKNOWN) {
        recipient->out_path_len = OUT_PATH_UNKNOWN;
        recipient->lastmod = getRTCClock()->getCurrentTime();
        if (recipient->type != ADV_TYPE_NONE) scheduleContacts(pub_key);
      }
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // unknown contact
    }
  } else if (cmd_frame[0] == CMD_ADD_UPDATE_CONTACT) {
    constexpr size_t base_len = 1 + PUB_KEY_SIZE + 3 + MAX_PATH_SIZE + 32 + 4;
    if (len < base_len || ContactInfo::isEmptyKey(cmd_frame + 1) ||
        cmd_frame[1 + PUB_KEY_SIZE] == ADV_TYPE_NONE ||
        (cmd_frame[1 + PUB_KEY_SIZE + 2] != OUT_PATH_UNKNOWN &&
         !mesh::Packet::isValidPathLen(cmd_frame[1 + PUB_KEY_SIZE + 2]))) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo* recipient = prepareSavedContact(lookupContactByPubKey(pub_key, PUB_KEY_SIZE));
    if (!recipient) {
      writeErrFrame(ERR_CODE_TABLE_FULL);
      return;
    }
    uint32_t last_mod = getRTCClock()->getCurrentTime();
    updateContactFromFrame(*recipient, last_mod, cmd_frame, len);
    recipient->lastmod = last_mod;
    scheduleContacts(pub_key);
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_REMOVE_CONTACT && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    const bool temporary = recipient && recipient->type == ADV_TYPE_NONE;
    if (recipient && removeContact(*recipient, _iter_started ? &_iter : nullptr)) {
      invalidateRoomRetry(pub_key);
      if (temporary) {
        writeOKFrame();
        return;
      }
      const bool deleted = _store->deleteBlobByKey(pub_key, PUB_KEY_SIZE);
      if (!deleted) cacheFailed();
      scheduleContacts(pub_key);
      if (deleted) writeOKFrame();
      else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // not found, or unable to remove
    }
  } else if (cmd_frame[0] == CMD_SHARE_CONTACT && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      if (shareContactZeroHop(*recipient)) {
        writeOKFrame();
      } else {
        writeErrFrame(ERR_CODE_TABLE_FULL); // unable to send
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_GET_CONTACT_BY_KEY && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *contact = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (contact) {
      writeContactRespFrame(RESP_CODE_CONTACT, *contact);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // not found
    }
  } else if (cmd_frame[0] == CMD_EXPORT_CONTACT) {
    if (len < 1 + PUB_KEY_SIZE) {
      // export SELF
      mesh::Packet* pkt;
      if (_prefs.advert_loc_policy == ADVERT_LOC_SHARE) {
        pkt = createSelfAdvert(_prefs.node_name, sensors.node_lat, sensors.node_lon);
      } else {
        pkt = createSelfAdvert(_prefs.node_name);
      }
      if (pkt) {
        pkt->header |= ROUTE_TYPE_FLOOD; // would normally be sent in this mode

        out_frame[0] = RESP_CODE_EXPORT_CONTACT;
        uint8_t out_len = pkt->writeTo(&out_frame[1]);
        releasePacket(pkt); // undo the obtainNewPacket()
        _serial->writeFrame(out_frame, out_len + 1);
      } else {
        writeErrFrame(ERR_CODE_TABLE_FULL); // Error
      }
    } else {
      uint8_t *pub_key = &cmd_frame[1];
      ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
      uint8_t out_len;
      if (recipient && (out_len = exportContact(*recipient, &out_frame[1], MAX_FRAME_SIZE - 1)) > 0) {
        out_frame[0] = RESP_CODE_EXPORT_CONTACT;
        _serial->writeFrame(out_frame, out_len + 1);
      } else {
        writeErrFrame(ERR_CODE_NOT_FOUND); // not found
      }
    }
  } else if (cmd_frame[0] == CMD_IMPORT_CONTACT && len > 2 + 32 + 64) {
    if (importContact(&cmd_frame[1], len - 1)) {
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_SYNC_NEXT_MESSAGE) {
    if (roomReplyPending) return;
    if (offline_queue_len > 0) {
      const auto& message = offline_queue[0];
      if (message.isSignedPost()) {
        const auto result = _serial->writeRoomFrame(message.buf, message.len);
        roomReplyPending = result == RoomFrameWrite::Pending;
        if (result == RoomFrameWrite::HandedOff) finishInboxReply();
      } else if (_serial->writeFrame(message.buf, message.len) == message.len) {
        finishInboxReply();
      }
    } else {
      out_frame[0] = RESP_CODE_NO_MORE_MESSAGES;
      _serial->writeFrame(out_frame, 1);
    }
  } else if (cmd_frame[0] == CMD_SET_RADIO_PARAMS && len >= 11) {
    int i = 1;
    uint32_t freq;
    memcpy(&freq, &cmd_frame[i], 4);
    i += 4;
    uint32_t bw;
    memcpy(&bw, &cmd_frame[i], 4);
    i += 4;
    uint8_t sf = cmd_frame[i++];
    uint8_t cr = cmd_frame[i++];
    uint8_t repeat = 0;  // default - false
    if (len > i) {
      repeat = cmd_frame[i++];   // FIRMWARE_VER_CODE  9+
    }

    const float mhz = freq / 1000.0;
    float width;
    if (repeat && !isValidClientRepeatFreq(freq)) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else if (LoRaProfile::bandwidthFromHz(bw, width) &&
               LoRaProfile::validParams(mhz, width, sf, cr)) {
      const bool wasGranted = radio_driver.txGranted();
      const LoRaProfile requested{mhz, width, sf, cr, _prefs.tx_power_dbm};
      const bool accepted = radio_driver.ready(requested) || radio_driver.setParams(mhz, width, sf, cr);
      if (accepted) {
        _prefs.sf = sf;
        _prefs.cr = cr;
        _prefs.freq = mhz;
        _prefs.bw = width;
        _prefs.setRepeatEn(repeat != 0);
      }
      reportRadioApply(accepted, wasGranted);
    } else {
      MESH_DEBUG_PRINTLN("Error: CMD_SET_RADIO_PARAMS: f=%d, bw=%d, sf=%d, cr=%d", freq, bw, (uint32_t)sf,
                         (uint32_t)cr);
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_SET_RADIO_TX_POWER && len >= 2) {
    int8_t power = (int8_t)cmd_frame[1];
    if (power < -9 || power > MAX_LORA_TX_POWER) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else {
      const bool wasGranted = radio_driver.txGranted();
      const bool accepted = radio_driver.powerApplied(power) || radio_driver.setTxPower(power);
      if (accepted) _prefs.tx_power_dbm = power;
      reportRadioApply(accepted, wasGranted);
    }
  } else if (cmd_frame[0] == CMD_SET_TUNING_PARAMS && len >= 9) {
    int i = 1;
    uint32_t rx, af;
    memcpy(&rx, &cmd_frame[i], 4);
    i += 4;
    memcpy(&af, &cmd_frame[i], 4);
    i += 4;
    if (rx > static_cast<uint32_t>(settings::MaxRxDelay * 1000) ||
        af > static_cast<uint32_t>(airtime::MaxFactor * 1000)) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    _prefs.rx_delay_base = static_cast<float>(rx) / 1000.0f;
    _prefs.airtime_factor = af / 1000.0;
    if (savePrefsChecked()) writeOKFrame();
    else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
  } else if (cmd_frame[0] == CMD_GET_TUNING_PARAMS) {
    const uint32_t rx = lroundf(_prefs.rx_delay_base * 1000), af = lroundf(_prefs.airtime_factor * 1000);
    int i = 0;
    out_frame[i++] = RESP_CODE_TUNING_PARAMS;
    memcpy(&out_frame[i], &rx, 4); i += 4;
    memcpy(&out_frame[i], &af, 4); i += 4;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_SET_OTHER_PARAMS && len >= 2) {
    if ((len >= 4 && cmd_frame[3] > ADVERT_LOC_SHARE) ||
        (len >= 5 && cmd_frame[4] > 1)) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    _prefs.manual_add_contacts = cmd_frame[1];
    if (len >= 3) {
      _prefs.telemetry_mode_base = cmd_frame[2] & 0x03; // v5+
      _prefs.telemetry_mode_loc = (cmd_frame[2] >> 2) & 0x03;
      _prefs.telemetry_mode_env = (cmd_frame[2] >> 4) & 0x03;

      if (len >= 4) {
        _prefs.advert_loc_policy = cmd_frame[3];
        if (len >= 5) {
          _prefs.multi_acks = cmd_frame[4];
        }
      }
    }
    if (savePrefsChecked()) writeOKFrame();
    else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
  } else if (cmd_frame[0] == CMD_SET_PATH_HASH_MODE && len >= 3 && cmd_frame[1] == 0) {
    if (cmd_frame[2] >= 3) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else {
      _prefs.path_hash_mode = cmd_frame[2];
      if (savePrefsChecked()) writeOKFrame();
      else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    }
  } else if (cmd_frame[0] == CMD_REBOOT && len >= 7 && memcmp(&cmd_frame[1], "reboot", 6) == 0) {
    if (!flushPendingContacts()) {
      writeErrFrame(ERR_CODE_FILE_IO_ERROR);
      return;
    }
    board.reboot();
  } else if (cmd_frame[0] == CMD_GET_BATT_AND_STORAGE) {
    uint8_t reply[11];
    int i = 0;
    reply[i++] = RESP_CODE_BATT_AND_STORAGE;
    uint16_t battery_millivolts = board.getBattMilliVolts();
    uint32_t used = _store->getStorageUsedKb();
    uint32_t total = _store->getStorageTotalKb();
    memcpy(&reply[i], &battery_millivolts, 2); i += 2;
    memcpy(&reply[i], &used, 4); i += 4;
    memcpy(&reply[i], &total, 4); i += 4;
    _serial->writeFrame(reply, i);
  } else if (cmd_frame[0] == CMD_EXPORT_PRIVATE_KEY ||
             (cmd_frame[0] == CMD_IMPORT_PRIVATE_KEY && len >= 65)) {
    // These legacy frames carry no administrator credential.
    writeDisabledFrame();
  } else if (cmd_frame[0] == CMD_SEND_RAW_DATA && len >= 6) {
    int i = 1;
    uint8_t path_len = cmd_frame[i++];
    if (mesh::Packet::isValidPathLen(path_len)) {
      const size_t pathBytes = mesh::Packet::getPathByteLen(path_len);
      if (i + pathBytes + 4 > len) {
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      } else {
        const uint8_t* path = &cmd_frame[i];
        i += pathBytes;
        auto pkt = createRawData(&cmd_frame[i], len - i);
        if (pkt) {
          sendDirect(pkt, path, path_len);
          writeOKFrame();
        } else {
          writeErrFrame(ERR_CODE_TABLE_FULL);
        }
      }
    } else {
      writeErrFrame(ERR_CODE_UNSUPPORTED_CMD); // flood, not supported (yet)
    }
  } else if (cmd_frame[0] == CMD_SEND_LOGIN && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    char *password = (char *)&cmd_frame[1 + PUB_KEY_SIZE];
    cmd_frame[len] = 0; // ensure null terminator in password
    if (recipient) {
      uint32_t est_timeout;
      int result = sendLogin(*recipient, password, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        room_retry_armed = false;
        clearPendingReqs();
        if (recipient->type == ADV_TYPE_ROOM) room_retry_peer = recipient->id;
        memcpy(&pending_login, recipient->id.pub_key, 4); // match this to onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &pending_login, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_ANON_REQ && len > 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    ContactInfo anon;
    if (recipient == NULL) { // FIRMWARE_VER_CODE 13+,  allow non-contact requests
      memset(&anon, 0, sizeof(anon));
      memcpy(anon.id.pub_key, pub_key, PUB_KEY_SIZE);
      anon.out_path_len = 0;   // default to zero-hop direct
      anon.type = ADV_TYPE_NONE;  // unknown
      anon.lastmod = getRTCClock()->getCurrentTime();

      if (addContact(anon)) recipient = &anon;
    }
    uint8_t *data = &cmd_frame[1 + PUB_KEY_SIZE];
    if (recipient) {
      uint32_t tag, est_timeout;
      int result = sendAnonReq(*recipient, data, len - (1 + PUB_KEY_SIZE), tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_req = tag; // match this to onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL); // contacts full
    }
  } else if (cmd_frame[0] == CMD_SEND_STATUS_REQ && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint32_t tag, est_timeout;
      int result = sendRequest(*recipient, REQ_TYPE_GET_STATUS, tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();

        memcpy(&pending_status, recipient->id.pub_key, 4); // legacy matching scheme
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_PATH_DISCOVERY_REQ && len >= 2 + PUB_KEY_SIZE && cmd_frame[1] == 0) {
    uint8_t *pub_key = &cmd_frame[2];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint32_t tag, est_timeout;
      // 'Path Discovery' is just a special case of flood + Telemetry req
      uint8_t req_data[9];
      req_data[0] = REQ_TYPE_GET_TELEMETRY_DATA;
      req_data[1] = ~(TELEM_PERM_BASE);  // NEW: inverse permissions mask (ie. we only want BASE telemetry)
      memset(&req_data[2], 0, 3);  // reserved
      getRNG()->random(&req_data[5], 4);   // random blob to help make packet-hash unique
      auto save = recipient->out_path_len;    // temporarily force sendRequest() to flood
      recipient->out_path_len = OUT_PATH_UNKNOWN;
      int result = sendRequest(*recipient, req_data, sizeof(req_data), tag, est_timeout);
      recipient->out_path_len = save;
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_discovery = tag; // match this in onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_TELEMETRY_REQ && len >= 4 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[4];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint32_t tag, est_timeout;
      int result = sendRequest(*recipient, REQ_TYPE_GET_TELEMETRY_DATA, tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_telemetry = tag; // match this in onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_TELEMETRY_REQ && len == 4) {  // 'self' telemetry request
    telemetry.reset();
    telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
    float temperature = board.getMCUTemperature();
    if (settings::isFinite(temperature)) {
      telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature); // Built-in MCU Temperature
    }

    // query other sensors -- target specific
    sensors.querySensors(0xFF, telemetry);

    int i = 0;
    out_frame[i++] = PUSH_CODE_TELEMETRY_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], self_id.pub_key, 6);
    i += 6; // pub_key_prefix
    uint8_t tlen = telemetry.getSize();
    memcpy(&out_frame[i], telemetry.getBuffer(), tlen);
    i += tlen;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_SEND_BINARY_REQ && len >= 2 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint8_t *req_data = &cmd_frame[1 + PUB_KEY_SIZE];
      uint32_t tag, est_timeout;
      int result = sendRequest(*recipient, req_data, len - (1 + PUB_KEY_SIZE), tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_req = tag; // match this in onContactResponse()
        pending_owner = req_data[0] == REQ_TYPE_GET_OWNER_INFO;
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_HAS_CONNECTION && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    if (hasConnectionTo(pub_key)) {
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_LOGOUT && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    stopConnection(pub_key);
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_GET_CHANNEL && len >= 2) {
    uint8_t channel_idx = cmd_frame[1];
    ChannelDetails channel;
    if (getChannel(channel_idx, channel)) {
      int i = 0;
      out_frame[i++] = RESP_CODE_CHANNEL_INFO;
      out_frame[i++] = channel_idx;
      StrHelper::strzcpy((char *)&out_frame[i], channel.name, 32);
      i += 32;
      memcpy(&out_frame[i], channel.channel.secret, 16);
      i += 16; // NOTE: only 128-bit supported
      _serial->writeFrame(out_frame, i);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_SET_CHANNEL && len >= 2 + 32 + 32) {
    writeErrFrame(ERR_CODE_UNSUPPORTED_CMD); // not supported (yet)
  } else if (cmd_frame[0] == CMD_SET_CHANNEL && len >= 2 + 32 + 16) {
    uint8_t channel_idx = cmd_frame[1];
    ChannelDetails channel;
    StrHelper::strzcpy(channel.name, (char *)&cmd_frame[2], sizeof(channel.name));
    memset(channel.channel.secret, 0, sizeof(channel.channel.secret));
    memcpy(channel.channel.secret, &cmd_frame[2 + 32], 16); // NOTE: only 128-bit supported
    if (setChannel(channel_idx, channel)) {
      if (saveChannels()) writeOKFrame();
      else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // bad channel_idx
    }
  } else if (cmd_frame[0] == CMD_SIGN_START) {
    if (sign_data) free(sign_data);
    sign_data = (uint8_t *)malloc(MAX_SIGN_DATA_LEN);
    sign_data_len = 0;
    if (!sign_data) {
      writeErrFrame(ERR_CODE_TABLE_FULL);
      return;
    }
    out_frame[0] = RESP_CODE_SIGN_START;
    out_frame[1] = 0; // reserved
    uint32_t len = MAX_SIGN_DATA_LEN;
    memcpy(&out_frame[2], &len, 4);
    _serial->writeFrame(out_frame, 6);

  } else if (cmd_frame[0] == CMD_SIGN_DATA && len > 1) {
    if (sign_data == NULL || sign_data_len + (len - 1) > MAX_SIGN_DATA_LEN) {
      writeErrFrame(sign_data == NULL ? ERR_CODE_BAD_STATE : ERR_CODE_TABLE_FULL); // error: too long
    } else {
      memcpy(&sign_data[sign_data_len], &cmd_frame[1], len - 1);
      sign_data_len += (len - 1);
      writeOKFrame();
    }
  } else if (cmd_frame[0] == CMD_SIGN_FINISH) {
    if (sign_data) {
      self_id.sign(&out_frame[1], sign_data, sign_data_len);

      free(sign_data); // don't need sign_data now
      sign_data = NULL;

      out_frame[0] = RESP_CODE_SIGNATURE;
      _serial->writeFrame(out_frame, 1 + SIGNATURE_SIZE);
    } else {
      writeErrFrame(ERR_CODE_BAD_STATE);
    }
  } else if (cmd_frame[0] == CMD_SEND_TRACE_PATH && len > 10) {
    uint8_t path_len = len - 10;
    uint8_t flags = cmd_frame[9];
    uint8_t path_sz = flags & 0x03;  // NEW v1.11+
    if (path_len > MAX_PACKET_PAYLOAD - 9 || (path_len >> path_sz) > mesh::Packet::MAX_PATH_HASH_COUNT
        || (path_len % (1 << path_sz)) != 0) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else {
      uint32_t tag, auth;
      memcpy(&tag, &cmd_frame[1], 4);
      memcpy(&auth, &cmd_frame[5], 4);
      auto pkt = createTrace(tag, auth, flags);
      if (pkt) {
        sendDirect(pkt, &cmd_frame[10], path_len);

        uint32_t t = _radio->getEstAirtimeFor(pkt->payload_len + pkt->path_len + 2);
        uint32_t est_timeout = calcDirectTimeoutMillisFor(t, path_len >> path_sz);

        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      } else {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      }
    }
  } else if (cmd_frame[0] == CMD_SET_DEVICE_PIN && len >= 5) {

    // get pin from command frame
    uint32_t pin;
    memcpy(&pin, &cmd_frame[1], 4);

    // ensure pin is zero, or a valid 6 digit pin
    if (pin == 0 || (pin >= 100000 && pin <= 999999)) {
      if (savePin(pin)) writeOKFrame();
      else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_GET_CUSTOM_VARS) {
    out_frame[0] = RESP_CODE_CUSTOM_VARS;
    char *dp = (char *)&out_frame[1];
    for (int i = 0; i < sensors.getNumSettings() && dp - (char *)&out_frame[1] < 140; i++) {
      if (i > 0) {
        *dp++ = ',';
      }
      strcpy(dp, sensors.getSettingName(i));
      dp = strchr(dp, 0);
      *dp++ = ':';
      strcpy(dp, sensors.getSettingValue(i));
      dp = strchr(dp, 0);
    }
    _serial->writeFrame(out_frame, dp - (char *)out_frame);
  } else if (cmd_frame[0] == CMD_SET_CUSTOM_VAR && len >= 4) {
    cmd_frame[len] = 0;
    char* key = reinterpret_cast<char*>(&cmd_frame[1]);
    char* value = strchr(key, ':');
    if (!value) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    *value++ = 0;
#if ENV_INCLUDE_GPS == 1
    if (!strcmp(key, "gps")) {
      if ((!strcmp(value, "0") || !strcmp(value, "1")) && sensors.isGPSDetected() &&
          _prefs.getGpsPrefs()->setGpsEnabled(sensors, value[0] == '1')) {
        if (savePrefsChecked()) writeOKFrame();
        else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
      } else {
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      }
      return;
    }
    if (!strcmp(key, "gps_interval")) {
      long seconds;
      if (settings::parseUnsigned(value, 86400, seconds)) {
        sensors.setGpsUpdateInterval(seconds);
        _prefs.gps_interval = seconds;
        if (savePrefsChecked()) writeOKFrame();
        else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
      } else {
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      }
      return;
    }
#endif
    if (sensors.setSettingValue(key, value)) writeOKFrame();
    else writeErrFrame(ERR_CODE_ILLEGAL_ARG);
  } else if (cmd_frame[0] == CMD_GET_ADVERT_PATH && len >= PUB_KEY_SIZE+2) {
    uint8_t *pub_key = &cmd_frame[2];
    AdvertPath* found = NULL;
    for (int i = 0; i < ADVERT_PATH_TABLE_SIZE; i++) {
      auto p = &advert_paths[i];
      if (memcmp(p->pubkey_prefix, pub_key, sizeof(p->pubkey_prefix)) == 0) {
        found = p;
        break;
      }
    }
    if (found) {
      int i = 0;
      out_frame[i++] = RESP_CODE_ADVERT_PATH;
      memcpy(&out_frame[i], &found->recv_timestamp, 4); i += 4;
      out_frame[i++] = found->path_len;
      i += mesh::Packet::writePath(&out_frame[i], found->path, found->path_len);
      _serial->writeFrame(out_frame, i);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_GET_STATS && len >= 2) {
    uint8_t stats_type = cmd_frame[1];
    if (stats_type == STATS_TYPE_CORE) {
      int i = 0;
      out_frame[i++] = RESP_CODE_STATS;
      out_frame[i++] = STATS_TYPE_CORE;
      uint16_t battery_mv = board.getBattMilliVolts();
      uint32_t uptime_secs = arduinoUptimeMillis() / 1000;
      uint8_t queue_len = (uint8_t)_mgr->getOutboundTotal();
      memcpy(&out_frame[i], &battery_mv, 2); i += 2;
      memcpy(&out_frame[i], &uptime_secs, 4); i += 4;
      memcpy(&out_frame[i], &_err_flags, 2); i += 2;
      out_frame[i++] = queue_len;
      _serial->writeFrame(out_frame, i);
    } else if (stats_type == STATS_TYPE_RADIO) {
      int i = 0;
      out_frame[i++] = RESP_CODE_STATS;
      out_frame[i++] = STATS_TYPE_RADIO;
      int16_t noise_floor = (int16_t)_radio->getNoiseFloor();
      int8_t last_rssi = (int8_t)radio_driver.getLastRSSI();
      int8_t last_snr = (int8_t)(radio_driver.getLastSNR() * 4); // scaled by 4 for 0.25 dB precision
      uint32_t tx_air_secs = getTotalAirTime() / 1000;
      uint32_t rx_air_secs = getReceiveAirTime() / 1000;
      memcpy(&out_frame[i], &noise_floor, 2); i += 2;
      out_frame[i++] = last_rssi;
      out_frame[i++] = last_snr;
      memcpy(&out_frame[i], &tx_air_secs, 4); i += 4;
      memcpy(&out_frame[i], &rx_air_secs, 4); i += 4;
      _serial->writeFrame(out_frame, i);
    } else if (stats_type == STATS_TYPE_PACKETS) {
      int i = 0;
      out_frame[i++] = RESP_CODE_STATS;
      out_frame[i++] = STATS_TYPE_PACKETS;
      uint32_t recv = radio_driver.getPacketsRecv();
      uint32_t sent = radio_driver.getPacketsSent();
      uint32_t n_sent_flood = getNumSentFlood();
      uint32_t n_sent_direct = getNumSentDirect();
      uint32_t n_recv_flood = getNumRecvFlood();
      uint32_t n_recv_direct = getNumRecvDirect();
      uint32_t n_recv_errors = radio_driver.getPacketsRecvErrors();
      memcpy(&out_frame[i], &recv, 4); i += 4;
      memcpy(&out_frame[i], &sent, 4); i += 4;
      memcpy(&out_frame[i], &n_sent_flood, 4); i += 4;
      memcpy(&out_frame[i], &n_sent_direct, 4); i += 4;
      memcpy(&out_frame[i], &n_recv_flood, 4); i += 4;
      memcpy(&out_frame[i], &n_recv_direct, 4); i += 4;
      memcpy(&out_frame[i], &n_recv_errors, 4); i += 4;
      _serial->writeFrame(out_frame, i);
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG); // invalid stats sub-type
    }
  } else if (cmd_frame[0] == CMD_FACTORY_RESET && len == 6 && memcmp(&cmd_frame[1], "reset", 5) == 0) {
    if (eraseStorage()) {
      _serial->disable();
      board.reboot();
    } else {
      writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    }
  } else if (cmd_frame[0] == CMD_SET_FLOOD_SCOPE_KEY && len >= 2 && cmd_frame[1] == 0) {
    if (len > 2 && len < 2 + sizeof(send_scope.key)) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    if (len >= 2 + sizeof(send_scope.key)) {
      memcpy(send_scope.key, &cmd_frame[2], sizeof(send_scope.key));  // set scope override TransportKey
    } else {
      memset(send_scope.key, 0, sizeof(send_scope.key));  // reset scope override
    }
    send_unscoped = false;
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_SET_FLOOD_SCOPE_KEY && len >= 2 && cmd_frame[1] == 1) {  // ver 12+
    send_unscoped = true;
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_SET_DEFAULT_FLOOD_SCOPE && len >= 1) {
    if (len > 1 && len < 1 + 31 + 16) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    if (len >= 1+31+16) {
      const size_t n = strnlen(reinterpret_cast<const char*>(&cmd_frame[1]), 31);
      if (n > 0 && n < 31) {
        StrHelper::strzcpy(_prefs.default_scope_name, (char *)&cmd_frame[1], sizeof(_prefs.default_scope_name));
        memcpy(_prefs.default_scope_key, &cmd_frame[1+31], 16);
        if (savePrefsChecked()) writeOKFrame();
        else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
      } else {
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      }
    } else {
      memset(_prefs.default_scope_name, 0, sizeof(_prefs.default_scope_name));  // set default scope to null
      memset(_prefs.default_scope_key, 0, sizeof(_prefs.default_scope_key));
      if (savePrefsChecked()) writeOKFrame();
      else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    }
  } else if (cmd_frame[0] == CMD_GET_DEFAULT_FLOOD_SCOPE) {
    out_frame[0] = RESP_CODE_DEFAULT_FLOOD_SCOPE;
    if (strlen(_prefs.default_scope_name) > 0) {
      memcpy(&out_frame[1], _prefs.default_scope_name, 31);
      memcpy(&out_frame[1+31], _prefs.default_scope_key, 16);
      _serial->writeFrame(out_frame, 1+31+16);
    } else {
      _serial->writeFrame(out_frame, 1);   // no name or key means null
    }
  } else if (cmd_frame[0] == CMD_SEND_CONTROL_DATA && len >= 2 && (cmd_frame[1] & 0x80) != 0) {
    auto resp = createControlData(&cmd_frame[1], len - 1);
    if (resp) {
      sendZeroHop(resp);
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else if (cmd_frame[0] == CMD_SET_AUTOADD_CONFIG && len >= 2) {
    _prefs.autoadd_config = cmd_frame[1];
    if (len >= 3) {
      _prefs.autoadd_max_hops = min(cmd_frame[2], (uint8_t)64);
    }
    if (savePrefsChecked()) writeOKFrame();
    else writeErrFrame(ERR_CODE_FILE_IO_ERROR);
  } else if (cmd_frame[0] == CMD_GET_AUTOADD_CONFIG) {
    int i = 0;
    out_frame[i++] = RESP_CODE_AUTOADD_CONFIG;
    out_frame[i++] = _prefs.autoadd_config;
    out_frame[i++] = _prefs.autoadd_max_hops;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_GET_ALLOWED_REPEAT_FREQ) {
    int i = 0;
    out_frame[i++] = RESP_ALLOWED_REPEAT_FREQ;
    for (int k = 0; k < sizeof(repeat_freq_ranges)/sizeof(repeat_freq_ranges[0]) && i + 8 < sizeof(out_frame); k++) {
      auto r = &repeat_freq_ranges[k];
      memcpy(&out_frame[i], &r->lower_freq, 4); i += 4;
      memcpy(&out_frame[i], &r->upper_freq, 4); i += 4;
    }
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_SEND_RAW_PACKET && len >= 4) {
    auto pkt = obtainNewPacket();
    if (pkt) {
      uint8_t priority = cmd_frame[1];
      if (tryParsePacket(pkt, &cmd_frame[2], len - 2)) {
        sendPacket(pkt, priority, 0);
        writeOKFrame();
      } else {
        releasePacket(pkt);
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      }
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else {
    writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
    MESH_DEBUG_PRINTLN("ERROR: unknown command: %02X", cmd_frame[0]);
  }
}

/// Exclude transient contacts from durable snapshots.
static bool save_filter(const ContactInfo& c) {
  return c.type != ADV_TYPE_NONE;   // don't save the transient/anon entries
}

void MyMesh::scheduleContacts(const uint8_t* key) {
  _store->markContact(key);
  if (!dirty_contacts_expiry) dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY) | 1;
}

bool MyMesh::saveContacts() {
  dirty_contacts_expiry = 0;
  contactsFailed = !_store->saveContacts(this, save_filter);
  if (contactsFailed && !dirty_contacts_expiry) dirty_contacts_expiry = futureMillis(300000) | 1;
  return !contactsFailed && !dirty_contacts_expiry;
}

bool MyMesh::eraseStorage(bool rebuild) {
  dirty_contacts_expiry = 0;
  cacheCount = 0;
  bool ok = _store->formatFileSystem(rebuild);
#if defined(ARDUINO_ARCH_ESP32)
  if (!ok) {
    writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    Serial.println("Erase incomplete. TX off.");
    m7::recovery();
  }
#endif
  return ok;
}

void MyMesh::enterCLIRescue() {
  _cli_rescue = true;
  cli_command[0] = 0;
  Serial.println("========= CLI Rescue =========");
}

bool MyMesh::handleCommand(const char* command, uint32_t sender_timestamp, char* reply, bool local) {
  while (*command == ' ') command++; // skip leading spaces

  if (strlen(command) > 4 && command[2] == '|') { // optional prefix (for companion radio CLI)
    memcpy(reply, command, 3);                    // reflect the prefix back
    reply += 3;
    *reply = 0;
    command += 3;
  }

  if (!strncmp(command, "password ", 9)) {
    identity_backup::setPassword(local, command + 9, _prefs.password, reply,
                                 _store->getPrimaryFS(), false, _prefs.meshLogin);
    return true;
  }
  if (!strncmp(command, "identity ", 9)) {
    identityRestored = identity_backup::command(command, reply, local, _prefs.password, self_id,
        _store->getPrimaryFS(), radio_driver, [&](const mesh::LocalIdentity& replacement) {
          return flushPendingContacts() && _store->saveMainIdentity(replacement, &self_id);
        });
    return true;
  }
  if (local && !strcmp(command, "get public.key")) {
    strcpy(reply, "> ");
    mesh::Utils::toHex(reply + 2, self_id.pub_key, PUB_KEY_SIZE);
    return true;
  }
  if (!strcmp(command, "get storage")) {
    const char* contacts = contactsFailed ? "failed" : dirty_contacts_expiry ? "pending" : "saved";
    const char* radio = radio_driver.applyPending() ? "pending" :
                        radio_driver.ready(LoRaProfile::from(_prefs)) ? "applied" : "unapplied";
    sprintf(reply, "> contacts %s, prefs %s, radio %s, cache failures %u", contacts,
            prefsFailed ? "failed" : "clean", radio, unsigned(cacheFailures));
    return true;
  }

  if (lora::command(radio_driver, _store->getPrimaryFS(), "/prefs.json", "companion",
        LoRaProfile::from(_prefs), command, reply, local,
        [&](bool enable) {
          prefsFailed = !_store->savePrefs(_prefs, enable);
          return !prefsFailed;
        })) return true;

  auto saveSettings = [&]() {
    if (savePrefsChecked()) return true;
    strcpy(reply, "Error: save failed, check after reboot");
    return false;
  };

  bool edited;
  auto* radio = _prefs.getRadioPrefs();
  if (radio->trackEdit([&] { return radio->handleCommand(command, sender_timestamp, reply); }, edited)) {
    if (edited) saveSettings();
    return true;
  }

  auto* gps = _prefs.getGpsPrefs();
  if (gps->trackEdit([&] { return gps->handleCommand(command, sensors, reply); }, edited)) {
    if (edited) saveSettings();
    return true;
  }

  // hook for variant-specific CLI processing
  if (board.handleCommand(command, sender_timestamp, reply)) {
    return true;
  }

  if (!strcmp(command, "reboot") || !strcmp(command, "poweroff") || !strcmp(command, "shutdown")) {
    if (!flushPendingContacts()) strcpy(reply, "Error: contacts save failed");
    else if (!strcmp(command, "reboot")) board.reboot();
    else board.powerOff();
    return true;
  }

  if (memcmp(command, "set name ", 9) == 0) {
    if (AdvertDataParser::isValidName(&command[9])) {
      StrHelper::strncpy(_prefs.node_name, &command[9], sizeof(_prefs.node_name));
      if (!saveSettings()) return true;
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, bad chars");
    }
    return true;
  }
  if (strcmp(command, "get name") == 0) {
    sprintf(reply, "> %s", _prefs.node_name);
    return true;
  }

#ifdef PIN_BUZZER
  if (strcmp(command, "get buzzer") == 0) {
    sprintf(reply, "> %s", _prefs.buzzer_quiet ? "off" : "on");
    return true;
  }
  if (memcmp(command, "set buzzer ", 11) == 0) {
    if (strcmp(&command[11], "on") == 0 || strcmp(&command[11], "off") == 0) {
      _prefs.buzzer_quiet = strcmp(&command[11], "off") == 0;
      if (!saveSettings()) return true;
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error: state must be on or off");
    }
    return true;
  }
#endif

  if (memcmp(command, "set pin ", 8) == 0) {
    const char* value = command + 8;
    if (strcmp(value, "0") != 0 &&
        (strlen(value) != 6 || value[0] == '0' || strspn(value, "0123456789") != 6)) {
      strcpy(reply, "Error: use 0 or a PIN from 100000 to 999999");
    } else {
      strcpy(reply, savePin(atoi(value)) ? "OK - reboot to apply" : "Error: could not save PIN");
    }
    return true;
  }
  if (strcmp(command, "set ble.name") == 0) {
    _prefs.ble_name[0] = 0;
    if (!saveSettings()) return true;
    sprintf(reply, "> BLE name reset to %s%s (reboot to apply)", BLE_NAME_PREFIX, _prefs.node_name);
    return true;
  }
  if (memcmp(command, "set ble.name ", 13) == 0) {
    if (AdvertDataParser::isValidName(&command[13])) {
      StrHelper::strncpy(_prefs.ble_name, &command[13], sizeof(_prefs.ble_name));
      if (!saveSettings()) return true;
      sprintf(reply, "> BLE name is now %s (reboot to apply)", _prefs.ble_name);
    } else {
      strcpy(reply, "Error, bad chars");
    }
    return true;
  }
  if (strcmp(command, "get ble.name") == 0) {
    if (_prefs.ble_name[0]) {
      sprintf(reply, "> %s", _prefs.ble_name);
    } else {
      sprintf(reply, "> %s%s", BLE_NAME_PREFIX, _prefs.node_name);
    }
    return true;
  }

#ifdef ENABLE_WIFI_INTERFACE
  if (strncmp(command, "set wifi.ssid ", 14) == 0) {
    if (strlen(&command[14]) >= sizeof(_prefs.wifi_ssid)) {
      strcpy(reply, "Error: Wi-Fi SSID exceeds 32 bytes");
      return true;
    }
    StrHelper::strncpy(_prefs.wifi_ssid, &command[14], sizeof(_prefs.wifi_ssid));
    strcpy(reply, savePrefsChecked() ? "> wifi.ssid updated (reboot to apply)" : "Error: could not save Wi-Fi settings");
    return true;
  }
  if (!strcmp(command, "set wifi.pwd") || !strncmp(command, "set wifi.pwd ", 13)) {
    const char* password = command[12] ? command + 13 : "";
    if (!settings::validWifiPassword(password)) {
      strcpy(reply, "Error: use 8-63 ASCII characters, 64 hex digits, or leave blank");
      return true;
    }
    StrHelper::strncpy(_prefs.wifi_pwd, password, sizeof(_prefs.wifi_pwd));
    strcpy(reply, savePrefsChecked() ? "> wifi.pwd updated (reboot to apply)" : "Error: could not save Wi-Fi settings");
    return true;
  }
  if (strcmp(command, "get wifi.pwd") == 0) {
    strcpy(reply, _prefs.wifi_pwd[0] ? "> configured" : "> (not set)");
    return true;
  }
  if (strcmp(command, "set wifi.clear") == 0) {
    memset(_prefs.wifi_ssid, 0, sizeof(_prefs.wifi_ssid));
    memset(_prefs.wifi_pwd, 0, sizeof(_prefs.wifi_pwd));
    _prefs.wifi_enabled = 0;
    strcpy(reply, savePrefsChecked() ? "> wifi config cleared (reboot to apply)" : "Error: could not save Wi-Fi settings");
    return true;
  }
  if (strcmp(command, "get wifi.ssid") == 0) {
    sprintf(reply, "> %s", _prefs.wifi_ssid[0] ? _prefs.wifi_ssid : "(not set)");
    return true;
  }
  if (strncmp(command, "set wifi.enabled ", 17) == 0) {
    if (strcmp(&command[17], "0") != 0 && strcmp(&command[17], "1") != 0) {
      strcpy(reply, "Error: use 0 or 1");
      return true;
    }
    _prefs.wifi_enabled = command[17] == '1';
    if (savePrefsChecked()) {
      sprintf(reply, "> wifi.enabled is now %d (reboot to apply)", _prefs.wifi_enabled);
    } else {
      strcpy(reply, "Error: could not save Wi-Fi settings");
    }
    return true;
  }
  if (strcmp(command, "get wifi.enabled") == 0) {
    sprintf(reply, "> %d", _prefs.wifi_enabled);
    return true;
  }
  if (strcmp(command, "get wifi.status") == 0) {
    strcpy(reply, WiFi.status() == WL_CONNECTED ? "> connected" : "> disconnected");
    return true;
  }
  if (strcmp(command, "get wifi.ip") == 0) {
    if (WiFi.status() == WL_CONNECTED) {
      sprintf(reply, "> %s", WiFi.localIP().toString().c_str());
    } else {
      strcpy(reply, "> (not connected)");
    }
    return true;
  }
#endif

  if (strcmp(command, "board") == 0) {
    strcpy(reply, board.getManufacturerName());
    return true;
  }

  if (strcmp(command, "ver") == 0) {
    sprintf(reply, "%s (Build: %s)", FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
    return true;
  }

  if (strcmp(command, "get tz.offset") == 0) {
    float q = _prefs.tz_offset * 4;
    sprintf(reply, (q == (int)q && ((int)q & 1)) ? "> %.2f" : "> %.1f", _prefs.tz_offset);
    return true;
  }
  if (memcmp(command, "set tz.offset ", 14) == 0) {
    if (!_prefs.setTimeZone(command + 14)) {
      strcpy(reply, "Error, must be from -12 to +14");
    } else {
      if (!saveSettings()) return true;
      strcpy(reply, "OK");
    }
    return true;
  }
#if defined(DISPLAY_CLASS) && defined(NRF52_PLATFORM)
  if (memcmp(command, "set ui.show_clock", 17) == 0) {
    _prefs.ui_show_clock = atoi(&command[17]) ? 1 : 0;
    if (!saveSettings()) return true;
    sprintf(reply, "> now %d", _prefs.ui_show_clock);
    return true;
  }
  if (memcmp(command, "set ui.auto_off_delay", 21) == 0) {
    const char* value = command + 21;
    if (!isspace(static_cast<unsigned char>(*value))) {
      strcpy(reply, "Error: invalid auto-off delay");
      return true;
    }
    while (isspace(static_cast<unsigned char>(*value))) ++value;
    char* end;
    errno = 0;
    const unsigned long seconds = strtoul(value, &end, 10);
    while (isspace(static_cast<unsigned char>(*end))) ++end;
    if (!*value || *value == '-' || end == value || *end || errno == ERANGE || seconds > UINT32_MAX) {
      strcpy(reply, "Error: invalid auto-off delay");
    } else {
      _prefs.ui_auto_off_delay = static_cast<uint32_t>(seconds);
      if (!saveSettings()) return true;
      sprintf(reply, "> now %lu seconds", seconds);
    }
    return true;
  }
  if (memcmp(command, "set ui.nd_name", 14) == 0) {
    _prefs.ui_nd_name = atoi(&command[14]);
    if (!saveSettings()) return true;
    sprintf(reply, "> ui.nd_name is now %d", _prefs.ui_nd_name);
    return true;
  }
  if (memcmp(command, "set ui.gps_action", 17) == 0) {
    const char* v = &command[17];
    while (*v == ' ') v++;
    _prefs.ui_gps_action = (memcmp(v, "once", 4) == 0 || memcmp(v, "trigger", 7) == 0 || *v == '1') ? 1 : 0;   // anything else: toggle
    if (!saveSettings()) return true;
    sprintf(reply, "> now %s", _prefs.ui_gps_action ? "once" : "toggle");
    return true;
  }
  if (memcmp(command, "get ui.gps_action", 17) == 0) {
    sprintf(reply, "> %s", _prefs.ui_gps_action ? "once" : "toggle");
    return true;
  }
  if (memcmp(command, "get ui.show_clock", 17) == 0) {
    sprintf(reply, "> %d", _prefs.ui_show_clock);
    return true;
  }
  if (memcmp(command, "get ui.auto_off_delay", 21) == 0) {
    sprintf(reply, "> %lu seconds", static_cast<unsigned long>(_prefs.ui_auto_off_delay));
    return true;
  }
  if (memcmp(command, "get ui.nd_name", 14) == 0) {
    sprintf(reply, "> %d", _prefs.ui_nd_name);
    return true;
  }
#endif

  return false;  // not handled
}

void MyMesh::checkCLIRescueCmd() {
  static SerialCommandReader reader;
  if (reader.read(Serial, cli_command)) {
    reply_buf[0] = 0;
    if (handleCommand(cli_command, 0, reply_buf, true)) {
      // command was handled, print reply output
      Serial.print("  "); Serial.print(reply_buf); Serial.println();
#if defined(ARDUINO_ARCH_ESP32)
    } else if (strcmp(cli_command, "rebuild") == 0) {
      Serial.println("  Rebuild erases LittleFS and NVS. Verify an external identity backup first.");
      Serial.println("  Keep power on and enter 'rebuild confirm' to proceed.");
    } else if (strcmp(cli_command, "rebuild confirm") == 0) {
#else
    } else if (strcmp(cli_command, "rebuild") == 0) {
#endif
      const bool hasAdmin = !file_snapshot::missing(_store->getPrimaryFS(), identity_backup::AdminPath) ||
                            !file_snapshot::missing(_store->getPrimaryFS(), identity_backup::AdminBackup);
      if (!eraseStorage(true)) {
        Serial.println("  Error: erase failed");
      } else if ((hasAdmin && !identity_backup::saveAdmin(_store->getPrimaryFS(), _prefs.password, _prefs.meshLogin)) ||
                 !_store->saveMainIdentity(self_id)) {
        Serial.println("  Error: identity write failed. Keep power on to retry rebuild.");
      } else if (!savePrefsChecked()) {
        Serial.println("  Error: preferences write failed");
      } else if (!saveContacts() || !saveChannels()) {
        Serial.println("  Error: contacts or channels write failed");
      } else {
        Serial.println("  > erase and rebuild done");
      }
    } else if (strcmp(cli_command, "erase") == 0) {
      bool success = eraseStorage();
      if (success) {
        Serial.println("  > erase done");
        board.reboot();
      } else {
        Serial.println("  Error: erase failed");
      }
    } else if (memcmp(cli_command, "ls", 2) == 0) {

      // get path from command e.g: "ls /adafruit"
      const char *path = &cli_command[3];

      bool is_fs2 = false;
      if (memcmp(path, "UserData/", 9) == 0) {
        path += 8; // skip "UserData"
      } else if (memcmp(path, "ExtraFS/", 8) == 0) {
        path += 7; // skip "ExtraFS"
        is_fs2 = true;
      }
      Serial.printf("Listing files in %s\n", path);

      // log each file and directory
      File root = _store->openRead(path);
      if (is_fs2 == false) {
        if (root) {
          File file = root.openNextFile();
          while (file) {
            if (file.isDirectory()) {
              Serial.printf("[dir]  UserData%s/%s\n", path, file.name());
            } else {
              Serial.printf("[file] UserData%s/%s (%d bytes)\n", path, file.name(), file.size());
            }
            // move to next file
            file = root.openNextFile();
          }
          root.close();
        }
      }

      if (is_fs2 == true || strlen(path) == 0 || strcmp(path, "/") == 0) {
        if (_store->getSecondaryFS() != nullptr) {
          File root2 = _store->openRead(_store->getSecondaryFS(), path);
          File file = root2.openNextFile();
          while (file) {
            if (file.isDirectory()) {
              Serial.printf("[dir]  ExtraFS%s/%s\n", path, file.name());
            } else {
              Serial.printf("[file] ExtraFS%s/%s (%d bytes)\n", path, file.name(), file.size());
            }
            // move to next file
            file = root2.openNextFile();
          }
          root2.close();
        }
      }
    } else if ((!strncmp(cli_command, "cat", 3) || !strncmp(cli_command, "rm ", 3)) &&
               (strstr(cli_command, "_main.id") || strstr(cli_command, "prefs.json") ||
                strstr(cli_command, "tx_rev"))) {
      Serial.println("  Error: protected file");
    } else if (memcmp(cli_command, "cat", 3) == 0) {

      // get path from command e.g: "cat /contacts3"
      const char *path = &cli_command[4];

      bool is_fs2 = false;
      if (memcmp(path, "UserData/", 9) == 0) {
        path += 8; // skip "UserData"
      } else if (memcmp(path, "ExtraFS/", 8) == 0) {
        path += 7; // skip "ExtraFS"
        is_fs2 = true;
      } else {
        Serial.println("Invalid path provided, must start with UserData/ or ExtraFS/");
        cli_command[0] = 0;
        return;
      }

      // log file content as hex
      if (is_fs2 && !_store->getSecondaryFS()) {
        Serial.println("ExtraFS unavailable");
      } else {
        File file = is_fs2 ? _store->openRead(_store->getSecondaryFS(), path) : _store->openRead(path);
        if (file) {
          uint8_t buffer[128];
          int count;
          while ((count = file.read(buffer, sizeof(buffer))) > 0) {
            mesh::Utils::printHex(Serial, buffer, count);
          }
          Serial.print("\n");
        }
        file.close();
      }

    } else if (memcmp(cli_command, "rm ", 3) == 0) {
      // get path from command e.g: "rm /adv_blobs"
      const char *path = &cli_command[3];
      MESH_DEBUG_PRINTLN("Removing file: %s", path);
      // ensure path is not empty, or root dir
      if(!path || strlen(path) == 0 || strcmp(path, "/") == 0){
        Serial.println("Invalid path provided");
      } else {
      bool is_fs2 = false;
      if (memcmp(path, "UserData/", 9) == 0) {
        path += 8; // skip "UserData"
      } else if (memcmp(path, "ExtraFS/", 8) == 0) {
        path += 7; // skip "ExtraFS"
        is_fs2 = true;
      }

        // remove file
        bool removed;
        if (is_fs2) {
          MESH_DEBUG_PRINTLN("Removing file from ExtraFS: %s", path);
          removed = _store->removeFile(_store->getSecondaryFS(), path);
        } else {
          MESH_DEBUG_PRINTLN("Removing file from UserData: %s", path);
          removed = _store->removeFile(path);
        }
        if(removed){
          Serial.println("File removed");
        } else {
          Serial.println("Failed to remove file");
        }

      }

    } else {
      Serial.println("  Error: unknown command");
    }

    IdentityStore::clearBytes(cli_command, sizeof(cli_command));
    IdentityStore::clearBytes(reply_buf, sizeof(reply_buf));
  }
}

#ifndef ENABLE_USB_INTERFACE
void MyMesh::checkLocalProvisioning() {
  static SerialCommandReader reader;
  if (!reader.read(Serial, cli_command)) return;
#if defined(ETHERNET_ENABLED) || defined(ENABLE_WIFI_INTERFACE)
  if (!strcmp(cli_command, "get tcp")) {
    Serial.println(_serial->networkEnabled() ? "> on" : "> off");
    return;
  }
  if (!strcmp(cli_command, "set tcp on") || !strcmp(cli_command, "set tcp off")) {
    const bool on = !strcmp(cli_command, "set tcp on");
    _serial->setNetworkEnabled(false);
    const bool ok = tcp.set(_store->getPrimaryFS(), on);
    if (ok && on) _serial->setNetworkEnabled(true);
    Serial.println(ok ? "OK" : "Error: TCP off locally, save failed. Check after reboot");
    return;
  }
#endif
  bool accepted = !strcmp(cli_command, "reboot") || !strcmp(cli_command, "get storage") || !strcmp(cli_command, "get radio") || !strcmp(cli_command, "get tx") ||
                  !strncmp(cli_command, "password ", 9) || !strncmp(cli_command, "identity ", 9) ||
                  !strcmp(cli_command, "get public.key") ||
                  !strncmp(cli_command, "set radio ", 10) || !strncmp(cli_command, "set tx ", 7) ||
                  !strcmp(cli_command, "get lora.tx") || !strcmp(cli_command, "get radio.health") ||
                  !strncmp(cli_command, "lora tx ", 8);
#if defined(ENABLE_WIFI_INTERFACE) && defined(THINKNODE_M7) && !defined(BLE_PIN_CODE)
  accepted |= !strncmp(cli_command, "set wifi.", 9) || !strncmp(cli_command, "get wifi.", 9);
#endif
  if (accepted && handleCommand(cli_command, 0, reply_buf, true)) Serial.println(reply_buf);
  else Serial.println("Error: unknown provisioning command");
  IdentityStore::clearBytes(cli_command, sizeof(cli_command));
  IdentityStore::clearBytes(reply_buf, sizeof(reply_buf));
}
#endif

void MyMesh::checkSerialInterface() {
  size_t len = _serial->checkRecvFrame(cmd_frame);
  if (_serialGeneration != _serial->connectionGeneration()) {
    _serialGeneration = _serial->connectionGeneration();
    roomReplyPending = false;
    room_retry_armed = false;
    _iter_started = false;
    clearPendingReqs();
    for (auto& entry : expected_ack_table) entry = {};
    free(sign_data);
    sign_data = nullptr;
    sign_data_len = 0;
  }
  if (roomReplyPending && _serial->roomFrameWritten()) {
    roomReplyPending = false;
    finishInboxReply();
  }
  if (len > 0) {
    handleCmdFrame(len);
  } else if (_iter_started && _serial->isConnected()
             && !_serial->isWriteBusy() // don't spam the Serial Interface too quickly!
  ) {
    ContactInfo contact;
    // A transport can refuse a frame even after reporting ready.
    auto next = _iter;
    if (next.hasNext(this, contact)) {
      if (contact.lastmod >= _iter_filter_since) { // apply the 'since' filter
        if (!writeContactRespFrame(RESP_CODE_CONTACT, contact)) return;
        // Keep edits made during the scan eligible for the next inclusive sync.
        if (contact.lastmod > _most_recent_lastmod && contact.lastmod <= _iter_started_at) {
          _most_recent_lastmod = contact.lastmod; // save for the RESP_CODE_END_OF_CONTACTS frame
        }
      }
      _iter = next;
    } else { // EOF
      out_frame[0] = RESP_CODE_END_OF_CONTACTS;
      memcpy(&out_frame[1], &_most_recent_lastmod,
             4); // include the most recent lastmod, so app can update their 'since'
      if (_serial->writeFrame(out_frame, 5) == 5) _iter_started = false;
    }
  }
}

void MyMesh::loop() {
  BaseChatMesh::loop();
  flushCache();

  if (_cli_rescue) {
    checkCLIRescueCmd();
  } else {
    checkSerialInterface();
#ifndef ENABLE_USB_INTERFACE
    checkLocalProvisioning();
#endif
  }

  if (identityRestored) {
    delay(20);  // Allow the short reply to leave the USB/UART FIFO before reset.
    board.reboot();
  }
  if (dirty_contacts_expiry && millisHasNowPassed(dirty_contacts_expiry)) {
    saveContacts();
  }
}

bool MyMesh::hasPendingWork() const {
  // The M1 loop task stays runnable through both event waits (1024 Hz tick).
  // Keep the last few milliseconds of a pending save awake.
  return _mgr->getOutboundTotal() > 0 ||
         (_iter_started && _serial->isConnected() && !_serial->isWriteBusy()) ||
         (dirty_contacts_expiry && millisHasNowPassed(dirty_contacts_expiry - 4));
}
