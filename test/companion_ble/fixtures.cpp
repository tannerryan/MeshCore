#include "helpers/MultiSerialInterface.h"
#include "helpers/TxtDataHelpers.h"
#include "helpers/nrf52/SerialBLEInterface.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace {

// Legacy contact replies share the sender prefix, path length and type offset.
constexpr uint8_t contactReply = 7;
const Bytes firstMessage = { contactReply, 1, 2, 3, 4, 5, 6, 0xff, TXT_TYPE_SIGNED_PLAIN,
                             101, 0, 0, 0, 8, 9, 10, 11, 'A' };
const Bytes secondMessage = { contactReply, 1, 2, 3, 4, 5, 6, 0xff, TXT_TYPE_PLAIN, 102, 0, 0, 0, 'B' };

/// Supply app state and contacts for the production poll and handlers.
struct MyMesh {
  struct Frame {
    uint8_t buf[MAX_FRAME_SIZE]{};
    size_t len;
    Frame(const Bytes &data) : len(data.size()) {
      assert(len <= sizeof(buf));
      std::copy(data.begin(), data.end(), buf);
    }
    /// Classify only the legacy contact frames used in this fixture.
    bool isSignedPost() const {
      return len >= 13 && buf[0] == contactReply && buf[8] == TXT_TYPE_SIGNED_PLAIN;
    }
  };
  struct Listener {
    std::vector<size_t> inboxSizes;
    void onQueueSizeChanged(size_t size) { inboxSizes.push_back(size); }
  } listener;
  struct ContactInfo {
    uint32_t lastmod = 7;
  };
  struct Iterator {
    bool hasContact = true;
    bool hasNext(MyMesh *, ContactInfo &) {
      const bool result = hasContact;
      hasContact = false;
      return result;
    }
  } _iter;
  struct Clock {
    uint32_t getCurrentTime() const { return 9; }
  } clock;

  MultiSerialInterface *_serial;
  Frame offline_queue[2] = { firstMessage, secondMessage };
  size_t offline_queue_len = 2;
  uint8_t cmd_frame[MAX_FRAME_SIZE] = {};
  uint8_t out_frame[MAX_FRAME_SIZE] = {};
  Listener *_listener = &listener;
  uint32_t _serialGeneration = 0;
  bool _iter_started = false;
  bool roomReplyPending = false;
  bool room_retry_armed = false;
  uint32_t _iter_filter_since = 0;
  int expected_ack_table[2] = {};
  void *sign_data = nullptr;
  size_t sign_data_len = 0;
  uint32_t _most_recent_lastmod = 0;
  uint32_t _iter_started_at = 0;

  explicit MyMesh(MultiSerialInterface *serial) : _serial(serial) {}

  void clearPendingReqs() {}
  /// Model local dequeue and notification only. No cursor is stored.
  void finishInboxReply() {
    assert(offline_queue_len);
    if (--offline_queue_len) offline_queue[0] = offline_queue[1];
    _listener->onQueueSizeChanged(offline_queue_len);
  }
  bool writeContactRespFrame(uint8_t code, const ContactInfo &contact) {
    const uint8_t reply[] = { code, static_cast<uint8_t>(contact.lastmod) };
    return _serial->writeFrame(reply, sizeof(reply)) == sizeof(reply);
  }
  size_t getNumContacts() const { return 1; }
  Iterator startContactsIterator() const { return {}; }
  Clock *getRTCClock() { return &clock; }
  void writeErrFrame(uint8_t);
  void checkSerialInterface();
  void handleCmdFrame(size_t);
};

#include "companion.inc"

constexpr uint16_t handle = 1;
const Bytes contactsStart = { RESP_CODE_CONTACTS_START, 1, 0, 0, 0 };
const Bytes contact = { RESP_CODE_CONTACT, 7 };

/// Drive a real BLE adapter through its registered stack callbacks.
struct Fixture {
  SerialBLEInterface transport;
  MultiSerialInterface manager;
  MyMesh mesh{ &manager };

