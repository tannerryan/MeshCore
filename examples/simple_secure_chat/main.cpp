#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>

#if defined(NRF52_PLATFORM)
  #include <InternalFileSystem.h>
#elif defined(ESP32)
  #include <LittleFS.h>
#endif

#include <helpers/ArduinoHelpers.h>
#include <helpers/LoRaStorage.h>
#include <helpers/ContactSnapshot.h>
#include <helpers/SerialCommandReader.h>
#include <helpers/UTF8Helpers.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/IdentityStore.h>
#include <RTClib.h>
#include <target.h>

#define FIRMWARE_VER_TEXT FIRMWARE_VERSION " (build: " FIRMWARE_BUILD_DATE ")"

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

#ifndef MAX_CONTACTS
  #define MAX_CONTACTS         100
#endif

#include <helpers/BaseChatMesh.h>
#include <helpers/SettingsValidation.h>
#include "TerminalFlood.h"

#define SEND_TIMEOUT_BASE_MILLIS          500
#define FLOOD_SEND_TIMEOUT_FACTOR         16.0f
#define DIRECT_SEND_PERHOP_FACTOR         6.0f
#define DIRECT_SEND_PERHOP_EXTRA_MILLIS   250

#define  PUBLIC_GROUP_PSK  "izOH6cXN6mrJ5e26oRXNcg=="

/// Parse a leading unsigned decimal number without platform atoi differences.
static uint32_t _atoi(const char* sp) {
  uint32_t n = 0;
  while (*sp && *sp >= '0' && *sp <= '9') {
    n *= 10;
    n += (*sp++ - '0');
  }
  return n;
}

/// Persist terminal identity display, location and radio choices.
struct NodePrefs {
  float airtime_factor;  // Ratio of idle to permitted airtime.
  char node_name[32];
  double node_lat, node_lon;  // Decimal degrees.
  float freq;  // MHz.
  int8_t tx_power_dbm;  // Requested dBm.
  uint8_t share_location;
};

/// Run the local terminal, contact store and mesh callbacks.
class MyMesh : public BaseChatMesh, ContactVisitor {
  FILESYSTEM* _fs;
  Adafruit_LittleFS terminalContacts;
  NodePrefs _prefs;
  float bandwidth = LORA_BW;
  uint8_t sf = LORA_SF, cr = LORA_CR;

  /// Return the current requested frequency, bandwidth, spreading and power.
  LoRaProfile profile() const { return {_prefs.freq, bandwidth, sf, cr, _prefs.tx_power_dbm}; }

  /// Include coordinates in the terminal advert only when location sharing is enabled.
  mesh::Packet* createTerminalAdvert() {
    if (_prefs.share_location) return createSelfAdvert(_prefs.node_name, _prefs.node_lat, _prefs.node_lon);
    return createSelfAdvert(_prefs.node_name);
  }
  PendingAck pending_ack{};
  ChannelDetails* _public;
  ContactInfo* curr_recipient;
  char command[512+10];
  uint8_t tmp_buf[256];
  char hex_buf[512];

