#include "DataStore.h"
#include <helpers/AdvertDataHelpers.h>
#include <helpers/ContactSnapshot.h>
#include <helpers/LoRaStorage.h>

namespace {
constexpr char Checkpoint[] = "/contacts3";
constexpr char Backup[] = "/contacts3.bak";
constexpr uint16_t JournalLimit = 8192;
constexpr uint16_t Deleted = UINT16_MAX;

/// Packed contact snapshot entry whose generation selects its journal.
struct __attribute__((packed)) Record {
  uint8_t key[PUB_KEY_SIZE];
  char name[32];
  uint8_t type, flags, epoch;
  uint32_t sync;
  uint8_t pathLen;
  uint32_t timestamp;
  uint8_t path[64];
  uint32_t modified;
  int32_t lat, lon;

  /// Reject records that the live contact table cannot safely restore.
  bool valid() const {
    return !ContactInfo::isEmptyKey(key) && type != ADV_TYPE_NONE && epoch <= 1 &&
           (pathLen == OUT_PATH_UNKNOWN || mesh::Packet::isValidPathLen(pathLen));
  }

  /// Copy a contact into the packed journal record for a generation.
  void encode(const ContactInfo& c, uint8_t generation) {
    memcpy(key, c.id.pub_key, sizeof(key));
    memcpy(name, c.name, sizeof(name));
    type = c.type;
    flags = c.flags;
    epoch = generation;
    sync = c.sync_since;
    pathLen = c.out_path_len;
    timestamp = c.last_advert_timestamp;
    memcpy(path, c.out_path, sizeof(path));
    modified = c.lastmod;
    lat = c.gps_lat;
    lon = c.gps_lon;
  }

  /// Restore a packed contact into its original slot.
  bool restore(DataStoreHost* host, uint16_t slot) const {
    ContactInfo c;
    memcpy(c.id.pub_key, key, sizeof(key));
    memcpy(c.name, name, sizeof(name));
    c.name[sizeof(c.name) - 1] = 0;
    c.type = type;
    c.flags = flags;
    c.sync_since = sync;
    c.out_path_len = pathLen;
    c.last_advert_timestamp = timestamp;
    memcpy(c.out_path, path, sizeof(path));
    c.lastmod = modified;
    c.gps_lat = lat;
    c.gps_lon = lon;
    c.shared_secret_valid = false;
    return host->onContactLoaded(c, slot);
  }
};
static_assert(sizeof(Record) == 152, "contacts3 record size");

/// Journal change for one contact slot or deletion.
struct Entry {
  uint16_t slot;
  Record record;
};

/// Return the journal filename for the given generation.
const char* journal(uint8_t epoch) {
  return epoch ? "/contacts3.j1" : "/contacts3.j0";
}

/// Check whether the M1 storage layer reports a fault.
bool healthy() {
#ifdef NRF52_PLATFORM
  return m1::healthy();
#else
  return true;
#endif
}

/// Read one complete fixed-size item from a file.
template<typename T>
bool readItem(File& file, T& item) {
  return file.read((uint8_t*)&item, sizeof(item)) == sizeof(item);
}

/// Append an item and update its running checksum.
template<typename T>
bool append(File& file, const T& item, uint32_t& crc) {
  crc = lora::checksum(crc, &item, sizeof(item));
  return file.write((const uint8_t*)&item, sizeof(item)) == sizeof(item);
}

/// Calculate the encoded bytes for a contact change batch.
size_t batchSize(uint8_t count) {
  return 2 + count * sizeof(Entry) + sizeof(uint32_t);
}

/// Read exact bytes, update the checksum and check storage health.
bool verify(File& file, size_t bytes, uint32_t& crc) {
  uint8_t buffer[128];
  while (bytes) {
    size_t n = bytes < sizeof(buffer) ? bytes : sizeof(buffer);
    if (file.read(buffer, n) != n) return false;
    crc = lora::checksum(crc, buffer, n);
    bytes -= n;
  }
  return healthy();
}

#ifdef NRF52_PLATFORM
/// Validate every M1 checkpoint record before any contact is restored.
bool checkpointContents(File& file, uint8_t* generation = nullptr, uint32_t* crc = nullptr) {
  const size_t end = file.size() - 4;
  uint8_t epoch = 0;
  bool seen = false;
  size_t count = 0;
  while (file.position() < end) {
    Record record;
    if (++count > MAX_CONTACTS || !readItem(file, record) || !record.valid() ||
        (seen && record.epoch != epoch)) return false;
    if (crc) *crc = lora::checksum(*crc, &record, sizeof(record));
    epoch = record.epoch;
    seen = true;
  }
  if (seen && generation) *generation = epoch;
  return file.position() == end && healthy();
}
#endif
} // namespace

