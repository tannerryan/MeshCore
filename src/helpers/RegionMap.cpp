#include "RegionMap.h"
#include <helpers/FileSnapshot.h>
#include <helpers/TxtDataHelpers.h>
#include <SHA256.h>

/// Adapt a fixed text buffer to the write-only stream used by the region exporter.
class BufStream : public Stream {
public:
  /// Borrow the output buffer and reserve space for a terminator when possible.
  BufStream(char *buf, size_t max_len)
    : _buf(buf), _max_len(max_len), _pos(0) {
    if (_max_len > 0) _buf[0] = 0;
  }

  /// Append one byte and terminate the text, returning zero if full.
  size_t write(uint8_t c) override {
    if (_pos + 1 >= _max_len) return 0;
    _buf[_pos++] = c;
    _buf[_pos] = 0;
    return 1;
  }

  /// Append as many bytes as fit and return the count written.
  size_t write(const uint8_t *buffer, size_t size) override {
    size_t written = 0;
    while (written < size) {
      if (!write(buffer[written])) break;
      written++;
    }
    return written;
  }

  /// Report no readable bytes on this output stream.
  int available() override { return 0; }
  /// Return the end-of-input sentinel for this write-only stream.
  int read() override { return -1; }
  /// Report that there is no input byte to inspect.
  int peek() override { return -1; }
  /// Leave the buffer unchanged because writes take effect immediately.
  void flush() override {}

  /// Return the number of stored bytes excluding the terminator.
  size_t length() const { return _pos; }

private:
  char *_buf;
  size_t _max_len;
  size_t _pos;
};


RegionMap::RegionMap(TransportKeyStore& store) : _store(&store) {
  next_id = 1; num_regions = 0;
  default_id = home_id = 0;
  wildcard.id = wildcard.parent = 0;
  wildcard.flags = 0;  // default behaviour, allow flood and direct
  strcpy(wildcard.name, "*");
}

bool RegionMap::is_name_char(uint8_t c) {
  return c == '-' || c == '$' || c == '#' || (c >= '0' && c <= '9') || c >= 'A';
}

/// Borrow the name after its optional leading hash sign.
static const char* skip_hash(const char* name) {
  return *name == '#' ? name + 1 : name;
}

void RegionMap::resolveReferences() {
  if (!findById(home_id)) home_id = 0;
  if (!findById(default_id)) default_id = 0;
}

bool RegionMap::importLine(char* line, RegionEntry* (&stack)[8], RegionMap& active) {
  char* name = line;
  while (*name == ' ') ++name;
  const unsigned depth = name - line;
  if (depth >= 8 || (depth && !stack[depth - 1])) return false;
  char* end = name;
  if (!depth && *end == '*') ++end;
  else while (is_name_char(*end) && *end != '^') ++end;
  if (end == name || size_t(end - name) >= sizeof(wildcard.name)) return false;
  const bool home = *end == '^';
  char* flags = end + home;
  if (*flags && *flags != ' ') return false;
  while (*flags == ' ') ++flags;
  const bool allow = *flags == 'F';
  if (allow) ++flags;
  while (*flags == ' ') ++flags;
  if (*flags) return false;
  *end = 0;
  RegionEntry* entry = &wildcard;
  if (depth) {
    if (findByName(name)) return false;
    auto old = active.findByName(name);
    entry = putRegion(name, stack[depth - 1]->id, old ? old->id : 0);
    if (!entry) return false;
    if (old) entry->flags = old->flags;
  } else if (strcmp(name, "*") || num_regions) return false;
  if (allow) entry->flags &= ~REGION_DENY_FLOOD;
  if (home) setHomeRegion(entry);
  stack[depth] = entry;
  for (unsigned i = depth + 1; i < 8; ++i) stack[i] = nullptr;
  return true;
}

bool RegionMap::readMap(File& file) {
  uint8_t pad[128];
  num_regions = 0;
  if (file.size() < 10 || (file.size() - 10) % 164 || file.size() > 10 + MAX_REGION_ENTRIES * 164 ||
      file.read(pad, 3) != 3 || pad[0] || pad[1] || pad[2] ||
      file.read((uint8_t*)&default_id, 2) != 2 || file.read((uint8_t*)&home_id, 2) != 2 ||
      file.read(&wildcard.flags, 1) != 1 || (wildcard.flags & ~3) ||
      file.read((uint8_t*)&next_id, 2) != 2 || !next_id) return false;
  while (file.position() < file.size()) {
    auto& r = regions[num_regions];
    if (file.read((uint8_t*)&r.id, 2) != 2 || !r.id || r.id >= next_id || findById(r.id) ||
        file.read((uint8_t*)&r.parent, 2) != 2 || file.read((uint8_t*)r.name, 31) != 31 ||
        !r.name[0] || !memchr(r.name, 0, sizeof(r.name)) || findByName(r.name) ||
        file.read(&r.flags, 1) != 1 || (r.flags & ~3) || file.read(pad, 128) != 128) return false;
    for (auto byte : pad) if (byte) return false;
    for (auto p = r.name; *p; ++p) if (!is_name_char(*p)) return false;
    ++num_regions;
  }
  for (unsigned i = 0; i < num_regions; ++i) {
    auto p = &regions[i];
    for (unsigned depth = 0; p->parent; ++depth) {
      if (depth >= num_regions || !(p = findById(p->parent))) return false;
    }
  }
  return findById(home_id) && findById(default_id);
}

