#include <Arduino.h>
#include <bootloader_random.h>
#include <LittleFS.h>
#include <dirent.h>
#include <errno.h>
#include <esp_littlefs.h>
#include <esp_partition.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <helpers/SerialCommandReader.h>
#include <helpers/IdentityBackup.h>
#ifdef WITH_MQTT_OBSERVER
#include <esp_private/esp_clk.h>
#include <esp_timer.h>
#include <helpers/observer/Observer.h>
#include <helpers/observer/ObserverConfig.h>
#endif
#include "target.h"

ThinkNodeM7Board board;

static SPIClass spi(HSPI);  ///< Radio bus on SPI3, separate from the Ethernet controller on SPI2.
RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY, spi);
WRAPPER_CLASS radio_driver(radio, board);

#ifdef WITH_MQTT_OBSERVER
namespace {
// RTC microseconds at the last observer checkpoint, retained across deep sleep.
RTC_NOINIT_ATTR uint64_t last_mesh_rtc_us;

/// Keep observer mesh timestamps independent of SNTP adjustments.
class M7MeshClock final : public mesh::RTCClock {
  uint32_t seconds = RTC_TIME_MIN;  ///< Mesh seconds at the current timer baseline.
  int64_t startedAt = 0;  ///< Monotonic timer reading in microseconds at that baseline.

public:
  /// Restore saved mesh time, adding elapsed RTC time only after deep sleep.
  void begin() {
    uint32_t initial = RTC_TIME_MIN;
    if (_rtc_backup_magic == RTC_BACKUP_MAGIC && _rtc_backup_time >= RTC_TIME_MIN) {
      initial = _rtc_backup_time;
      if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
        const uint64_t now = esp_clk_rtc_time();
        if (now >= last_mesh_rtc_us) initial += (now - last_mesh_rtc_us) / 1000000;
      }
    }
    setCurrentTime(initial);
  }

  /// Return mesh seconds advanced by the monotonic timer.
  uint32_t getCurrentTime() override {
    return seconds + (esp_timer_get_time() - startedAt) / 1000000;
  }

  /// Set the mesh time in seconds and checkpoint the new baseline.
  void setCurrentTime(uint32_t time) override {
    seconds = time;
    startedAt = esp_timer_get_time();
    tick();
  }

  /// Save mesh seconds and the RTC reading when the backup needs updating.
  void tick() override {
    const uint32_t now = getCurrentTime();
    if (now == _rtc_backup_time && _rtc_backup_magic == RTC_BACKUP_MAGIC) return;
    last_mesh_rtc_us = esp_clk_rtc_time();
    _rtc_backup_time = now;
    _rtc_backup_magic = RTC_BACKUP_MAGIC;
  }
};

M7MeshClock fallback_clock;
}
#else
ESP32RTCClock fallback_clock;
#endif
AutoDiscoverRTCClock rtc_clock(fallback_clock);

EnvironmentSensorManager sensors;

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
  UITask ui_task(&board, &display);
#endif

#ifdef RF_SWITCH_TABLE
// Radio DIO outputs in the order expected by the RF switch table.
static const uint32_t rfswitch_dios[Module::RFSWITCH_MAX_PINS] = {
  RADIOLIB_LR11X0_DIO5,
  RADIOLIB_LR11X0_DIO6,
  RADIOLIB_NC,
  RADIOLIB_NC, 
  RADIOLIB_NC
};

// DIO5 and DIO6 levels for each LR1110 operating mode.
static const Module::RfSwitchMode_t rfswitch_table[] = {
  // mode                  DIO5  DIO6
  {LR11x0::MODE_STBY, {LOW, LOW}}, {LR11x0::MODE_RX, {HIGH, LOW}},
  {LR11x0::MODE_TX, {HIGH, HIGH}}, {LR11x0::MODE_TX_HP, {LOW, HIGH}},
  {LR11x0::MODE_TX_HF, {LOW, LOW}}, {LR11x0::MODE_GNSS, {LOW, LOW}},
  {LR11x0::MODE_WIFI, {LOW, LOW}}, END_OF_MODE_TABLE,
  END_OF_MODE_TABLE,
};
#endif

#ifndef LORA_CR
  #define LORA_CR      5
#endif