  Fixture() {
    char name[] = "Fixture";
    transport.begin("MeshCore-", name, 123456);
    assert(manager.addInterface(InterfaceType::Bluetooth, &transport));
    manager.enable();
    event(BLE_GAP_EVT_CONNECTED);
    event(BLE_GAP_EVT_CONN_SEC_UPDATE);
    g_mock_millis = 1000;
  }

  void event(int id) {
    ble_evt_t event{};
    event.header.evt_id = id;
    event.evt.common_evt.conn_handle = handle;
    Bluefruit.onEvent(&event);
  }

  void receive(uint8_t command) {
    BLEUart::inbound.push_back(command);
    BLEUart::onReceive(handle);
  }

  void poll(unsigned advance = 0) {
    g_mock_millis += advance;
    manager.loop();
    mesh.checkSerialInterface();
  }

  void retainInbox() const {
    assert(mesh.offline_queue_len == 2);
    assert(Bytes(mesh.offline_queue[0].buf, mesh.offline_queue[0].buf + mesh.offline_queue[0].len) ==
           firstMessage);
    assert(Bytes(mesh.offline_queue[1].buf, mesh.offline_queue[1].buf + mesh.offline_queue[1].len) ==
           secondMessage);
    assert(mesh.listener.inboxSizes.empty());
  }

  void retireFirstMessage() const {
    assert(mesh.offline_queue_len == 1);
    assert(Bytes(mesh.offline_queue[0].buf, mesh.offline_queue[0].buf + mesh.offline_queue[0].len) ==
           secondMessage);
    assert(mesh.listener.inboxSizes == std::vector<size_t>{ 1 });
  }

  /// The plain contact behind the signed head retires on local queue acceptance.
  void fetchSecondMessage() {
    retireFirstMessage();
    const size_t count = BLEUart::accepted.size();
    receive(CMD_SYNC_NEXT_MESSAGE);
    poll();
    assert(mesh.offline_queue_len == 0);
    assert(mesh.listener.inboxSizes == (std::vector<size_t>{ 1, 0 }));
    assert(BLEUart::accepted.size() == count);
    poll();
    assert(BLEUart::accepted.size() == count + 1 && BLEUart::accepted.back() == secondMessage);
  }

  /// A blocked predecessor and a blocked room reply share the eight-attempt bound.
  void exhaustRetries(const Bytes &head) {
    for (size_t attempt = 1; attempt < 8; ++attempt) {
      poll(249);
      assert(BLEUart::attempts.size() == attempt && BLEUart::attempts.back() == head);
      assert(BLEUart::accepted.empty() && Bluefruit.disconnects.empty());
      retainInbox();
      poll(1);
    }
    assert(BLEUart::attempts == std::vector<Bytes>(8, head));
    assert(BLEUart::accepted.empty());
    assert(Bluefruit.disconnects == std::vector<uint16_t>{ handle });
    poll(250);
    assert(BLEUart::attempts.size() == 8);
    retainInbox();
  }

  void startQueuedFetch() {
    receive(CMD_GET_CONTACTS);
    poll();
    assert(mesh._iter_started);
    BLEUart::limits[RESP_CODE_CONTACTS_START] = 0;
    receive(CMD_SYNC_NEXT_MESSAGE);
    poll();
    receive(CMD_GET_DEVICE_TIME);
    retainInbox();
  }

  void freshAuthorizedFetch() {
    retainInbox();
    receive(CMD_SYNC_NEXT_MESSAGE);
    poll();
    retainInbox();
    poll();
    retireFirstMessage();
    assert(!BLEUart::accepted.empty() && BLEUart::accepted.back() == firstMessage);
    const auto count = BLEUart::accepted.size();
    poll();
    poll();
    retireFirstMessage();
    assert(BLEUart::accepted.size() == count);
    assert(std::count(BLEUart::accepted.begin(), BLEUart::accepted.end(), firstMessage) == 1);
  }

