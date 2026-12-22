#include <helpers/nrf52/MountFilesystem.h>
#include <flash/flash_nrf5x.h>
// The board's aggressive inlining duplicates page commits in each callback.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("Os")
#endif
#include <helpers/nrf52/FlashPages.h>
#ifdef RAK_4631
#include <helpers/SerialCommandReader.h>
extern "C" uint8_t __flash_arduino_end;
#endif

namespace m1 {
namespace {
FlashPages pages;
flash_cache_t* hardware;
StaticSemaphore_t mutexStorage;
SemaphoreHandle_t mutex;
bool resetPending;

struct Lock {
  Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mutex); }
};

constexpr unsigned Block = 128;

int transfer(const lfs_config* cfg, lfs_block_t block, lfs_off_t off,
             void* data, lfs_size_t length, bool write) {
  if (block >= cfg->block_count || off > Block || length > Block - off) return LFS_ERR_IO;
  Lock lock;
  if (write && resetPending) return LFS_ERR_IO;
  auto start = reinterpret_cast<uintptr_t>(cfg->context);
  return pages.access(start + block * Block + off, data, length, write) ? 0 : LFS_ERR_IO;
}

struct Volume {
  lfs_config cfg{};
  uint32_t flag;

  Volume(uint32_t start, unsigned size, uint32_t pending) : flag(pending) {
    cfg.context = reinterpret_cast<void*>(uintptr_t(start));
    cfg.read_size = cfg.prog_size = cfg.block_size = cfg.lookahead = Block;
    cfg.block_count = size / Block;
    cfg.read = [](const lfs_config* c, lfs_block_t b, lfs_off_t off, void* p, lfs_size_t n) {
      return transfer(c, b, off, p, n, false);
    };
    cfg.prog = [](const lfs_config* c, lfs_block_t b, lfs_off_t off, const void* p, lfs_size_t n) {
      return transfer(c, b, off, const_cast<void*>(p), n, true);
    };
    cfg.erase = [](const lfs_config* c, lfs_block_t b) { return transfer(c, b, 0, nullptr, Block, true); };
    cfg.sync = [](const lfs_config*) {
      Lock lock;
      return pages.flush() ? 0 : int(LFS_ERR_IO);
    };
  }

  bool empty() const {
    Lock lock;
    return pages.empty(reinterpret_cast<uintptr_t>(cfg.context), cfg.block_count * Block);
  }

  // LittleFS 1.7 mounts on magic and version alone. Check the selected
  // superblock's geometry before following any root pointers.
  bool probe(Adafruit_LittleFS& fs) {
    if (!fs.Adafruit_LittleFS::begin(&cfg)) return false;
    auto* lfs = fs._getFS();
    for (unsigned b = 0; b < 2; ++b) {
      lfs_superblock_t sb;
      if (cfg.read(&cfg, b, sizeof(lfs_dir_t::d), &sb.d, sizeof(sb.d))) break;
      if (!memcmp(sb.d.magic, "littlefs", 8) && sb.d.block_size == Block &&
          sb.d.block_count == cfg.block_count && sb.d.root[0] == lfs->root[0] &&
          sb.d.root[1] == lfs->root[1] && lfs->root[0] < cfg.block_count &&
          lfs->root[1] < cfg.block_count && lfs->root[0] != lfs->root[1]) {
        lfs_dir_t root;
        fs._lockFS();
        bool ok = !lfs_dir_open(lfs, &root, "/") && !lfs_dir_close(lfs, &root);
        fs._unlockFS();
        if (ok) return true;
        break;
      }
    }
    fs.end();
    return false;
  }

  bool format(Adafruit_LittleFS& fs) {
    if (!fs.format() || !probe(fs)) return false;
    Lock lock;
    return pages.setFlags(pages.flags() & ~flag);
  }

  bool mount(Adafruit_LittleFS& fs, bool allowBlank) {
    const bool mounted = probe(fs);
    bool pending;
    {
      Lock lock;
      if (!pages.healthy()) return false;
      pending = pages.flags() & flag;
    }
    if (!pending) {
      if (mounted) return true;
      if (!allowBlank || !empty()) return false;
      Lock lock;
      uint32_t flags = pages.flags() | flag;
      if (flag == FlashPages::Main) flags |= FlashPages::Provision;
      if (!pages.setFlags(flags)) return false;
    }
    return format(fs);
  }
};