void radio_init() {
  fallback_clock.begin();
  rtc_clock.begin(Wire);
  
#ifdef LR11X0_DIO3_TCXO_VOLTAGE
  float tcxo = LR11X0_DIO3_TCXO_VOLTAGE;
#else
  float tcxo = 1.6f;
#endif

  pinMode(P_LORA_NSS, OUTPUT);
  digitalWrite(P_LORA_NSS, HIGH);
  rtc_gpio_hold_dis(static_cast<gpio_num_t>(P_LORA_NSS));
  spi.begin(P_LORA_SCLK, P_LORA_MISO, P_LORA_MOSI, P_LORA_NSS);
  
  // A slow supply ramp can leave the LR1110 unavailable at the first reset.
  for (unsigned attempt = 0; ; ++attempt) {
    int status = radio.begin(LORA_FREQ, LORA_BW, LORA_SF, LORA_CR,
                             RADIOLIB_LR11X0_LORA_SYNC_WORD_PRIVATE, LORA_TX_POWER, 16, tcxo);
    if (status == RADIOLIB_ERR_NONE) status = radio.setCRC(2);
    if (status == RADIOLIB_ERR_NONE) status = radio.explicitHeader();
#ifdef RF_SWITCH_TABLE
    if (status == RADIOLIB_ERR_NONE) radio.setRfSwitchTable(rfswitch_dios, rfswitch_table);
#endif
#ifdef RX_BOOSTED_GAIN
    if (status == RADIOLIB_ERR_NONE) status = radio.setRxBoostedGainMode(RX_BOOSTED_GAIN);
#endif
    if (status == RADIOLIB_ERR_NONE) {
      radio_driver.recordInitSuccess();
      break;
    }
    radio_driver.recordInitFailure();
    Serial.print("ERROR: radio init failed: ");
    Serial.println(status);
    delay(attempt < 2 ? 250 : 30000);
  }

#ifdef WITH_MQTT_OBSERVER
  LR11x0VersionInfo_t version{};
  if (radio.getVersionInfo(&version) == RADIOLIB_ERR_NONE) {
    Serial.printf("LR1110 firmware %02X%02X\n", version.fwMajor, version.fwMinor);
  }
#endif
}

mesh::LocalIdentity radio_new_identity() {
  /// Adapt the ESP32 random source to the mesh identity constructor.
  struct HardwareRandom final : mesh::RNG {
    /// Enable the bootloader entropy source only while filling the output buffer.
    void random(uint8_t* dest, size_t size) override {
      bootloader_random_enable();
      esp_fill_random(dest, size);
      bootloader_random_disable();
    }
  } rng;
  return mesh::LocalIdentity(&rng);
}

