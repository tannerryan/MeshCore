#pragma once
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#if defined(NRF52_PLATFORM)
#include <flash/flash_cache.h>
#include <littlefs/lfs_util.h>
#endif

namespace m1 {

/** Map M1 logical 4 KiB pages through one spare and two append-only directories.
 * A changed page becomes current only after a verified directory entry.
 */
class FlashPages {
public:
  static constexpr uint32_t Page = 4096, Start = 0xB8000, End = 0xF4000;
  static constexpr unsigned Count = (End - Start) / Page;
  static constexpr uint32_t First = Start - 3 * Page;
  /// Persistent volume, provisioning and list-presence flags.
  enum Flag : uint32_t {
    Provision = 1, Main = 2, Secondary = 4, Backup = 8, IgnoreTerminal = 32,
    TerminalList = 256, CompanionList = 512
  };

private:
  /// On-flash page directory with an independently programmed commit pair.
  struct Entry {
    uint32_t magic, sequence, flags, digest;
    uint8_t pages[Count];
    uint32_t crc, commit, inverse;
  } current{};
  static_assert(sizeof(Entry) == 88, "M1 flash directory format");
  static constexpr uint32_t Magic = 0x3143504d;
  static constexpr uint32_t Slots = Page / sizeof(Entry);
  uint32_t checks[Count];
  unsigned index = 0, bank = 0, freePage = 0, dirty = Count;
  bool failed = false, erased = false;
  flash_cache_t* io = nullptr;

  /// Convert a physical page slot to its flash byte address.
  static uint32_t address(unsigned slot) { return Start - Page + Page * slot; }
  /// Locate one directory entry in either append-only bank.
  static uint32_t record(unsigned side, unsigned slot) {
    return First + side * Page + slot * sizeof(Entry);
  }
  /// Calculate CRC32 over n bytes.
  static uint32_t checksum(const void* p, size_t n) {
    uint32_t v = ~0u;
    lfs_crc(&v, p, n);
    return v;
  }
  /// Cover the directory fields preceding its CRC.
  static uint32_t checksum(const Entry& e) { return checksum(&e, offsetof(Entry, crc)); }
  /// Hash the page cache independently of LittleFS block checks.
  uint32_t pageHash() const {
    uint32_t value = 2166136261u;
    for (unsigned i = 0; i < Page; ++i) value = (value ^ io->cache_buf[i]) * 16777619u;
    return value;
  }
  /// Confirm erased flash bytes. An unreadable region is not blank.
  bool blank(uint32_t addr, unsigned length) {
    uint32_t words[32];
    while (length) {
      unsigned n = length < sizeof(words) ? length : sizeof(words);
      if (io->read(words, addr, n) != n) return false;
      for (unsigned i = 0; i < n / 4; ++i) if (words[i] != ~0u) return false;
      length -= n;
      addr += n;
    }
    return true;
  }
  /// Erase and verify one physical page at a byte address.
  bool erase(unsigned addr) {
    erased = true;
    return io->erase(addr) && blank(addr, Page);
  }
  /// Program size bytes and compare them with flash readback.
  bool program(unsigned addr, const void* data, unsigned size) {
    return io->program(addr, data, size) == size && io->verify(addr, data, size);
  }
  /** Append a verified directory commit, rotating banks when needed.
   * Failure prevents further use of this mapping during the current mount.
   */
  bool publish() {
    if (failed) return false;
    failed = true;
    if (!current.sequence || index == Slots || !blank(record(bank, index), sizeof(Entry))) {
      if (current.sequence) bank ^= 1;
      index = 0;
      if (!erase(record(bank, 0))) return false;
    }
    // The BSP creates its SoftDevice completion semaphore on the first erase.
    if (!erased && !erase(address(freePage))) return false;
    ++current.sequence;
    if (!current.sequence) return false;
    current.digest = checksum(checks, sizeof(checks));
    current.crc = checksum(current);
    current.commit = current.sequence;
    current.inverse = ~current.sequence;
    constexpr auto body = offsetof(Entry, commit);
    unsigned addr = record(bank, index++);
    if (!program(addr, &current, body) || !program(addr + body, &current.commit, 8)) return false;
    failed = false;
    return true;
  }

public:
  /** Verify board geometry before erasing [First, End) in 4 KiB pages. */
  bool eraseStorage(flash_cache_t& backend, uint32_t limit, uint32_t boot, uint32_t page, uint32_t count) {
    if (limit != First || boot != End || page != Page || count != 256) return false;
    failed = true;
    io = &backend;
    for (uint32_t addr = First; addr < End; addr += Page) {
      if (!erase(addr)) return false;
    }
    return blank(First, End - First);
  }

