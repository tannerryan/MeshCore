#include <array>
#include <cstring>
#include <gtest/gtest.h>

/// Flash page callbacks used by the host simulator.
struct flash_cache_t {
  bool (*erase)(uint32_t);
  uint32_t (*program)(uint32_t, const void*, uint32_t);
  uint32_t (*read)(void*, uint32_t, uint32_t);
  bool (*verify)(uint32_t, const void*, uint32_t);
  uint8_t* cache_buf;
};

/// Update the fixture LittleFS checksum.
static void lfs_crc(uint32_t* crc, const void* src, size_t n) {
  auto bytes = static_cast<const uint8_t*>(src);
  while (n--) {
    *crc ^= *bytes++;
    for (int i = 0; i < 8; ++i) *crc = (*crc >> 1) ^ ((*crc & 1) ? 0xedb88320u : 0);
  }
}

#include <helpers/nrf52/FlashPages.h>

namespace {
using Pages = m1::FlashPages;
constexpr uint32_t Base = 0xed000;
std::array<uint8_t, Pages::End - Pages::First> flash;
uint8_t cache[Pages::Page];
int step, fail;

/// Map a simulated flash address into host memory.
uint8_t* at(uint32_t addr) {
  return &flash.at(addr - Pages::First);
}

flash_cache_t device{
  [](uint32_t addr) {
    bool ok = step++ != fail;
    memset(at(addr), 0xff, ok ? Pages::Page : Pages::Page / 2);
    return ok;
  },
  [](uint32_t addr, const void* src, uint32_t n) {
    if (step++ == fail) n /= 2;
    auto data = static_cast<const uint8_t*>(src);
    for (uint32_t i = 0; i < n; ++i) *at(addr + i) &= data[i];
    return n;
  },
  [](void* out, uint32_t addr, uint32_t n) { memcpy(out, at(addr), n); return n; },
  [](uint32_t addr, const void* src, uint32_t n) { return !memcmp(at(addr), src, n); },
  cache
};

/// Commit a simulated flash value with optional fault injection.
bool save(uint8_t value, int fault = -1) {
  Pages pages;
  step = 0;
  fail = fault;
  return pages.begin(device) && pages.access(Base + 128, &value, 1, true) && pages.flush();
}

/// Verify simulated flash content matches the expected value.
void check(uint8_t value) {
  Pages boot;
  step = 0;
  ASSERT_TRUE(boot.begin(device));
  uint8_t bytes[129];
  ASSERT_TRUE(boot.access(Base, bytes, sizeof(bytes), false));
  EXPECT_EQ(17, bytes[0]);
  EXPECT_EQ(value, bytes[128]);
  ASSERT_TRUE(boot.flush());
  EXPECT_EQ(0, step);
}

/// Initialize simulated flash state before a case.
void initialize() {
  flash.fill(0xff);
  fail = -1;
  Pages init;
  uint8_t marker = 17;
  ASSERT_TRUE(init.begin(device));
  ASSERT_TRUE(init.access(Base, &marker, 1, true));
  ASSERT_TRUE(init.flush());
}

/// Verify flash pages interrupted first directory can be retried on blank data.
TEST(FlashPages, InterruptedFirstDirectoryCanBeRetriedOnBlankData) {
  for (int i = 0; i < 3; ++i) {
    flash.fill(0xff);
    ASSERT_FALSE(save(7, i));
    ASSERT_TRUE(save(7));
  }
}

/// Verify flash pages interrupted save preserves unrelated blocks and can retry.
TEST(FlashPages, InterruptedSavePreservesUnrelatedBlocksAndCanRetry) {
  initialize();
  ASSERT_TRUE(save(42));
  auto initial = flash;
  ASSERT_TRUE(save(43));
  int operations = step;
  ASSERT_GT(operations, 0);
  for (int i = 0; i < operations; ++i) {
    flash = initial;
    ASSERT_FALSE(save(43, i));
    check(42);
    ASSERT_TRUE(save(44));
    check(44);
  }
}

/// Verify flash pages second failure during directory reuse keeps the committed page.
TEST(FlashPages, SecondFailureDuringDirectoryReuseKeepsTheCommittedPage) {
  initialize();
  ASSERT_TRUE(save(1));
  for (int i = 2; i <= 120; ++i) {
    ASSERT_TRUE(save(i));
    check(i);
  }
  ASSERT_FALSE(save(121, 2));
  check(120);
  ASSERT_FALSE(save(122, 2));
  check(120);
  ASSERT_TRUE(save(123));
  check(123);
}

/// Verify flash pages unrecognized storage and bad committed data stop mounting.
TEST(FlashPages, UnrecognizedStorageAndBadCommittedDataStopMounting) {
  flash.fill(0xff);
  *at(Pages::First + Pages::Page) = 0;
  Pages unknown;
  EXPECT_FALSE(unknown.begin(device));
  flash.fill(0xff);
  *at(Base) = 17;
  Pages unmapped;
  EXPECT_FALSE(unmapped.begin(device));
  flash.fill(0xff);
  ASSERT_TRUE(save(7));
  *at(Pages::Start) ^= 1;
  Pages damaged;
  EXPECT_FALSE(damaged.begin(device));
  EXPECT_FALSE(damaged.flush());
}
/// Verify flash recovery requires exact map and verifies every page.
TEST(FlashRecovery, RequiresExactMapAndVerifiesEveryPage) {
  Pages recovery;
  step = 0;
  flash.fill(0x45);
  EXPECT_FALSE(recovery.eraseStorage(device, 0xed000, Pages::End, 4096, 256));
  EXPECT_FALSE(recovery.eraseStorage(device, Pages::First, 0xf0000, 4096, 256));
  EXPECT_EQ(step, 0);
  for (int cut = 0; cut < 63; ++cut) {
    flash.fill(0x45);
    fail = cut;
    step = 0;
    Pages initial;
    EXPECT_FALSE(initial.begin(device));
    EXPECT_EQ(step, 0);
    EXPECT_FALSE(recovery.eraseStorage(device, Pages::First, Pages::End, 4096, 256));
    Pages interrupted;
    EXPECT_FALSE(interrupted.begin(device));
    fail = -1;
    ASSERT_TRUE(recovery.eraseStorage(device, Pages::First, Pages::End, 4096, 256));
    Pages clean;
    ASSERT_TRUE(clean.begin(device));
    EXPECT_TRUE(clean.pristine());
  }
}
}

/// Run flash directory integrity and interruption checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
