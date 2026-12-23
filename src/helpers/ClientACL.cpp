#include "ClientACL.h"
#include <helpers/FileSnapshot.h>

/** Validate all serialized entries before optionally copying them to clients. */
static bool readClients(File& file, ClientInfo* clients = nullptr) {
  constexpr unsigned size = 136;
  if (file.size() % size || file.size() > MAX_CLIENTS * size) return false;
  uint8_t keys[MAX_CLIENTS][PUB_KEY_SIZE];
  for (size_t i = 0; i < file.size() / size; ++i) {
    ClientInfo c{};
    uint16_t reserved;
    if (file.read(keys[i], PUB_KEY_SIZE) != PUB_KEY_SIZE ||
        file.read(&c.permissions, 1) != 1 || !(c.permissions & PERM_ACL_ROLE_MASK) ||
        file.read(reinterpret_cast<uint8_t*>(&c.extra.room.sync_since), 4) != 4 ||
        file.read(reinterpret_cast<uint8_t*>(&reserved), 2) != 2 || reserved ||
        file.read(&c.out_path_len, 1) != 1 ||
        (c.out_path_len != OUT_PATH_UNKNOWN && !mesh::Packet::isValidPathLen(c.out_path_len)) ||
        file.read(c.out_path, MAX_PATH_SIZE) != MAX_PATH_SIZE ||
        file.read(c.shared_secret, PUB_KEY_SIZE) != PUB_KEY_SIZE) return false;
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
        num_clients = file.size() / 136;
        return true;
      }, found)) file_snapshot::storageError();
  for (int i = 0; i < num_clients; ++i) {
    self_id.calcSharedSecret(clients[i].shared_secret, clients[i].id.pub_key);
  }
}

bool ClientACL::save(FILESYSTEM* fs, bool (*filter)(ClientInfo*)) {
  _fs = fs;
  return file_snapshot::save(_fs, "/s_contacts", [&](File& file) {
    uint8_t unused[2];
    memset(unused, 0, sizeof(unused));

    for (int i = 0; i < num_clients; i++) {
      auto c = &clients[i];
      if (c->permissions == 0 || c->shared_login || (filter && !filter(c))) continue;    // skip deleted/transient entries, or by filter function

      bool success = (file.write(c->id.pub_key, 32) == 32);
      success = success && (file.write((uint8_t *) &c->permissions, 1) == 1);
      success = success && (file.write((uint8_t *) &c->extra.room.sync_since, 4) == 4);
      success = success && (file.write(unused, 2) == 2);
      success = success && (file.write((uint8_t *)&c->out_path_len, 1) == 1);
      success = success && (file.write(c->out_path, 64) == 64);
      success = success && (file.write(c->shared_secret, PUB_KEY_SIZE) == PUB_KEY_SIZE);

      if (!success) return false;
    }
    return true;
  }, [](File& file) { return readClients(file); });
}

bool ClientACL::clear() {
  if (!_fs) return false; // no filesystem, nothing to clear
  if (!file_snapshot::remove(_fs, "/s_contacts")) return false;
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
  }
  memset(c, 0, sizeof(*c));
  c->permissions = init_perms;
  c->shared_login = shared_login;
  c->id = id;
  c->out_path_len = OUT_PATH_UNKNOWN;
  return c;
}

bool ClientACL::applyPermissions(const mesh::LocalIdentity& self_id, const uint8_t* pubkey, int key_len, uint8_t perms) {
  if (key_len <= 0 || key_len > PUB_KEY_SIZE) return false;
  ClientInfo* c;
  if ((perms & PERM_ACL_ROLE_MASK) == PERM_ACL_GUEST) {  // guest role is not persisted in contacts
    c = getClient(pubkey, key_len);
    if (c == NULL) return false;   // partial pubkey not found

    num_clients--;   // delete from contacts[]
    int i = c - clients;
    while (i < num_clients) {
      clients[i] = clients[i + 1];
      i++;
    }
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