  void checkContactsAndCommandResume() {
    const auto count = BLEUart::accepted.size();
    receive(CMD_GET_DEVICE_TIME);
    poll();
    receive(CMD_GET_CONTACTS);
    poll();
    for (int i = 0; i < 3; ++i)
      poll();
    assert(BLEUart::accepted.size() == count + 4);
    assert(BLEUart::accepted[count][0] == RESP_CODE_CURR_TIME);
    assert(BLEUart::accepted[count + 1][0] == RESP_CODE_CONTACTS_START);
    assert(BLEUart::accepted[count + 2] == contact);
    assert(BLEUart::accepted[count + 3][0] == RESP_CODE_END_OF_CONTACTS);
  }
};

void transientRefusal() {
  Fixture f;
  f.startQueuedFetch();
  assert(BLEUart::attempts.size() == 1);
  f.poll(249);
  assert(BLEUart::attempts.size() == 1);
  f.poll(1);
  assert(BLEUart::attempts.size() == 2);
  BLEUart::limits.erase(RESP_CODE_CONTACTS_START);
  f.poll(250);
  assert(BLEUart::attempts.size() == 3);
  assert(BLEUart::accepted.size() == 1);
  assert(BLEUart::accepted[0][0] == RESP_CODE_CONTACTS_START);
  f.retainInbox();

  BLEUart::limits[firstMessage[0]] = 0;
  f.poll();
  assert(BLEUart::attempts.size() == 4);
  f.poll(249);
  assert(BLEUart::attempts.size() == 4);
  f.poll(1);
  assert(BLEUart::attempts.size() == 5);
  f.retainInbox();
  BLEUart::limits.erase(firstMessage[0]);
  f.poll(250);
  f.retireFirstMessage();
  assert(BLEUart::accepted.size() == 2 && BLEUart::accepted[1] == firstMessage);
  for (int i = 0; i < 3; ++i)
    f.poll();
  assert(BLEUart::accepted.size() == 5);
  assert(BLEUart::accepted[2][0] == RESP_CODE_CURR_TIME);
  assert(BLEUart::accepted[3] == contact);
  assert(BLEUart::accepted[4][0] == RESP_CODE_END_OF_CONTACTS);
  f.fetchSecondMessage();
  assert(Bluefruit.disconnects.empty());
}

void persistentPredecessor() {
  Fixture f;
  f.startQueuedFetch();
  f.exhaustRetries(contactsStart);
  assert(!f.transport.isConnected());
  assert(f.transport.isEnabled());
  assert(Bluefruit.Advertising.restart);
  assert(!f.mesh._iter_started);
  f.retainInbox();

  f.event(BLE_GAP_EVT_CONN_SEC_UPDATE);
  f.poll(250);
  assert(!f.transport.isConnected());
  assert(BLEUart::attempts.size() == 8);
  assert(BLEUart::accepted.empty());
  f.event(BLE_GAP_EVT_DISCONNECTED);
  f.event(BLE_GAP_EVT_CONNECTED);
  f.receive(CMD_SYNC_NEXT_MESSAGE);
  f.poll();
  f.retainInbox();
  assert(BLEUart::attempts.size() == 8);

  BLEUart::limits.clear();
  f.event(BLE_GAP_EVT_CONN_SEC_UPDATE);
  f.freshAuthorizedFetch();
  assert(BLEUart::attempts.size() == 9);
  assert(BLEUart::attempts.back() == firstMessage);
  f.fetchSecondMessage();
  f.checkContactsAndCommandResume();
}

