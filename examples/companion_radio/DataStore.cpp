#include <Arduino.h>
#include "DataStore.h"
#include <target.h>
#include <helpers/LoRaStorage.h>
#include <helpers/IdentityBackup.h>
#include <helpers/ContactSnapshot.h>

DataStore::DataStore(FILESYSTEM& fs, mesh::RTCClock& clock) : _fs(&fs), _fsExtra(nullptr), _clock(&clock),
#if defined(NRF52_PLATFORM)
    identity_store(fs, "")
#else
    identity_store(fs, "/identity")
#endif
{
}

void DataStore::begin(FILESYSTEM* extra) {
  _fsExtra = extra;
}

#if defined(ESP32)
  #include <LittleFS.h>
  #include <helpers/esp32/StorageReserve.h>
#endif

#if defined(NRF52_PLATFORM)
static constexpr unsigned MAX_BLOBRECS = 100;
#define MAX_ADVERT_PKT_LEN   (2 + 32 + PUB_KEY_SIZE + 4 + SIGNATURE_SIZE + MAX_ADVERT_DATA_SIZE)

/// Fixed-size M1 advert cache record.
struct BlobRec {
  uint32_t timestamp;
  uint8_t  key[7];
  uint8_t  len;
  uint8_t  data[MAX_ADVERT_PKT_LEN];
};

/// Count used LittleFS blocks and return KiB.
static uint32_t usedLfsKilobytes(FILESYSTEM* fs) {
  /// LittleFS page count and capacity during usage measurement.
  struct Traversal {
    lfs_size_t used;
    lfs_size_t capacity;
  } traversal{0, fs->_getFS()->cfg->block_count};
  fs->_lockFS();
  const int err = lfs_traverse(fs->_getFS(), [](void* context, lfs_block_t block) -> int {
    auto& stats = *static_cast<Traversal*>(context);
    if (block >= stats.capacity) return LFS_ERR_CORRUPT;
    ++stats.used;
    return 0;
  }, &traversal);
  const uint32_t blockSize = fs->_getFS()->cfg->block_size;
  fs->_unlockFS();
  if (err) {
    MESH_DEBUG_PRINTLN("ERROR: lfs_traverse() error: %d", err);
    return 0;
  }
  return blockSize * traversal.used / 1024;
}
#endif

uint32_t DataStore::getStorageUsedKb() const {
#if defined(ESP32)
  return LittleFS.usedBytes() / 1024;
#elif defined(NRF52_PLATFORM)
  return usedLfsKilobytes(_getContactsChannelsFS());
#else
  return 0;
#endif
}

uint32_t DataStore::getStorageTotalKb() const {
#if defined(ESP32)
  return LittleFS.totalBytes() / 1024;
#elif defined(NRF52_PLATFORM)
  const lfs_config* config = _getContactsChannelsFS()->_getFS()->cfg;
  int totalBytes = config->block_size * config->block_count;
  return totalBytes / 1024;
#else
  return 0;
#endif
}

File DataStore::openRead(const char* filename) {
#if defined(NRF52_PLATFORM)
  return _fs->open(filename, FILE_O_READ);
#else
  return _fs->open(filename, "r", false);
#endif
}

File DataStore::openRead(FILESYSTEM* fs, const char* filename) {
#if defined(NRF52_PLATFORM)
  return fs->open(filename, FILE_O_READ);
#else
  return fs->open(filename, "r", false);
#endif
}

bool DataStore::removeFile(const char* filename) {
  if (blocked) return false;
  return _fs->remove(filename);
}

bool DataStore::removeFile(FILESYSTEM* fs, const char* filename) {
  if (blocked) return false;
  return fs && fs->remove(filename);
}

bool DataStore::formatFileSystem(bool rebuild) {
  radio_driver.disableTx();
  contacts.reset();
#if defined(NRF52_PLATFORM)
  return m1::reset(*_fs, _fsExtra, rebuild);
#elif defined(ESP32)
  blocked = true;
  if (!m7::eraseStorage(rebuild)) return false;
  blocked = !rebuild;
  return true;
#else
  #error "need to implement format()"
#endif
}

bool DataStore::loadMainIdentity(mesh::LocalIdentity &identity) {
  if (!identity_store.loadOrCreateMain(identity, radio_new_identity, identity_backup::initializeAdmin)) return false;
#if defined(NRF52_PLATFORM)
  File cache = file_snapshot::openExisting(_getContactsChannelsFS(), "/adv_blobs");
  if (cache) {
    if (cache.size() != MAX_BLOBRECS * sizeof(BlobRec)) m1::storageError();
    cache.close();
  } else if (!file_snapshot::missing(_getContactsChannelsFS(), "/adv_blobs") || !checkAdvBlobFile()) {
    m1::storageError();
  }
#endif
  return true;
}