bool RegionMap::load(FILESYSTEM* fs, const char* path) {
  RegionMap candidate(*_store);
  bool found;
  auto read = [&](File& file) { return candidate.readMap(file); };
  if (!file_snapshot::load(fs, path ? path : "/regions2", read, read, found)) {
    if (!path) file_snapshot::storageError();
    return false;
  }
  if (found) *this = candidate;
  return found;
}

bool RegionMap::save(FILESYSTEM* _fs, const char* path) {
  return file_snapshot::save(_fs, path ? path : "/regions2", [&](File& file) {
    uint8_t pad[128];
    memset(pad, 0, sizeof(pad));

    bool success = file.write(pad, 3) == 3;  // reserved header
    success = success && file.write((uint8_t *) &default_id, sizeof(default_id)) == sizeof(default_id);
    success = success && file.write((uint8_t *) &home_id, sizeof(home_id)) == sizeof(home_id);
    success = success && file.write((uint8_t *) &wildcard.flags, sizeof(wildcard.flags)) == sizeof(wildcard.flags);
    success = success && file.write((uint8_t *) &next_id, sizeof(next_id)) == sizeof(next_id);

    if (success) {
      for (int i = 0; i < num_regions; i++) {
        auto r = &regions[i];

        success = file.write((uint8_t *) &r->id, sizeof(r->id)) == sizeof(r->id);
        success = success && file.write((uint8_t *) &r->parent, sizeof(r->parent)) == sizeof(r->parent);
        success = success && file.write((uint8_t *) r->name, sizeof(r->name)) == sizeof(r->name);
        success = success && file.write((uint8_t *) &r->flags, sizeof(r->flags)) == sizeof(r->flags);
        success = success && file.write(pad, sizeof(pad)) == sizeof(pad);
        if (!success) break; // write failed
      }
    }
    return success;
  }, [&](File& file) {
    RegionMap candidate(*_store);
    return candidate.readMap(file);
  });
}

RegionEntry* RegionMap::putRegion(const char* name, uint16_t parent_id, uint16_t id) {
  const char* sp = name;  // check for illegal name chars
  while (*sp) {
    if (!is_name_char(*sp)) return NULL;   // error
    sp++;
  }

  auto region = findByName(name);
  if (region) {
    // A cycle would hide the entire subtree from root-based export.
    uint16_t ancestor = parent_id;
    for (unsigned depth = 0; ancestor; ++depth) {
      if (ancestor == region->id || depth >= num_regions) return NULL;
      auto parent = findById(ancestor);
      if (!parent) return NULL;
      ancestor = parent->parent;
    }

    region->parent = parent_id;   // re-parent / move this region in the hierarchy
  } else {
    if (num_regions >= MAX_REGION_ENTRIES) return NULL;  // full!

    region = &regions[num_regions++];   // alloc new RegionEntry
    region->flags = REGION_DENY_FLOOD;     // DENY by default
    region->id = id == 0 ? next_id++ : id;
    StrHelper::strncpy(region->name, name, sizeof(region->name));
    region->parent = parent_id;
  }
  return region;
}

int RegionMap::getTransportKeysFor(const RegionEntry& src, TransportKey dest[], int max_num) {
  int num;
  if (src.name[0] == '$') {   // private region
    num = _store->loadKeysFor(src.id, dest, max_num);
  } else if (src.name[0] == '#') {   // auto hashtag region
    _store->getAutoKeyFor(src.id, src.name, dest[0]);
    num = 1;
  } else {   // new: implicit auto hashtag region
    char tmp[sizeof(src.name)+1];
    tmp[0] = '#';
    strcpy(&tmp[1], src.name);
    _store->getAutoKeyFor(src.id, tmp, dest[0]);
    num = 1;
  }
  return num;
}

RegionEntry* RegionMap::findMatch(mesh::Packet* packet, uint8_t mask) {
  if (packet->transport_codes[0] == 0) return (wildcard.flags & mask) == 0 ? &wildcard : NULL;
  for (int i = 0; i < num_regions; i++) {
    auto region = &regions[i];
    if ((region->flags & mask) == 0) {   // does region allow this? (per 'mask' param)
      TransportKey keys[4];
      int num = getTransportKeysFor(*region, keys, 4);
      for (int j = 0; j < num; j++) {
        uint16_t code = keys[j].calcTransportCode(packet);
        if (packet->transport_codes[0] == code) {   // a match!!
          return region;
        }
      }
    }
  }
  return NULL;  // no matches
}