void partialPredecessor() {
  Fixture f;
  f.startQueuedFetch();
  BLEUart::limits[RESP_CODE_CONTACTS_START] = 1;
  f.poll(250);
  assert(BLEUart::attempts.size() == 2);
  assert(BLEUart::accepted == std::vector<Bytes>{ Bytes{ RESP_CODE_CONTACTS_START } });
  assert(Bluefruit.disconnects == std::vector<uint16_t>{ handle });
  assert(!f.transport.isConnected());
  f.retainInbox();
  f.event(BLE_GAP_EVT_DISCONNECTED);
  f.event(BLE_GAP_EVT_CONNECTED);
  f.event(BLE_GAP_EVT_CONN_SEC_UPDATE);
  BLEUart::limits.clear();
  f.freshAuthorizedFetch();
  assert(BLEUart::attempts.size() == 3);
}

void ordinaryRefusal() {
  Fixture f;
  BLEUart::limits[RESP_CODE_CONTACTS_START] = 0;
  f.receive(CMD_GET_CONTACTS);
  f.poll();
  for (int i = 0; i < 4; ++i)
    f.poll(250);
  assert(BLEUart::attempts.size() == 4);
  assert(Bluefruit.disconnects.empty());
  f.retainInbox();
  BLEUart::limits.clear();
  f.poll(250);
  assert(BLEUart::accepted.size() == 1);
  assert(BLEUart::accepted[0][0] == RESP_CODE_CONTACTS_START);
}

void refusalAtTickZero() {
  Fixture f;
  g_mock_millis = 0;
  f.startQueuedFetch();
  f.poll(249);
  assert(BLEUart::attempts.size() == 1);
  f.poll(1);
  assert(BLEUart::attempts.size() == 2);
}

void trackedFailure(std::string_view mode) {
  Fixture f;
  f.receive(CMD_SYNC_NEXT_MESSAGE);
  f.poll();
  f.retainInbox();

  if (mode == "partial") {
    BLEUart::limits[firstMessage[0]] = 1;
    f.poll();
    assert(BLEUart::attempts == std::vector<Bytes>{ firstMessage });
    assert(BLEUart::accepted == std::vector<Bytes>{ Bytes{ firstMessage[0] } });
  } else if (mode == "mtu") {
    Bluefruit.link.mtu = firstMessage.size() + 2;
    f.poll();
    assert(BLEUart::attempts.empty() && BLEUart::accepted.empty());
  } else {
    BLEUart::limits[firstMessage[0]] = 0;
    f.poll();
    assert(BLEUart::attempts.size() == 1);
    if (mode == "reconnect") {
      f.event(BLE_GAP_EVT_DISCONNECTED);
      f.event(BLE_GAP_EVT_CONNECTED);
      f.event(BLE_GAP_EVT_CONN_SEC_UPDATE);
      f.poll(250);
      assert(BLEUart::attempts.size() == 1);
    } else {
      f.exhaustRetries(firstMessage);
    }
  }

  f.retainInbox();
  f.poll();
  if (mode != "reconnect") {
    assert(Bluefruit.disconnects == std::vector<uint16_t>{ handle });
    assert(!f.transport.isConnected());
    f.event(BLE_GAP_EVT_CONN_SEC_UPDATE);
    assert(!f.transport.isConnected());
    f.event(BLE_GAP_EVT_DISCONNECTED);
    f.event(BLE_GAP_EVT_CONNECTED);
    f.event(BLE_GAP_EVT_CONN_SEC_UPDATE);
  } else {
    assert(Bluefruit.disconnects.empty());
  }
  if (mode != "partial") assert(BLEUart::accepted.empty());
  BLEUart::limits.clear();
  Bluefruit.link.mtu = 179;
  f.freshAuthorizedFetch();
}

} // namespace

int main(int argc, char **argv) {
  assert(argc == 2);
  const std::string_view mode(argv[1]);
  if (mode == "transient")
    transientRefusal();
  else if (mode == "persistent")
    persistentPredecessor();
  else if (mode == "partial-predecessor")
    partialPredecessor();
  else if (mode == "ordinary")
    ordinaryRefusal();
  else if (mode == "tick-zero")
    refusalAtTickZero();
  else
    trackedFailure(mode);
  std::printf("%s passed\n", argv[1]);
}