bool DataStore::saveMainIdentity(const mesh::LocalIdentity &identity, const mesh::LocalIdentity* current) {
  return !blocked && identity_store.save("_main", identity, current);
}

bool DataStore::loadPrefs(NodePrefs& prefs) {
  lora::State state;
  lora::loadConfig(_fs, "companion", prefs, state);
  if (state == lora::State::Fault) file_snapshot::storageError();
  return state == lora::State::On;
}

bool DataStore::savePrefs(NodePrefs& prefs, bool confirm) {
  if (blocked) return false;
  radio_driver.checkProfile(LoRaProfile::from(prefs));
  return lora::saveConfig(_fs, "companion", prefs, confirm || radio_driver.txGranted());
}

void DataStore::loadContacts(DataStoreHost* host) {
  if (!contacts.load(_getContactsChannelsFS(), host)) file_snapshot::storageError();
}

bool DataStore::saveContacts(DataStoreHost* host, bool (*filter)(const ContactInfo& c)) {
  if (blocked) return false;
  return contacts.save(_getContactsChannelsFS(), host, filter);
}

/// Validate channel records and optionally restore them through callbacks.
static bool readChannels(File& file, DataStoreHost* host = nullptr) {
  if (file.size() != MAX_GROUP_CHANNELS * 68) return false;
  for (uint8_t i = 0; i < MAX_GROUP_CHANNELS; ++i) {
    ChannelDetails ch{};
    uint32_t reserved;
    if (file.read(reinterpret_cast<uint8_t*>(&reserved), 4) != 4 || reserved ||
        file.read(reinterpret_cast<uint8_t*>(ch.name), 32) != 32 ||
        file.read(ch.channel.secret, 32) != 32) return false;
    if (uint8_t(ch.name[0]) == 0xff) ch = {};
    if (!memchr(ch.name, 0, sizeof(ch.name)) || (host && !host->onChannelLoaded(i, ch))) return false;
  }
  return true;
}

void DataStore::loadChannels(DataStoreHost* host) {
  bool found;
  if (!file_snapshot::load(_getContactsChannelsFS(), "/channels2",
          [](File& file) { return readChannels(file); },
          [&](File& file) { return readChannels(file, host); }, found)) file_snapshot::storageError();
}

bool DataStore::saveChannels(DataStoreHost* host) {
  if (blocked) return false;
  auto transfer = [&](File& file, bool write) {
    uint8_t channel_idx = 0;
    ChannelDetails ch;
    while (host->getChannelForSave(channel_idx, ch)) {
      uint8_t bytes[68]{};
      memcpy(bytes + 4, ch.name, 32);
      memcpy(bytes + 36, ch.channel.secret, 32);
      if (write) {
        if (file.write(bytes, sizeof(bytes)) != sizeof(bytes)) return false;
      } else {
        uint8_t stored[sizeof(bytes)];
        if (file.read(stored, sizeof(stored)) != sizeof(stored) ||
            memcmp(stored, bytes, sizeof(bytes))) return false;
      }
      channel_idx++;
    }
    return channel_idx == MAX_GROUP_CHANNELS && (write || file.position() == file.size());
  };
  return file_snapshot::saveIfChanged(_getContactsChannelsFS(), "/channels2",
      [&](File& file) { return transfer(file, true); },
      [](File& file) { return readChannels(file); },
      [&](File& file) { return transfer(file, false); });
}

#if defined(NRF52_PLATFORM)

bool DataStore::checkAdvBlobFile() {
  auto* fs = _getContactsChannelsFS();
  if (fs->exists("/adv_blobs")) return true;
  return file_snapshot::save(fs, "/adv_blobs", [](File& file) {
    const BlobRec empty{};
    for (unsigned i = 0; i < MAX_BLOBRECS; ++i) {
      if (file.write(reinterpret_cast<const uint8_t*>(&empty), sizeof(empty)) != sizeof(empty)) return false;
    }
    return true;
  });
}

uint8_t DataStore::getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[], size_t dest_capacity) {
  if (key_len < 7) return 0;
  File file = openRead(_getContactsChannelsFS(), "/adv_blobs");
  uint8_t len = 0;  // 0 = not found
  if (file) {
    BlobRec tmp;
    while (file.read((uint8_t *) &tmp, sizeof(tmp)) == sizeof(tmp)) {
      if (tmp.len >= PUB_KEY_SIZE + 4 + SIGNATURE_SIZE && tmp.len <= sizeof(tmp.data) && tmp.len <= dest_capacity &&
          memcmp(key, tmp.key, sizeof(tmp.key)) == 0) {  // only match by 7 byte prefix
        len = tmp.len;
        memcpy(dest_buf, tmp.data, len);
        break;
      }
    }
    file.close();
  }
  return len;
}