  /// Send a peer flood with two bytes per hop.
  void sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay) override {
    terminal_chat::sendOriginFlood(*this, pkt, delay);
  }

  /// Send a group flood with two bytes per hop.
  void sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay) override {
    terminal_chat::sendOriginFlood(*this, pkt, delay);
  }

  /// Return the short contact-role name shown by the terminal.
  const char* getTypeName(uint8_t type) const {
    if (type == ADV_TYPE_CHAT) return "Chat";
    if (type == ADV_TYPE_REPEATER) return "Repeater";
    if (type == ADV_TYPE_ROOM) return "Room";
    return "??";  // unknown
  }

  /// Load the validated contact snapshot, keeping stored encoded paths.
  void loadContacts() {
    if (!m1::mountTerminal(terminalContacts)) m1::storageError();
    File file = contact_snapshot::open(&terminalContacts, "/contacts", validContacts);
    if (file) {
      bool full = false;
      while (!full && file.position() < file.size() - 4) {
        ContactInfo c{};
        uint8_t pub_key[32];
        uint8_t unused;
        uint32_t reserved;

        bool success = (file.read(pub_key, 32) == 32);
        success = success && (file.read((uint8_t *) &c.name, 32) == 32);
        success = success && (file.read(&c.type, 1) == 1);
        success = success && (file.read(&c.flags, 1) == 1);
        success = success && (file.read(&unused, 1) == 1);
        success = success && (file.read((uint8_t *) &reserved, 4) == 4);
        success = success && (file.read((uint8_t *) &c.out_path_len, 1) == 1);
        success = success && (file.read((uint8_t *) &c.last_advert_timestamp, 4) == 4);
        success = success && (file.read(c.out_path, 64) == 64);
        c.gps_lat = c.gps_lon = 0;   // not yet supported

        if (!success) m1::storageError();

        c.name[sizeof(c.name)-1] = 0;
        c.id = mesh::Identity(pub_key);
        c.lastmod = 0;
        if (!addContact(c)) full = true;
      }
      file.close();
    }
  }

  /// Check all saved terminal records before adding any live contact.
  static bool validContacts(File& file) {
    constexpr size_t RecordSize = 140;
    constexpr size_t TypeOffset = 32 + 32;
    constexpr size_t PathLengthOffset = TypeOffset + 1 + 1 + 1 + 4;
    const size_t end = file.size() - 4;
    uint8_t record[RecordSize];
    while (file.position() < end) {
      if (file.read(record, sizeof(record)) != sizeof(record) ||
          ContactInfo::isEmptyKey(record) ||
          record[TypeOffset] == ADV_TYPE_NONE ||
          (record[PathLengthOffset] != OUT_PATH_UNKNOWN &&
           !mesh::Packet::isValidPathLen(record[PathLengthOffset]))) return false;
    }
    return file.position() == end && m1::healthy();
  }

  /// Save a verified contact snapshot and report whether it committed.
  bool saveContacts() {
    const auto write = [&](File& file) {
      ContactsIterator iter = startContactsIterator();
      ContactInfo c;
      uint8_t unused = 0;
      uint32_t reserved = 0;

      while (iter.hasNext(this, c)) {
        bool success = (file.write(c.id.pub_key, 32) == 32);
        success = success && (file.write((uint8_t *) &c.name, 32) == 32);
        success = success && (file.write(&c.type, 1) == 1);
        success = success && (file.write(&c.flags, 1) == 1);
        success = success && (file.write(&unused, 1) == 1);
        success = success && (file.write((uint8_t *) &reserved, 4) == 4);
        success = success && (file.write((uint8_t *) &c.out_path_len, 1) == 1);
        success = success && (file.write((uint8_t *) &c.last_advert_timestamp, 4) == 4);
        success = success && (file.write(c.out_path, 64) == 64);

        if (!success) return false;
      }
      return true;
    };
    return contact_snapshot::save(&terminalContacts, "/contacts", write,
                                  file_snapshot::acceptContents, validContacts);
  }

  bool contactsPending = false;
  uint32_t saveAt = 0;

  /// Schedule contact persistence at the first pending edit deadline.
  void queueContacts() {
    // Keep the first deadline even if adverts keep arriving.
    if (!contactsPending) saveAt = futureMillis(5000);
    contactsPending = true;
  }

  /// Save pending contact edits and report whether the write succeeded.
  bool flushContacts() {
    contactsPending = !saveContacts();
    if (contactsPending) {
      saveAt = futureMillis(300000);
      Serial.println("   Contact save failed. Retrying in five minutes.");
    }
    return !contactsPending;
  }

  /// Advance the mesh clock to a Unix timestamp in seconds.
  void setClock(uint32_t timestamp) {
    uint32_t curr = getRTCClock()->getCurrentTime();
    if (timestamp > curr) {
      getRTCClock()->setCurrentTime(timestamp);
      Serial.println("   (OK - clock set!)");
    } else {
      Serial.println("   (ERR: clock cannot go backwards)");
    }
  }

  /// Import a contact card from the terminal command text.
  void importCard(const char* command) {
    while (*command == ' ') command++;   // skip leading spaces
    if (memcmp(command, "meshcore://", 11) == 0) {
      command += 11;  // skip the prefix
      char *ep = strchr(command, 0);  // find end of string
      while (ep > command) {
        ep--;
        if (mesh::Utils::isHexChar(*ep)) break;  // found tail end of card
        *ep = 0;  // remove trailing spaces and other junk
      }
      int len = strlen(command);
      if (len % 2 == 0) {
        len >>= 1;  // halve, for num bytes
        if (mesh::Utils::fromHex(tmp_buf, len, command)) {
          importContact(tmp_buf, len);
          return;
        }
      }
    }
    Serial.println("   error: invalid format");
  }