RegionEntry* RegionMap::findByName(const char* name) {
  if (strcmp(name, "*") == 0) return &wildcard;

  if (*name == '#') { name++; }  // ignore the '#' when matching by name
  for (int i = 0; i < num_regions; i++) {
    auto region = &regions[i];
    if (strcmp(name, skip_hash(region->name)) == 0) return region;
  }
  return NULL;  // not found
}

RegionEntry* RegionMap::findByNamePrefix(const char* prefix) {
  if (strcmp(prefix, "*") == 0) return &wildcard;

  if (*prefix == '#') { prefix++; }  // ignore the '#' when matching by name
  RegionEntry* partial = NULL;
  for (int i = 0; i < num_regions; i++) {
    auto region = &regions[i];
    if (strcmp(prefix, skip_hash(region->name)) == 0) return region;  // is a complete match, preference this one
    if (strncmp(prefix, skip_hash(region->name), strlen(prefix)) == 0) {
      partial = region;
    }
  }
  return partial;
}

RegionEntry* RegionMap::findById(uint16_t id) {
  if (id == 0) return &wildcard;   // special root Region

  for (int i = 0; i < num_regions; i++) {
    auto region = &regions[i];
    if (region->id == id) return region;
  }
  return NULL;  // not found
}

RegionEntry* RegionMap::getHomeRegion() {
  return findById(home_id);
}

void RegionMap::setHomeRegion(const RegionEntry* home) {
  home_id = home ? home->id : 0;
}

RegionEntry* RegionMap::getDefaultRegion() {
  return default_id == 0 ? NULL : findById(default_id);
}

void RegionMap::setDefaultRegion(const RegionEntry* def) {
  default_id = def ? def->id : 0;
}

bool RegionMap::removeRegion(const RegionEntry& region) {
  if (region.id == 0) return false;  // failed (cannot remove the wildcard Region)

  int i;     // first check region has no child regions
  for (i = 0; i < num_regions; i++) {
    if (regions[i].parent == region.id) return false;   // failed (must remove child Regions first)
  }

  i = 0;
  while (i < num_regions) {
    if (region.id == regions[i].id) break;
    i++;
  }
  if (i >= num_regions) return false;  // failed (not found)

  if (region.id == home_id) home_id = 0;
  if (region.id == default_id) default_id = 0;
  num_regions--;    // remove from regions array
  while (i < num_regions) {
    regions[i] = regions[i + 1];
    i++;
  }
  return true;  // success
}

bool RegionMap::clear() {
  num_regions = home_id = default_id = 0;
  return true;  // success
}

void RegionMap::printChildRegions(int indent, const RegionEntry* parent, Stream& out) const {
  if (indent > num_regions) return;
  for (int i = 0; i < indent; i++) {
    out.print(' ');
  }

  if (parent->flags & REGION_DENY_FLOOD) {
    out.printf("%s%s\n", skip_hash(parent->name), parent->id == home_id ? "^" : "");
  } else {
    out.printf("%s%s F\n", skip_hash(parent->name), parent->id == home_id ? "^" : "");
  }

  for (int i = 0; i < num_regions; i++) {
    auto r = &regions[i];
    if (r->parent == parent->id) {
      printChildRegions(indent + 1, r, out);
    }
  }
}

void RegionMap::exportTo(Stream& out) const {
  printChildRegions(0, &wildcard, out);   // recursive
}

size_t RegionMap::exportTo(char *dest, size_t max_len) const {
  if (!dest || max_len == 0) return 0;

  BufStream bs(dest, max_len);
  exportTo(bs);
  return bs.length();
}

int RegionMap::exportNamesTo(char *dest, int max_len, uint8_t mask, bool invert) {
  char *dp = dest;
  
  // Check wildcard region
  bool wildcard_matches = invert ? (wildcard.flags & mask) : !(wildcard.flags & mask);
  if (wildcard_matches) {
    *dp++ = '*';
    *dp++ = ',';
  }

    for (int i = 0; i < num_regions; i++) {
    auto region = &regions[i];
    
    // Check if region matches the filter criteria
    bool region_matches = invert ? (region->flags & mask) : !(region->flags & mask);
    
    if (region_matches) {
      int len = strlen(skip_hash(region->name));
      if ((dp - dest) + len + 2 < max_len) {   // only append if name will fit
        memcpy(dp, skip_hash(region->name), len);
        dp += len;
        *dp++ = ',';
      }
    }
  }

  if (dp > dest) { dp--; }   // don't include trailing comma

  *dp = 0;  // set null terminator
  return dp - dest;   // return length
}