namespace m7 {
/// Only a verified blank partition can enter first-time formatting.
enum Stage : uint8_t { Unknown, Fresh, Used, Erasing, Formatting, Fault };
static Stage stage = Fault;
static uint8_t publicKey[PUB_KEY_SIZE];
static bool verified;

/// Read the NVS marker. Only an absent namespace qualifies as Unknown.
static Stage readStage() {
  nvs_handle_t handle;
  auto err = nvs_open("mesh-store", NVS_READONLY, &handle);
  if (err == ESP_ERR_NVS_NOT_FOUND) return Unknown;
  if (err != ESP_OK) return Fault;
  uint8_t value;
  err = nvs_get_u8(handle, "stage", &value);
  nvs_close(handle);
  return err == ESP_OK && value >= Fresh && value <= Formatting ? Stage(value) : Fault;
}

/// Commit the stage to NVS and verify it by reading it back.
static bool setStage(Stage value) {
  nvs_handle_t handle;
  if (nvs_open("mesh-store", NVS_READWRITE, &handle) != ESP_OK) return false;
  bool ok = nvs_set_u8(handle, "stage", value) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  stage = readStage();
  return ok && stage == value;
}

/// Keep the existing flash layout. Arduino LittleFS uses the partition labeled spiffs.
static const esp_partition_t* filesystemPartition() {
  return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
}

/// Require a complete directory scan. A failed read is not an empty directory.
template<class Accept>
static bool checkDirectory(const char* path, Accept accept) {
  if (!path) return false;
  DIR* directory = opendir(path);
  if (!directory) return false;
  errno = 0;
  dirent* entry;
  while ((entry = readdir(directory))) {
    if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..") && !accept(*entry)) break;
  }
  const bool ok = !entry && !errno;
  return closedir(directory) == 0 && ok;
}

/// A formatted LittleFS already uses metadata blocks. Check the root itself.
static bool filesystemEmpty() {
  return checkDirectory(LittleFS.mountpoint(), [](const dirent&) { return false; });
}

bool canProvision(bool pending) {
  if (stage != Fresh) return false;
  if (!pending) return filesystemEmpty();
  // A first key can remain staged across a reset during either file save.
  const char* root = LittleFS.mountpoint();
  char path[64];
  if (!root || !file_snapshot::suffixPath(path, root, "/identity")) return false;
  return checkDirectory(root, [](const dirent& entry) {
    return !strcmp(entry.d_name, "identity") || !strcmp(entry.d_name, identity_backup::AdminPath + 1) ||
           !strcmp(entry.d_name, identity_backup::AdminPending + 1);
  }) && checkDirectory(path, [](const dirent& entry) { return !strcmp(entry.d_name, "_main.id.tmp"); });
}
const uint8_t* verifiedKey() { return verified ? publicKey : nullptr; }

bool identityReady(const uint8_t* key) {
  if (stage != Used && ((stage != Fresh && stage != Unknown) || !setStage(Used))) return false;
  memcpy(publicKey, key, sizeof(publicKey));
  verified = true;
  return true;
}

/// Return true only if every byte of a nonempty partition reads as erased.
static bool blank(const esp_partition_t* partition) {
  if (!partition || !partition->size) return false;
  uint8_t block[512];
  for (size_t offset = 0; offset < partition->size; offset += sizeof(block)) {
    const size_t bytes = min<size_t>(sizeof(block), partition->size - offset);
    if (esp_partition_read(partition, offset, block, bytes) != ESP_OK) return false;
    for (size_t i = 0; i < bytes; ++i) if (block[i] != 0xff) return false;
  }
  return true;
}

/// Disable transmission, record the pending erase and verify an empty LittleFS.
static bool clearFilesystem() {
  radio_driver.disableTx();
  verified = false;
  if (!setStage(Erasing)) return false;
  LittleFS.end();
  const auto* partition = filesystemPartition();
  if (!partition || LittleFS.mountpoint()) return false;
  // Match Arduino's LittleFS formatter even when recovery skipped the initial mount.
  const bool watchdog = disableCore0WDT();
  const esp_err_t formatted = esp_littlefs_format_partition(partition);
  if (watchdog) enableCore0WDT();
  return formatted == ESP_OK && LittleFS.begin(false) && filesystemEmpty();
}

bool eraseServerStorage() {
#ifdef WITH_MQTT_OBSERVER
  observer::stop();
#endif
  if (!clearFilesystem()) return false;
#ifdef WITH_MQTT_OBSERVER
  if (!observer::eraseSavedConfig()) return false;
#endif
  return setStage(Fresh);
}

bool eraseStorage(bool rebuild) {
  if (!clearFilesystem()) return false;
  const auto* nvs = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
  if (nvs_flash_erase() != ESP_OK || !blank(nvs) || nvs_flash_init() != ESP_OK) return false;
  return setStage(rebuild ? Used : Fresh);
}

[[noreturn]] void recovery() {
  radio_driver.disableTx();
  SerialCommandReader reader;
  char line[40];
  for (;;) {
    if (reader.read(Serial, line) && !strcmp(line, "erase m7 storage confirm")) {
      if (eraseStorage()) ESP.restart();
      Serial.println("Erase incomplete. TX off.");
    }
    delay(10);
  }
}
}

void mountM7Filesystem() {
  using namespace m7;
  stage = readStage();
  if (stage != Fault && stage != Erasing) {
    const bool mounted = LittleFS.begin(false);
    if (mounted && stage != Formatting) return;
    // Commit intent before the first format. Never reformat a mounted volume.
    if ((stage == Formatting || (stage == Unknown && blank(filesystemPartition()) && setStage(Formatting))) &&
        (mounted || LittleFS.begin(true)) && filesystemEmpty() && setStage(Fresh)) return;
  }
  Serial.println("Storage unavailable. TX off. Back up flash before recovery.");
  recovery();
}