  /** Recover the newest complete directory and verify every mapped page.
   * Return false on uncertain geometry or data without creating a new mapping.
   */
  bool begin(flash_cache_t& backend) {
    io = &backend;
    failed = true;
    Entry e;
    uint32_t newest = 0;
    for (unsigned side = 0; side < 2; ++side) {
      for (unsigned slot = 0; slot < Slots; ++slot) {
        if (io->read(&e, record(side, slot), sizeof(e)) != sizeof(e)) return false;
        if (e.commit != ~e.inverse) continue;
        if (e.commit > newest) newest = e.commit;
        if (e.magic == Magic && e.sequence == e.commit && e.sequence > current.sequence &&
            e.crc == checksum(e)) {
          current = e;
          bank = side;
          index = slot + 1;
        }
      }
    }
    if (current.sequence != newest) return false;
    if (!current.sequence) {
      current.magic = Magic;
      for (unsigned i = 0; i < Count; ++i) current.pages[i] = i + 1;
    }

    uint64_t used = 0;
    for (unsigned i = 0; i < Count; ++i) {
      unsigned p = current.pages[i];
      if (p > Count || (used & (UINT64_C(1) << p))) return false;
      used |= UINT64_C(1) << p;
      if (io->read(io->cache_buf, address(p), Page) != Page) return false;
      checks[i] = pageHash();
    }
    while (used & (UINT64_C(1) << freePage)) ++freePage;
    if (current.sequence) {
      if (current.digest != checksum(checks, sizeof(checks))) return false;
    } else {
      // Only blank data pages can precede a torn first directory entry.
      if (!blank(First + sizeof(e), End - First - sizeof(e))) return false;
      if (io->read(&e, First, sizeof(e)) != sizeof(e)) return false;
      Entry initial = current;
      initial.sequence = initial.commit = 1;
      initial.inverse = ~1u;
      initial.digest = checksum(checks, sizeof(checks));
      initial.crc = checksum(initial);
      for (unsigned i = 0; i < sizeof(e); ++i) {
        auto byte = reinterpret_cast<const uint8_t*>(&initial)[i];
        if ((reinterpret_cast<const uint8_t*>(&e)[i] & byte) != byte) return false;
      }
    }
    failed = false;
    return true;
  }

  /// Require an initial directory, no flags and completely blank logical pages.
  bool pristine() {
    return current.sequence <= 1 && !current.flags && empty(Start, End - Start);
  }
  /// Return false after a page or directory I/O failure.
  bool healthy() const { return io && !failed; }
  /// Read the committed volume and provisioning flags.
  uint32_t flags() const { return current.flags; }
  /// Flush pending data before publishing changed flags.
  bool setFlags(uint32_t flags) {
    if (!healthy() || !flush()) return false;
    if (flags == current.flags) return true;
    if (!current.sequence && !publish()) return false;
    current.flags = flags;
    return publish();
  }
  /// Verify a page-aligned logical range is blank.
  bool empty(uint32_t base, unsigned length) {
    if (!healthy() || base < Start || base >= End || length > End - base || (base | length) % Page) return false;
    for (unsigned i = 0; i < length; i += Page) {
      if (!blank(address(current.pages[(base + i - Start) / Page]), Page)) return false;
    }
    return true;
  }

  /** Publish a changed page through the spare, including its page hash.
   * Stop using this mapping on a failed erase, write or directory commit.
   */
  bool flush() {
    if (!healthy()) return false;
    if (dirty == Count) return true;
    unsigned logical = dirty;
    dirty = Count;
    unsigned old = current.pages[logical];
    if (io->verify(address(old), io->cache_buf, Page)) return true;
    if (!current.sequence && !publish()) return false;
    if (!erase(address(freePage)) || !program(address(freePage), io->cache_buf, Page)) {
      failed = true;
      return false;
    }
    checks[logical] = pageHash();
    current.pages[logical] = freePage;
    freePage = old;
    return publish();
  }

  /** Access bytes within one logical page in [Start, End).
   * Writes stage bytes in the cache and require a later successful flush.
   */
  bool access(uint32_t addr, void* bytes, unsigned n, bool write) {
    unsigned off = addr % Page;
    if (!healthy() || addr < Start || addr >= End || n > Page - off) return false;
    unsigned page = (addr - Start) / Page;
    auto physical = address(current.pages[page]);
    if (!write && page != dirty) {
      failed = io->read(bytes, physical + off, n) != n;
      return !failed;
    }
    if (page != dirty) {
      if (!flush()) return false;
      failed = io->read(io->cache_buf, physical, Page) != Page;
      if (failed) return false;
      dirty = page;
    }
    if (!write) memcpy(bytes, io->cache_buf + off, n);
    else if (bytes) memcpy(io->cache_buf + off, bytes, n);
    else memset(io->cache_buf + off, 0xff, n);
    return true;
  }
};
} // namespace m1