int ContactJournal::find(const uint8_t* key) const {
  for (uint8_t i = 0; i < count; ++i) {
    if (!memcmp(keys[i], key, PUB_KEY_SIZE)) return i;
  }
  return -1;
}

void ContactJournal::mark(const uint8_t* key) {
  ++revision;
  if (compact || find(key) >= 0) return;
  if (count == MaxChanges) compact = true;
  else memcpy(keys[count++], key, PUB_KEY_SIZE);
}

bool ContactJournal::load(FILESYSTEM* fs, DataStoreHost* host) {
  reset();
  blocked = !loadVerified(fs, host);
  return !blocked;
}

bool ContactJournal::loadVerified(FILESYSTEM* fs, DataStoreHost* host) {
#ifdef NRF52_PLATFORM
  File base = contact_snapshot::open(fs, Checkpoint, [](File& file) { return checkpointContents(file); });
#else
  File base = fs->open(Checkpoint);
  if (!base && file_snapshot::missing(fs, Checkpoint)) base = fs->open(Backup);
#endif
  if (!base) return file_snapshot::missing(fs, Checkpoint) && file_snapshot::missing(fs, Backup);
  const size_t start = base.position();
  const size_t limit = base.size() - base.position(); // M1 has matching header and trailer sizes.
  if (limit == start) {
#ifndef NRF52_PLATFORM
    checkpointSize = 0;
#endif
    return healthy();
  }

  Record first;
  if (limit < start || (limit - start) % sizeof(Record) ||
      (limit - start) / sizeof(Record) > MAX_CONTACTS ||
      !readItem(base, first) || first.epoch > 1 || !base.seek(start) || !healthy()) return false;
  epoch = first.epoch;
  File file = fs->open(journal(epoch));
  if (!file && (!healthy() || !file_snapshot::missing(fs, journal(epoch)))) return false;
  if (file && file.size() > JournalLimit) return false;
#ifndef NRF52_PLATFORM
  // Do not expose a partial generation to the host if either file is unreadable.
  while (base.position() < limit) {
    Record rec;
    if (!readItem(base, rec) || !rec.valid() || rec.epoch != epoch) return false;
  }
  if (!base.seek(0)) return false;
  checkpointSize = base.size();
#endif

  auto replay = [&](bool apply) {
    end = 0;
    while (file.size() - end >= 2) {
      uint8_t header[2];
      if (!file.seek(end) || !readItem(file, header) || !header[0] ||
          header[0] > MaxChanges || header[1] != epoch) return false;
      const size_t length = batchSize(header[0]);
      if (file.size() - end < length) break;
      uint32_t crc = lora::checksum(~0U, header, sizeof(header)), stored;
      for (uint8_t i = 0; i < header[0]; ++i) {
        Entry entry;
        if (!readItem(file, entry) || entry.record.epoch != epoch ||
            (entry.slot != Deleted && (entry.slot >= MAX_CONTACTS || !entry.record.valid()))) return false;
        crc = lora::checksum(crc, &entry, sizeof(entry));
      }
      if (!readItem(file, stored) || crc != stored || !healthy()) return false;

      // Free touched slots first, then insert in final order, even at capacity.
      if (apply) {
        for (int pass = 0; pass < 2; ++pass) {
          if (!file.seek(end + sizeof(header))) return false;
          for (uint8_t i = 0; i < header[0]; ++i) {
            Entry entry;
            if (!readItem(file, entry)) return false;
            if (!pass) host->onContactRemoved(entry.record.key);
            else if (entry.slot != Deleted && !entry.record.restore(host, entry.slot)) return false;
          }
        }
      }
      end += length;
    }
    return healthy();
  };
#ifndef NRF52_PLATFORM
  if (file && !replay(false)) return false;
#endif
  uint16_t slot = 0;
  while (base.position() < limit) {
    Record rec;
    if (!readItem(base, rec) || rec.epoch != epoch || !rec.restore(host, slot++)) return false;
  }
  base.close();
  if (!healthy()) return false;
  if (file && !replay(true)) return false;
  compact = file && end != file.size();
  return true;
}