protected:
  /// Return the configured ratio of idle to permitted radio airtime.
  float getAirtimeBudgetFactor() const override {
    return _prefs.airtime_factor;
  }

  /// Disable score-based receive delay for terminal traffic.
  int calcRxDelay(float score, uint32_t air_time) const override {
    return 0;  // disable rxdelay
  }

  /// Return the default AGC reset interval in milliseconds.
  int getAGCResetInterval() const override { return settings::DefaultAgcResetSeconds * 1000; }

  /// Allow the terminal to relay otherwise eligible mesh packets.
  bool allowPacketForward(const mesh::Packet* packet) override {
    return true;
  }

  /// Display a discovered contact and schedule its updated record for saving.
  void onDiscoveredContact(ContactInfo& contact, bool is_new, uint8_t path_len, const uint8_t* path) override {

    Serial.printf("ADVERT from -> %s\n", contact.name);
    Serial.printf("  type: %s\n", getTypeName(contact.type));
    Serial.print("   public key: "); mesh::Utils::printHex(Serial, contact.id.pub_key, PUB_KEY_SIZE); Serial.println();

    if (!is_new) queueContacts();
  }

  /// Report a learned route and schedule the contact snapshot.
  void onContactPathUpdated(const ContactInfo& contact) override {
    Serial.printf("PATH to: %s, path_len=%d\n", contact.name, (uint32_t) contact.out_path_len);
    queueContacts();
  }

  /// Match the pending ACK and print the round-trip time.
  bool processAck(const uint8_t* data, ContactInfo*& peer) override {
    if (!consumeAck(pending_ack, data, peer)) return false;
    Serial.printf("   Got ACK! (round trip: %lu millis)\n", _ms->getMillis() - pending_ack.msg_sent);
    return true;
  }

  /// Clear the pending ACK when TX permission changes.
  void onTxPermissionChanged() override {
    BaseChatMesh::onTxPermissionChanged();
    pending_ack.occupied = false;
  }

  /// Print a received peer message and apply an explicit clock-sync request.
  bool onMessageRecv(const ContactInfo& from, mesh::Packet* pkt, uint32_t sender_timestamp, const char *text) override {
    Serial.printf("(%s) MSG -> from %s\n", pkt->isRouteDirect() ? "DIRECT" : "FLOOD", from.name);
    Serial.printf("   %s\n", text);

    if (strcmp(text, "clock sync") == 0) {  // special text command
      setClock(sender_timestamp + 1);
    }
    return true;
  }

  /// Ignore command data in this local terminal role.
  void onCommandDataRecv(const ContactInfo& from, mesh::Packet* pkt, uint32_t sender_timestamp, const char *text) override {
  }

  /// Decline remote CLI commands for this terminal role.
  void onCLICommandRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char *text, char* reply) override {
  }

  /// Acknowledge signed messages without displaying them on the terminal.
  bool onSignedMessageRecv(const ContactInfo& from, mesh::Packet* pkt, uint32_t sender_timestamp, const uint8_t *sender_prefix, const char *text) override {
    return true;
  }

  /// Print a received Public channel message and its route type.
  void onChannelMessageRecv(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t timestamp, const char *text) override {
    if (pkt->isRouteDirect()) {
      Serial.printf("PUBLIC CHANNEL MSG -> (Direct!)\n");
    } else {
      Serial.printf("PUBLIC CHANNEL MSG -> (Flood) hops %d\n", pkt->getPathHashCount());
    }
    Serial.printf("   %s\n", text);
  }

  /// Return no response to unsupported contact requests.
  uint8_t onContactRequest(const ContactInfo& contact, uint32_t sender_timestamp, const uint8_t* data, uint8_t len, uint8_t* reply) override {
    return 0;  // unknown
  }

  /// Ignore unsupported contact responses.
  void onContactResponse(const ContactInfo& contact, const uint8_t* data, uint8_t len) override {
  }

  /// Return the flood ACK timeout in milliseconds from packet airtime.
  uint32_t calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const override {
    return SEND_TIMEOUT_BASE_MILLIS + (FLOOD_SEND_TIMEOUT_FACTOR * pkt_airtime_millis);
  }
  /// Return the direct ACK timeout in milliseconds for the encoded hop count.
  uint32_t calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const override {
    uint8_t path_hash_count = path_len & 63;
    return SEND_TIMEOUT_BASE_MILLIS + 
         ( (pkt_airtime_millis*DIRECT_SEND_PERHOP_FACTOR + DIRECT_SEND_PERHOP_EXTRA_MILLIS) * (path_hash_count + 1));
  }

  /// Tell the local operator that the expected ACK did not arrive in time.
  void onSendTimeout() override {
    pending_ack.occupied = false;
    Serial.println("   ERROR: timed out, no ACK.");
  }

