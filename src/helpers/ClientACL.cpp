#include "ClientACL.h"
#include <helpers/FileSnapshot.h>
#include <helpers/BaseSerialInterface.h>
#include <helpers/sensors/LPPDataHelpers.h>

void ClientInfo::subscribe(const uint8_t* deltas, uint8_t len, uint32_t now, uint16_t seconds) {
  auto& s = extra.sensor;
  if (!subscribed(now) || len != s.min_deltas_len || memcmp(deltas, s.min_deltas, len)) {
    memset(s.prev_telem, 0, sizeof(s.prev_telem));
  }
  s.expires_at = now + seconds;
  s.min_deltas_len = seconds ? len : 0;
  memcpy(s.min_deltas, deltas, len);
}

bool ClientInfo::subscribed(uint32_t now) {
  auto& s = extra.sensor;
  if (s.min_deltas_len && static_cast<int32_t>(now - s.expires_at) >= 0) s.min_deltas_len = 0;
  return s.min_deltas_len != 0;
}

void ClientInfo::recordTelemetry(const uint8_t* data, uint8_t size) {
  auto& s = extra.sensor;
  for (uint8_t i = 0; i + 2 < s.min_deltas_len;) {
    const uint8_t channel = s.min_deltas[i], type = s.min_deltas[i + 1];
    const uint8_t width = LPPData::getDeltaSize(type);
    auto* previous = &s.prev_telem[i + 2];
    const auto* value = LPPData::findTelemValueRaw(data, size, channel, type);
    if (value) memcpy(previous, value, LPPData::getDataSize(type));
    else memset(previous, 0, width);
    i += 2 + width;
  }
}

static constexpr size_t ClientBytes = PUB_KEY_SIZE + 1 + 4 + 2 + 1 + MAX_PATH_SIZE;

/** Validate all serialized entries before optionally copying them to clients. */
static bool readClients(File& file, ClientInfo* clients = nullptr) {
  if (file.size() % ClientBytes || file.size() > MAX_CLIENTS * ClientBytes) return false;
  uint8_t keys[MAX_CLIENTS][PUB_KEY_SIZE];
  for (size_t i = 0; i < file.size() / ClientBytes; ++i) {
    ClientInfo c{};
    uint16_t reserved;
    if (file.read(keys[i], PUB_KEY_SIZE) != PUB_KEY_SIZE ||
        file.read(&c.permissions, 1) != 1 || !(c.permissions & PERM_ACL_ROLE_MASK) ||
        file.read(reinterpret_cast<uint8_t*>(&c.extra.room.sync_since), 4) != 4 ||
        file.read(reinterpret_cast<uint8_t*>(&reserved), 2) != 2 || reserved ||
        file.read(&c.out_path_len, 1) != 1 ||
        (c.out_path_len != OUT_PATH_UNKNOWN && !mesh::Packet::isValidPathLen(c.out_path_len)) ||
        file.read(c.out_path, MAX_PATH_SIZE) != MAX_PATH_SIZE) return false;
    for (size_t j = 0; j < i; ++j) if (!memcmp(keys[j], keys[i], PUB_KEY_SIZE)) return false;
    if (clients) {
      c.id = mesh::Identity(keys[i]);
      clients[i] = c;
    }
  }
  return true;
}

void ClientACL::load(FILESYSTEM* fs, const mesh::LocalIdentity& self_id) {
  _fs = fs;
  num_clients = 0;
  bool found;
  if (!file_snapshot::load(fs, "/s_contacts", [](File& file) { return readClients(file); },
      [&](File& file) {
        if (!readClients(file, clients)) return false;
        num_clients = file.size() / ClientBytes;
        return true;
      }, found)) file_snapshot::storageError();
  for (int i = 0; i < num_clients; ++i) {
    self_id.calcSharedSecret(clients[i].shared_secret, clients[i].id.pub_key);
  }
}

bool ClientACL::save(FILESYSTEM* fs, bool (*filter)(ClientInfo*)) {
  _fs = fs;
  auto transfer = [&](File& file, bool write) {
    for (int i = 0; i < num_clients; i++) {
      auto c = &clients[i];
      if (c->permissions == 0 || c->shared_login || (filter && !filter(c))) continue;    // skip deleted/transient entries, or by filter function
      uint8_t bytes[ClientBytes]{};
      memcpy(bytes, c->id.pub_key, PUB_KEY_SIZE);
      bytes[PUB_KEY_SIZE] = c->permissions;
      memcpy(bytes + PUB_KEY_SIZE + 1, &c->extra.room.sync_since, 4);
      bytes[PUB_KEY_SIZE + 7] = c->out_path_len;
      memcpy(bytes + PUB_KEY_SIZE + 8, c->out_path, MAX_PATH_SIZE);
      if (write) {
        if (file.write(bytes, sizeof(bytes)) != sizeof(bytes)) return false;
      } else {
        uint8_t stored[ClientBytes];
        if (file.read(stored, sizeof(stored)) != sizeof(stored) ||
            memcmp(stored, bytes, sizeof(bytes))) return false;
      }
    }
    return write || file.position() == file.size();
  };
  return file_snapshot::saveIfChanged(fs, "/s_contacts",
      [&](File& file) { return transfer(file, true); },
      [](File& file) { return readClients(file); },
      [&](File& file) { return transfer(file, false); });
}