bool ContactJournal::save(FILESYSTEM* fs, DataStoreHost* host, bool (*filter)(const ContactInfo&)) {
  if (blocked) return false;
#ifndef NRF52_PLATFORM
  File base = fs->open(Checkpoint);
  const bool primary = static_cast<bool>(base);
  if (!base) {
    if (!file_snapshot::missing(fs, Checkpoint)) return false;
    base = fs->open(Backup);
    if (!base && (checkpointSize >= 0 || !file_snapshot::missing(fs, Backup))) return false;
  }
  if (base) {
    Record first;
    if (checkpointSize < 0 || base.size() != static_cast<size_t>(checkpointSize) ||
        (base.size() && (!readItem(base, first) || first.epoch != epoch))) return false;
    base.close();
  }
#endif
  const uint32_t start = revision;
  const uint8_t pending = count;
  const size_t length = batchSize(pending);
  uint32_t crc = ~0U;
  uint16_t slot = 0;
  if (compact || !pending || end + length > JournalLimit) {
    compact = true;
    const uint8_t next = epoch ^ 1;
    // Only clear a journal after its previous backup has been retired.
    auto clearInactive = [&] {
      return file_snapshot::missing(fs, journal(next)) || fs->remove(journal(next));
    };
#ifndef NRF52_PLATFORM
    // A cut after promotion can leave a stale backup. Only the current
    // checkpoint and its journal can back the next replacement.
    if (primary && !file_snapshot::removeIfPresent(fs, Backup)) return false;
    if (!clearInactive()) return false;
#endif
    auto write = [&](File& file) {
      ContactInfo c;
      Record record;
      for (uint32_t i = 0; host->getContactForSave(i, c); ++i) {
        if (filter && !filter(c)) continue;
        record.encode(c, next);
        if (!append(file, record, crc)) return false;
        ++slot;
      }
      return start == revision;
    };
    auto valid = [&](File& file) {
      uint32_t actual = ~0U;
#ifdef NRF52_PLATFORM
      return file.size() == slot * sizeof(Record) + 8 && checkpointContents(file, nullptr, &actual) && actual == crc;
#else
      return verify(file, slot * sizeof(Record), actual) && actual == crc;
#endif
    };
    bool promoted;
#ifdef NRF52_PLATFORM
    uint8_t selected = epoch;
    const bool cleaned = contact_snapshot::save(fs, Checkpoint, write, valid,
        [&](File& file) { return checkpointContents(file, &selected); }, &promoted,
        [&] { return selected == epoch && clearInactive(); });
#else
    const bool cleaned = contact_snapshot::save(fs, Checkpoint, write, valid, &promoted);
#endif
    if (!promoted) return false;
#ifndef NRF52_PLATFORM
    checkpointSize = slot * sizeof(Record);
#endif
    epoch = next;
    end = 0;
    if (cleaned) file_snapshot::removeIfPresent(fs, journal(epoch ^ 1));
    compact = !slot || start != revision;
  } else {
    const char* path = journal(epoch);
#ifdef NRF52_PLATFORM
    File file = fs->open(path, FILE_O_WRITE);
#else
    File file = fs->open(path, "a", true);
#endif
    if (!file) return false;
    const uint8_t header[] = {pending, epoch};
    bool ok = file.size() == end && file.seek(end) && append(file, header, crc);
    uint32_t found = 0;
    ContactInfo c;
    Entry entry;
    for (uint32_t i = 0; ok && host->getContactForSave(i, c); ++i) {
      if (filter && !filter(c)) continue;
      int k = find(c.id.pub_key);
      if (k >= 0 && k < pending) {
        entry.slot = slot;
        entry.record.encode(c, epoch);
        ok = append(file, entry, crc);
        found |= 1UL << k;
      }
      ++slot;
    }
    entry = {};
    entry.slot = Deleted;
    entry.record.epoch = epoch;
    for (uint8_t k = 0; ok && k < pending; ++k) {
      if (found & (1UL << k)) continue;
      memcpy(entry.record.key, keys[k], PUB_KEY_SIZE);
      ok = append(file, entry, crc);
    }
    ok = ok && start == revision && file.write((const uint8_t*)&crc, sizeof(crc)) == sizeof(crc);
    file.flush();
    file.close();
    File check = fs->open(path);
    uint32_t actual = ~0U, stored;
    ok = ok && check && check.size() == end + length && check.seek(end) &&
         verify(check, length - sizeof(crc), actual) && readItem(check, stored) && actual == crc && stored == crc;
    if (check) check.close();
    if (!ok || !healthy()) {
      compact = true;
      return false;
    }
    end += length;
  }
  if (revision != start || !healthy()) return false;
  count = 0;
  return true;
}