Volume primary(0xED000, 0x7000, FlashPages::Main);
Volume extra(0xC8000, 0x25000, FlashPages::Secondary);
Volume spare(0xB8000, 0x10000, FlashPages::Backup);
}

// Bind the pinned BSP's page buffer and SoftDevice erase/program callbacks
// before the first mount. No SDK cache entry may bypass the page directory.
extern "C" void __wrap_flash_cache_flush(flash_cache_t* cache) {
  hardware = cache;
}

bool mountPrimary(Adafruit_LittleFS& fs) {
  mutex = xSemaphoreCreateMutexStatic(&mutexStorage);
  flash_nrf5x_flush();
  if (!mutex || !hardware || hardware->cache_addr != FLASH_CACHE_INVALID_ADDR ||
      !pages.begin(*hardware)) return false;
  return primary.mount(fs, pages.pristine());
}

bool mountSecondary(Adafruit_LittleFS& fs) {
  return extra.mount(fs, true);
}

bool mountSpare(Adafruit_LittleFS& fs, bool create) {
  return spare.mount(fs, create);
}

bool spareEmpty() {
  return spare.empty();
}

bool reset(Adafruit_LittleFS& fs, Adafruit_LittleFS* contacts, bool rebuild) {
  {
    Lock lock;
    uint32_t flags = pages.flags() | FlashPages::Provision | FlashPages::Main |
                     FlashPages::IgnoreTerminal;
    flags &= ~FlashPages::TerminalList;
    if (contacts) {
      flags |= FlashPages::Secondary;
      flags &= ~FlashPages::CompanionList;
    }
    if (!pages.setFlags(flags)) return false;
  }
  if (!primary.format(fs) || (contacts && !extra.format(*contacts))) return false;
  // A live mesh can still have pending saves from before the erase.
  Lock lock;
  resetPending = !rebuild;
  return true;
}

bool healthy() { Lock lock; return pages.healthy(); }
bool hasList(bool terminal) {
  Lock lock;
  return pages.flags() & (terminal ? FlashPages::TerminalList : FlashPages::CompanionList);
}
bool markList(bool terminal) {
  Lock lock;
  return pages.setFlags(pages.flags() | (terminal ? FlashPages::TerminalList : FlashPages::CompanionList));
}
bool canProvision() { Lock lock; return pages.flags() & FlashPages::Provision; }
bool identityReady() {
  Lock lock;
  return pages.setFlags(pages.flags() & ~FlashPages::Provision);
}
bool useBackup() {
  Lock lock;
  return !(pages.flags() & FlashPages::IgnoreTerminal);
}
bool enableBackup() {
  Lock lock;
  return pages.setFlags(pages.flags() & ~FlashPages::IgnoreTerminal);
}

[[noreturn]] void storageError() {
  while (!Serial) delay(250);
  Serial.println("Storage recovery failed. TX off. Back up flash before erasing.");
#ifdef RAK_4631
  SerialCommandReader reader;
  char line[40];
  for (;;) {
    if (reader.read(Serial, line) && !strcmp(line, "erase m1 storage confirm")) {
      resetPending = true;
      uint32_t boot = *reinterpret_cast<const uint32_t*>(0xff8);
      if (boot == UINT32_MAX) boot = NRF_UICR->NRFFW[0];
      if (hardware && hardware->cache_addr == FLASH_CACHE_INVALID_ADDR &&
          pages.eraseStorage(*hardware, uintptr_t(&__flash_arduino_end), boot,
                             NRF_FICR->CODEPAGESIZE, NRF_FICR->CODESIZE)) {
        Serial.println("Storage blank. Restarting.");
        delay(200);
        NVIC_SystemReset();
      }
      Serial.println("Erase refused or incomplete. Check layout and retry.");
    }
    delay(10);
  }
#else
  for (;;) delay(1000);
#endif
}
} // namespace m1