/// Replace and read back an M1 advert cache record.
/// Reopen the file because a buffered write can fail at close.
static bool updateBlob(FILESYSTEM* fs, const uint8_t* key, const BlobRec& value) {
  File file = fs->open("/adv_blobs", FILE_O_WRITE);
  if (!file) return false;
  const uint32_t size = file.size();
  bool ok = size == MAX_BLOBRECS * sizeof(BlobRec) && file.seek(0);
  BlobRec current;
  uint32_t slot = 0, oldest = UINT32_MAX;
  bool found = false;
  for (uint32_t pos = 0; ok && pos < size; pos += sizeof(current)) {
    ok = file.read(reinterpret_cast<uint8_t*>(&current), sizeof(current)) == sizeof(current);
    if (!ok) break;
    if (current.len && !memcmp(key, current.key, sizeof(current.key))) {
      found = true;
      slot = pos;
      break;
    }
    if (current.timestamp < oldest) {
      slot = pos;
      oldest = current.timestamp;
    }
  }
  if (!ok || (!found && value.len == 0)) {
    file.close();
    return ok; // a complete scan already proved the key absent
  }

  ok = file.seek(slot) && file.write(reinterpret_cast<const uint8_t*>(&value), sizeof(value)) == sizeof(value);
  file.close();
  if (!ok) return false;
  File check = fs->open("/adv_blobs", FILE_O_READ);
  if (!check) return false;
  ok = check.size() == size && check.seek(slot) &&
       check.read(reinterpret_cast<uint8_t*>(&current), sizeof(current)) == sizeof(current) &&
       memcmp(&current, &value, sizeof(current)) == 0;
  check.close();
  return ok;
}

bool DataStore::putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len) {
  if (blocked) return false;
  if (key_len < 7 || len < PUB_KEY_SIZE + 4 + SIGNATURE_SIZE || len > MAX_ADVERT_PKT_LEN ||
      !checkAdvBlobFile()) return false;
  BlobRec value{};
  memcpy(value.key, key, sizeof(value.key));
  memcpy(value.data, src_buf, len);
  value.len = len;
  value.timestamp = _clock->getCurrentTime();
  return updateBlob(_getContactsChannelsFS(), key, value);
}

bool DataStore::deleteBlobByKey(const uint8_t key[], int key_len) {
  if (blocked) return false;
  return key_len >= 7 && checkAdvBlobFile() && updateBlob(_getContactsChannelsFS(), key, BlobRec{});
}
#else
/// Encode a key prefix into the M7 advert blob path.
inline void makeBlobPath(const uint8_t key[], int key_len, char* path, size_t path_size) {
  char fname[18];
  if (key_len > 8) key_len = 8; // just use first 8 bytes (prefix)
  mesh::Utils::toHex(fname, key, key_len);
  sprintf(path, "/bl/%s", fname);
}

uint8_t DataStore::getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[], size_t dest_capacity) {
  char path[64];
  makeBlobPath(key, key_len, path, sizeof(path));

  File f = file_snapshot::openExisting(_fs, path);
  if (!f) return 0;
  const size_t size = f.size();
  const bool ok = size <= MAX_TRANS_UNIT && size <= dest_capacity && f.read(dest_buf, size) == size;
  f.close();
  return ok ? size : 0;
}

bool DataStore::putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len) {
  if (blocked) return false;
  char path[64];
  makeBlobPath(key, key_len, path, sizeof(path));

  if (!canStoreOptional()) return false;
  // One cache writer, one staging file. LittleFS replaces a closed file
  // atomically, leaving the previous advert readable until the rename.
  constexpr char pending[] = "/bl/.tmp";
  if (!file_snapshot::writePending(_fs, pending, [&](File& f) {
    return f.write(src_buf, len) == len;
  }, [&](File& check) {
    uint8_t data[MAX_TRANS_UNIT];
    return check.size() == len && check.read(data, len) == len && !memcmp(data, src_buf, len);
  })) return false;
  return _fs->rename(pending, path);
}

bool DataStore::deleteBlobByKey(const uint8_t key[], int key_len) {
  if (blocked) return false;
  char path[64];
  makeBlobPath(key, key_len, path, sizeof(path));

  return file_snapshot::removeIfPresent(_fs, path) && !_fs->exists(path);
}
#endif