bool ClientACL::clear() {
  if (!_fs) return false; // no filesystem, nothing to clear
  if (!file_snapshot::remove(_fs, "/s_contacts")) return false;
  if (beforeRemove) {
    for (int i = 0; i < num_clients; ++i) beforeRemove(clients[i], removalContext);
  }
  memset(clients, 0, sizeof(clients));
  num_clients = 0;
  return true;
}

ClientInfo* ClientACL::getClient(const uint8_t* pubkey, int key_len) {
  for (int i = 0; i < num_clients; i++) {
    if (memcmp(pubkey, clients[i].id.pub_key, key_len) == 0) return &clients[i];  // already known
  }
  return NULL;  // not found
}

ClientInfo* ClientACL::putClient(const mesh::Identity& id, uint8_t init_perms, bool shared_login) {
  uint32_t min_time = 0xFFFFFFFF, min_unsaved_time = 0xFFFFFFFF;
  ClientInfo* oldest = NULL;
  ClientInfo* oldest_unsaved = NULL;
  for (int i = 0; i < num_clients; i++) {
    if (id.matches(clients[i].id)) return &clients[i];  // already known
    if (clients[i].isAdmin()) continue;
    if ((clients[i].permissions == 0 || clients[i].shared_login) && clients[i].last_activity < min_unsaved_time) {
      oldest_unsaved = &clients[i];
      min_unsaved_time = oldest_unsaved->last_activity;
    }
    if (clients[i].last_activity < min_time) {
      oldest = &clients[i];
      min_time = oldest->last_activity;
    }
  }

  ClientInfo* c;
  if (num_clients < MAX_CLIENTS) {
    c = &clients[num_clients++];
  } else {
    c = oldest_unsaved ? oldest_unsaved : (shared_login ? NULL : oldest);  // evict unsaved entries first, shared logins never evict saved ones
    if (c == NULL) return NULL; // every entry is an admin (or saved), so don't evict
    if (beforeRemove) beforeRemove(*c, removalContext);
  }
  memset(c, 0, sizeof(*c));
  c->permissions = init_perms;
  c->shared_login = shared_login;
  c->id = id;
  c->out_path_len = OUT_PATH_UNKNOWN;
  return c;
}

bool ClientACL::applyPermissions(const mesh::LocalIdentity& self_id, const uint8_t* pubkey, int key_len, uint8_t perms,
                                 int* removed) {
  if (key_len <= 0 || key_len > PUB_KEY_SIZE) return false;
  ClientInfo* c;
  if ((perms & PERM_ACL_ROLE_MASK) == PERM_ACL_GUEST) {  // guest role is not persisted in contacts
    c = getClient(pubkey, key_len);
    if (c == NULL) return false;   // partial pubkey not found
    if (beforeRemove) beforeRemove(*c, removalContext);

    num_clients--;   // delete from contacts[]
    int i = c - clients;
    if (removed) *removed = i;
    while (i < num_clients) {
      clients[i] = clients[i + 1];
      i++;
    }
    clients[num_clients] = ClientInfo{};
  } else {
    if (key_len < PUB_KEY_SIZE) return false;   // need complete pubkey when adding/modifying

    mesh::Identity id(pubkey);
    c = putClient(id, 0);
    if (c == NULL) return false; // couldn't put client

    c->permissions = perms;  // update their permissions
    c->shared_login = false;
    self_id.calcSharedSecret(c->shared_secret, pubkey);
  }
  return true;
}

uint8_t ClientACL::replyCapacity(const mesh::Packet& request) {
  // Direct replies are padded to whole blocks. Flood replies include the path in the encrypted data.
  if (request.isRouteFlood()) return MAX_PACKET_PAYLOAD - 2 - CIPHER_BLOCK_SIZE - 5 - request.getPathByteLen();
  return (MAX_FRAME_SIZE - 2) / CIPHER_BLOCK_SIZE * CIPHER_BLOCK_SIZE;
}

uint8_t ClientACL::writeAccessList(uint8_t (&reply)[MAX_PACKET_PAYLOAD], const mesh::Packet& request,
                                   bool adminsOnly) const {
  const uint8_t capacity = replyCapacity(request);
  uint8_t offset = 4;
  for (int i = 0; i < num_clients && offset + 7 <= capacity; ++i) {
    const auto& client = clients[i];
    if (!client.permissions || (adminsOnly && !client.isAdmin())) continue;
    memcpy(reply + offset, client.id.pub_key, 6);
    offset += 6;
    reply[offset++] = client.permissions;
  }
  return offset;
}