public:
  /// Allocate process-lifetime scheduling helpers and initialize terminal defaults.
  MyMesh(mesh::Radio& radio, StdRNG& rng, mesh::RTCClock& rtc, SimpleMeshTables& tables)
     : BaseChatMesh(radio, *new ArduinoMillis(), rng, rtc, *new StaticPoolPacketManager(16), tables)
  {
    memset(&_prefs, 0, sizeof(_prefs));
    _prefs.airtime_factor = 1.0;
    _prefs.freq = LORA_FREQ;
    _prefs.tx_power_dbm = LORA_TX_POWER;

    command[0] = 0;
    curr_recipient = NULL;
  }

  /// Load validated identity, settings and contacts, then apply the saved radio profile.
  void begin(FILESYSTEM& fs) {
    _fs = &fs;

  #if defined(NRF52_PLATFORM)
    IdentityStore store(fs, "");
  #else
    IdentityStore store(fs, "/identity");
  #endif
    if (!store.loadOrCreateMain(self_id, radio_new_identity)) {
      file_snapshot::storageError();
    }

    makeFactoryNodeName(_prefs.node_name, "Terminal", self_id.pub_key);

    bool restore = false;
    const char* paths[] = {"/node_prefs", "/node_prefs.bak"};
    bool damaged = false;
    for (const char* path : paths) {
      if (file_snapshot::missing(_fs, path)) continue;
      File file = _fs->open(path);
      damaged = true;
      if (!file) continue;
      const auto state = readPrefs(file, _prefs, bandwidth, sf, cr);
      file.close();
      if (state != lora::State::Fault) {
        _prefs.node_name[sizeof(_prefs.node_name) - 1] = 0;
        restore = path == paths[0] && state == lora::State::On && !lora::revoked(_fs, "/node_prefs");
        damaged = false;
        break;
      }
    }
    if (damaged) m1::storageError();
    if (!airtime::validFactor(_prefs.airtime_factor)) {
      _prefs.airtime_factor = airtime::MaxFactor;
      restore = false;
    }
    BaseChatMesh::begin();
    loadContacts();
    radio_driver.configure(profile(), restore);
    _public = addChannel("Public", PUBLIC_GROUP_PSK);
  }

  /// Classify a complete terminal preference record and its permission trailer.
  static lora::State readPrefs(File& file, NodePrefs& prefs, float& bw, uint8_t& spread, uint8_t& coding) {
    constexpr size_t OffSize = sizeof(prefs) + sizeof(bw) + 2 + lora::TailSize;
    if ((file.size() != OffSize && file.size() != OffSize + lora::BindingSize) ||
        file.read(reinterpret_cast<uint8_t*>(&prefs), sizeof(prefs)) != sizeof(prefs) ||
        file.read(reinterpret_cast<uint8_t*>(&bw), sizeof(bw)) != sizeof(bw) ||
        file.read(&spread, 1) != 1 || file.read(&coding, 1) != 1 || prefs.share_location > 1 ||
        !settings::inRange(prefs.node_lat, -90, 90) || !settings::inRange(prefs.node_lon, -180, 180)) {
      return lora::State::Fault;
    }
    LoRaProfile p{prefs.freq, bw, spread, coding, prefs.tx_power_dbm};
    auto state = lora::verify(file, lora::seed("terminal", p));
    return state == lora::State::Unknown ? lora::State::Fault : state;
  }

  /// Verify and commit terminal preferences with their current TX grant.
  bool savePrefs(bool confirm = false) {
    radio_driver.checkProfile(profile());
    return lora::save(_fs, "/node_prefs", "terminal", profile(), confirm || radio_driver.txGranted(),
        [&](Stream& file) {
          return file.write(reinterpret_cast<const uint8_t*>(&_prefs), sizeof(_prefs)) == sizeof(_prefs) &&
                 file.write(reinterpret_cast<const uint8_t*>(&bandwidth), sizeof(bandwidth)) == sizeof(bandwidth) &&
                 file.write(sf) == 1 && file.write(cr) == 1;
        }, nullptr, [](File& prior, const char*) {
          NodePrefs prefs;
          float bw;
          uint8_t spread, coding;
          return readPrefs(prior, prefs, bw, spread, coding);
        });
  }

  /// Print the terminal name, full public key and help hint.
  void showWelcome() {
    Serial.println("===== MeshCore Chat Terminal =====");
    Serial.println();
    Serial.printf("WELCOME  %s\n", _prefs.node_name);
    mesh::Utils::printHex(Serial, self_id.pub_key, PUB_KEY_SIZE);
    Serial.println();
    Serial.println("   (enter 'help' for basic commands)");
    Serial.println();
  }

  /// Print one contact with its relative last-advert time.
  void onContactVisit(const ContactInfo& contact) override {
    Serial.printf("   %s - ", contact.name);
    char tmp[40];
    int32_t secs = contact.last_advert_timestamp - getRTCClock()->getCurrentTime();
    AdvertTimeHelper::formatRelativeTimeDiff(tmp, sizeof(tmp), secs, false);
    Serial.println(tmp);
  }

  /// Execute one local console command and print its result.
  void handleCommand(const char* command) {
    while (*command == ' ') command++;  // skip leading spaces

    char reply[80];
    if (lora::command(radio_driver, _fs, "/node_prefs", "terminal",
                      profile(), command, reply, true,
                      [&](bool enable) { return savePrefs(enable); })) {
      Serial.println(reply);
    } else if (!strcmp(command, "get radio")) {
      Serial.printf("> %s,", StrHelper::ftoa(_prefs.freq));
      Serial.printf("%s,%d,%d\n", StrHelper::ftoa3(bandwidth), sf, cr);
    } else if (!strcmp(command, "get tx")) {
      Serial.printf("> %d\n", int(_prefs.tx_power_dbm));
    } else if (!_radio->txAllowed() && (!strncmp(command, "send ", 5) ||
               !strncmp(command, "public ", 7) || !strcmp(command, "advert"))) {
      Serial.println("Error: LoRa TX off");
    } else if (memcmp(command, "send ", 5) == 0) {
      if (curr_recipient) {
        const char *text = &command[5];
        if (curr_recipient->type == ADV_TYPE_ROOM && (!*text || strlen(text) > MAX_POST_TEXT_LEN)) {
          Serial.println("   ERROR: room posts require 1 to 151 bytes.");
          return;
        }
        uint32_t est_timeout;

        uint32_t expected_ack_crc;
        int result = sendMessage(*curr_recipient, getRTCClock()->getCurrentTime(), 0, text, expected_ack_crc, est_timeout);
        if (result == MSG_SEND_FAILED) {
          Serial.println("   ERROR: unable to send.");
        } else {
          pending_ack = {uint32_t(_ms->getMillis()), expected_ack_crc, curr_recipient->id, true};
          Serial.printf("   (message sent - %s)\n", result == MSG_SEND_SENT_FLOOD ? "FLOOD" : "DIRECT");
        }
      } else {
        Serial.println("   ERROR: no recipient selected (use 'to' cmd).");
      }
    } else if (memcmp(command, "public ", 7) == 0) {  // send GroupChannel msg
      uint8_t temp[5+MAX_TEXT_LEN+32];
      uint32_t timestamp = getRTCClock()->getCurrentTime();
      memcpy(temp, &timestamp, 4);   // mostly an extra blob to help make packet_hash unique
      temp[4] = 0;  // attempt and flags

      snprintf((char *) &temp[5], MAX_TEXT_LEN + 1, "%s: %s", _prefs.node_name, &command[7]);

      const size_t len = mesh::validUtf8PrefixLength((char *) &temp[5], MAX_TEXT_LEN);
      auto pkt = createGroupDatagram(PAYLOAD_TYPE_GRP_TXT, _public->channel, temp, 5 + len);
      if (pkt) {
        terminal_chat::sendOriginFlood(*this, pkt, uint32_t{0});
        Serial.println("   Sent.");
      } else {
        Serial.println("   ERROR: unable to send");
      }
    } else if (memcmp(command, "list", 4) == 0) {  // show Contact list, by most recent
      int n = 0;
      if (command[4] == ' ') {  // optional param, last 'N'
        n = atoi(&command[5]);
      }
      scanRecentContacts(n, this);
    } else if (strcmp(command, "clock") == 0) {    // show current time
      uint32_t now = getRTCClock()->getCurrentTime();
      DateTime dt = DateTime(now);
      Serial.printf(   "%02d:%02d - %d/%d/%d UTC\n", dt.hour(), dt.minute(), dt.day(), dt.month(), dt.year());
    } else if (memcmp(command, "time ", 5) == 0) {  // set time (to epoch seconds)
      uint32_t secs = _atoi(&command[5]);
      setClock(secs);
    } else if (memcmp(command, "to ", 3) == 0) {  // set current recipient
      curr_recipient = searchContactsByPrefix(&command[3]);
      if (curr_recipient) {
        Serial.printf("   Recipient %s now selected.\n", curr_recipient->name);
      } else {
        Serial.println("   Error: Name prefix not found.");
      }
    } else if (strcmp(command, "to") == 0) {    // show current recipient
      if (curr_recipient) {
         Serial.printf("   Current: %s\n", curr_recipient->name);
      } else {
         Serial.println("   Err: no recipient selected");
      }
    } else if (strcmp(command, "get advert.loc") == 0) {
      Serial.println(_prefs.share_location ? "> prefs" : "> none");
    } else if (strcmp(command, "get dutycycle") == 0) {
      char reply[24];
      airtime::formatDutyCycle(reply, "> ", _prefs.airtime_factor);
      Serial.println(reply);
    } else if (strcmp(command, "advert") == 0) {
      auto pkt = createTerminalAdvert();
      if (pkt) {
        sendZeroHop(pkt);
        Serial.println("   (advert sent, zero hop).");
      } else {
        Serial.println("   ERR: unable to send");
      }
    } else if (strcmp(command, "reset path") == 0) {
      if (curr_recipient) {
        resetPathTo(*curr_recipient);
        if (flushContacts()) Serial.println("   Done.");
      }
    } else if (memcmp(command, "card", 4) == 0) {
      Serial.printf("Hello %s\n", _prefs.node_name);
      auto pkt = createTerminalAdvert();
      if (pkt) {
        uint8_t len =  pkt->writeTo(tmp_buf);
        releasePacket(pkt);  // undo the obtainNewPacket()

        mesh::Utils::toHex(hex_buf, tmp_buf, len);
        Serial.println("Your MeshCore biz card:");
        Serial.print("meshcore://"); Serial.println(hex_buf);
        Serial.println();
      } else {
        Serial.println("  Error");
      }
    } else if (memcmp(command, "import ", 7) == 0) {
      importCard(&command[7]);
    } else if (memcmp(command, "set ", 4) == 0) {
      const char* config = &command[4];
      if (!strncmp(config, "dutycycle ", 10)) {
        float factor;
        if (!airtime::parseDutyCycle(config + 10, factor)) {
          Serial.println("Error: dutycycle must be 0.1-100");
          return;
        }
        _prefs.airtime_factor = factor;
        if (savePrefs()) {
          char reply[24];
          airtime::formatDutyCycle(reply, "OK - ", factor);
          Serial.println(reply);
        } else {
          Serial.println("Error: save failed");
        }
      } else if (memcmp(config, "name ", 5) == 0) {
        StrHelper::strncpy(_prefs.node_name, &config[5], sizeof(_prefs.node_name));
        Serial.println(savePrefs() ? "  OK" : "Error: save failed");
      } else if (memcmp(config, "lat ", 4) == 0) {
        if (settings::parseDecimal(config + 4, -90, 90, _prefs.node_lat)) {
          Serial.println(savePrefs() ? "  OK" : "Error: save failed");
        } else {
          Serial.println("Error: latitude must be -90 to 90");
        }
      } else if (memcmp(config, "lon ", 4) == 0) {
        if (settings::parseDecimal(config + 4, -180, 180, _prefs.node_lon)) {
          Serial.println(savePrefs() ? "  OK" : "Error: save failed");
        } else {
          Serial.println("Error: longitude must be -180 to 180");
        }
      } else if (!strncmp(config, "advert.loc ", 11)) {
        const char* policy = config + 11;
        if (!strcmp(policy, "none") || !strcmp(policy, "prefs")) {
          const bool share = !strcmp(policy, "prefs");
          const uint8_t previous = _prefs.share_location;
          _prefs.share_location = share;
          const bool saved = savePrefs();
          if (!saved && share) _prefs.share_location = previous;
          Serial.println(saved ? "  OK" : "Error: save failed");
        } else {
          Serial.println("Error: use none or prefs");
        }
      } else if (!strncmp(config, "radio ", 6) || !strncmp(config, "freq ", 5) || !strncmp(config, "tx ", 3)) {
        LoRaProfile p = profile();
        char* end;
        bool valid;
        if (!strncmp(config, "radio ", 6)) {
          valid = p.parse(config + 6);
        } else if (!strncmp(config, "freq ", 5)) {
          p.freq = strtof(config + 5, &end);
          valid = !*end && LoRaProfile::validFrequency(p.freq);
        } else {
          long power = strtol(config + 3, &end, 10);
          valid = !*end && end != config + 3 && power >= -9 && power <= 22;
          p.power = power;
        }
        if (!valid) {
          Serial.println("Error: invalid setting");
          return;
        }
        _prefs.freq = p.freq;
        _prefs.tx_power_dbm = p.power;
        bandwidth = p.bw;
        sf = p.sf;
        cr = p.cr;
        Serial.println(savePrefs() ? "OK - reboot to apply" : "Error: save failed, check after reboot");
      } else {
        Serial.printf("  ERROR: unknown config: %s\n", config);
      }
    } else if (memcmp(command, "ver", 3) == 0) {
      Serial.println(FIRMWARE_VER_TEXT);
    } else if (memcmp(command, "help", 4) == 0) {
      Serial.println("Commands:");
      Serial.println("   set {name|lat|lon|freq|tx} {value}");
      Serial.println("   get dutycycle | set dutycycle <percent>");
      Serial.println("   get advert.loc | set advert.loc {none|prefs}");
      Serial.println("   card");
      Serial.println("   import {biz card}");
      Serial.println("   clock");
      Serial.println("   time <epoch-seconds>");
      Serial.println("   list {n}");
      Serial.println("   to <recipient name or prefix>");
      Serial.println("   to");
      Serial.println("   send <text>");
      Serial.println("   set radio <MHz>,<kHz>,<SF>,<CR>");
      Serial.println("   get radio | get tx | get radio.health | get lora.tx");
      Serial.println("   lora tx confirm | lora tx off");
      Serial.println("   advert");
      Serial.println("   reset path");
      Serial.println("   public <text>");
    } else {
      Serial.print("   ERROR: unknown command: "); Serial.println(command);
    }
  }

  /// Service mesh traffic, pending contact saves and the local console.
  void loop() {
    BaseChatMesh::loop();
    if (contactsPending && millisHasNowPassed(saveAt)) flushContacts();

    static SerialCommandReader reader;
    if (reader.read(Serial, command)) handleCommand(command);
  }
};

StdRNG fast_rng;
SimpleMeshTables tables;
MyMesh the_mesh(radio_driver, fast_rng, rtc_clock, tables);

/// Initialize the board, radio, identity store and terminal console.
void setup() {
  Serial.begin(115200);

  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

  radio_init();

  fast_rng.begin(radio_driver.getRngSeed());

#if defined(NRF52_PLATFORM)
  mountNrf52Filesystem(InternalFS);
  the_mesh.begin(InternalFS);
#else
  #error "need to define filesystem"
#endif

  the_mesh.showWelcome();

}

/// Service terminal traffic, the mesh clock and an optional watchdog.
void loop() {
  the_mesh.loop();
  rtc_clock.tick();
#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif
}
