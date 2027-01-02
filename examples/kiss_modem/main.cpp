#include <Arduino.h>
#include <target.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/IdentityStore.h>
#include "KissModem.h"
#include <helpers/LoRaStorage.h>

#if defined(NRF52_PLATFORM)
  #include <InternalFileSystem.h>
#elif defined(ESP32)
  #include <LittleFS.h>
#else
  #include <InternalFileSystem.h>
#endif

#if defined(KISS_UART_RX) && defined(KISS_UART_TX)
  #include <HardwareSerial.h>
#endif

#define NOISE_FLOOR_CALIB_INTERVAL_MS 2000
#define USB_TX_TIMEOUT_MS 50
#define USB_TX_BUFFER_SIZE 1024

// Keep the build identifier in the image while GetVersion reports the KISS protocol level.
extern "C" const char meshcore_firmware_version[] = FIRMWARE_VERSION;

StdRNG rng;
mesh::LocalIdentity identity;
KissModem* modem;
static uint32_t next_noise_floor_calib_ms = 0;

static FILESYSTEM* storage;
static constexpr char ProfilePath[] = "/kiss_radio";
static constexpr size_t RadioBytes = 11;
static_assert(offsetof(RadioConfig, tx_power) + 1 == RadioBytes, "KISS profile layout");

/// Convert saved KISS radio units to the common LoRa profile.
static LoRaProfile profile(const RadioConfig& config) {
  float width = 0;
  LoRaProfile::bandwidthFromHz(config.bw_hz, width);
  return {config.freq_hz / 1000000.0f, width, config.sf, config.cr,
          static_cast<int8_t>(config.tx_power)};
}

/// Read a complete KISS record without applying its settings or grant.
static lora::State readRadio(File& file, RadioConfig& config) {
  if ((file.size() != RadioBytes + lora::TailSize &&
       file.size() != RadioBytes + lora::BindingSize + lora::TailSize) ||
      file.read(reinterpret_cast<uint8_t*>(&config), RadioBytes) != RadioBytes ||
      !RadioConfig::validFrequency(config.freq_hz)) return lora::State::Fault;
  const auto p = profile(config);
  const auto state = lora::verify(file, lora::seed("kiss", p));
  if (state == lora::State::Unknown || !p.valid()) return lora::State::Fault;
  return state;
}

/// Write the KISS radio record with an attached TX permission.
static bool savePermission(const RadioConfig& config, const LoRaProfile& p, bool enabled) {
  return lora::save(storage, ProfilePath, "kiss", p, enabled, [&](Stream& file) {
    return file.write(reinterpret_cast<const uint8_t*>(&config), RadioBytes) == RadioBytes;
  }, nullptr, [](File& file, const char*) {
    RadioConfig previous{};
    return readRadio(file, previous);
  });
}

/// Apply or revoke local TX authorization and report a KISS error code.
static uint8_t setPermission(const RadioConfig& config, bool enable) {
  const auto p = profile(config);
  if (!enable) {
    radio_driver.disableTx();
    // A fresh modem has no complete profile to save and no grant to revoke.
    if (!p.valid() && file_snapshot::missing(storage, ProfilePath) &&
        file_snapshot::missing(storage, "/kiss_radio.bak") &&
        !lora::otherGrantMayExist(storage, ProfilePath)) return 0;
    const auto result = lora::revoke(storage, ProfilePath, "kiss", p, [&]() {
      return savePermission(config, p, false);
    });
    return result == lora::Revocation::Saved ? 0 : HW_ERR_STORAGE;
  }
  if (enable && !radio_driver.ready(p)) return HW_ERR_INVALID_PARAM;
  if (!savePermission(config, p, true)) {
    radio_driver.disableTx();
    return HW_ERR_STORAGE;
  }
  if (!lora::clearRevocation(storage, ProfilePath)) {
    radio_driver.disableTx();
    return HW_ERR_STORAGE;
  }
  return radio_driver.authorize(p) ? 0 : HW_ERR_INVALID_PARAM;
}

/// Load the saved profile and grant before binding KISS provisioning.
static void loadRadio() {
  RadioConfig config{};
  // An unreadable primary may still contain a valid grant on the next boot.
  bool storedGrant = false;
  const char* paths[] = {ProfilePath, "/kiss_radio.bak"};
  for (const char* path : paths) {
    File file = storage->open(path);
    const bool primary = path == ProfilePath;
    if (primary) storedGrant = file || !file_snapshot::missing(storage, ProfilePath);
    if (!file) continue;
    RadioConfig candidate{};
    const auto state = readRadio(file, candidate);
    file.close();
    if (state == lora::State::Fault) continue;
    config = candidate;
    if (primary) storedGrant = state == lora::State::On && !lora::revoked(storage, ProfilePath);
    radio_driver.configure(profile(config), primary && storedGrant);
    break;
  }
  modem->setProvisioning(config, setPermission, storedGrant && !lora::revoked(storage, ProfilePath));
}

/// Mount storage and load or create the local identity.
void loadOrCreateIdentity() {
#if defined(NRF52_PLATFORM)
  mountNrf52Filesystem(InternalFS);
  storage = &InternalFS;
  IdentityStore store(InternalFS, "");
#elif defined(ESP32)
  mountM7Filesystem();
  storage = &LittleFS;
  IdentityStore store(LittleFS, "/identity");
#else
  #error "Filesystem not defined"
#endif

  if (!store.loadOrCreateMain(identity, radio_new_identity)) {
    file_snapshot::storageError();
  }

}

/// Apply KISS radio parameters to the driver.
bool onSetRadio(float freq, float bw, uint8_t sf, uint8_t cr) {
  return radio_driver.setParams(freq, bw, sf, cr);
}

/// Apply requested transmit power to the driver.
bool onSetTxPower(uint8_t power) {
  return radio_driver.setTxPower(power);
}

/// Read current radio RSSI in dBm.
float onGetCurrentRssi() {
  return radio_driver.getCurrentRSSI();
}

/// Return received, transmitted and receive-error counters.
void onGetStats(uint32_t* rx, uint32_t* tx, uint32_t* errors) {
  *rx = radio_driver.getPacketsRecv();
  *tx = radio_driver.getPacketsSent();
  *errors = radio_driver.getPacketsRecvErrors();
}

/// Deliver one pending raw RF frame to the KISS host.
void pollRadioRx() {
  uint8_t rx_buf[256];
  int rx_len = radio_driver.recvRaw(rx_buf, sizeof(rx_buf));
  if (rx_len > 0) {
    int8_t snr = (int8_t)(radio_driver.getLastSNR() * 4);
    int8_t rssi = (int8_t)radio_driver.getLastRSSI();
    modem->onPacketReceived(snr, rssi, rx_buf, rx_len);
  }
}

/// Apply a boosted-gain request to the radio driver.
bool onSetRxBoostedGain(bool enable) {
  return radio_driver.setRxBoostedGainMode(enable);
}

/// Read the radio driver boosted-gain setting.
bool onGetRxBoostedGain() {
  return radio_driver.getRxBoostedGainMode();
}

/// Initialize board, radio, storage, identity and KISS transport.
void setup() {
  Serial.begin(115200);
  board.begin();

  radio_init();

  radio_driver.begin();

  rng.begin(radio_driver.getRngSeed());
  loadOrCreateIdentity();

  sensors.begin();

#if defined(KISS_UART_RX) && defined(KISS_UART_TX)
#if defined(ESP32)
  Serial1.setPins(KISS_UART_RX, KISS_UART_TX);
  Serial1.begin(115200);
#elif defined(NRF52_PLATFORM)
  ((Uart *)&Serial1)->setPins(KISS_UART_RX, KISS_UART_TX);
  Serial1.begin(115200);
#else
  #error "KISS UART not supported on this platform"
#endif
  modem = new KissModem(Serial1, identity, rng, radio_driver, board, sensors);
#else
  uint32_t start = arduinoMonotonicMillis();
  while (!Serial && arduinoMonotonicMillis() - start < 3000) delay(10);
  delay(100);
#if defined(ESP32) && defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(USB_TX_TIMEOUT_MS);
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE
  // HWCDC only. TinyUSB's USBCDC TX buffer is fixed at build time.
  Serial.setTxBufferSize(USB_TX_BUFFER_SIZE);
#endif
#endif
  modem = new KissModem(Serial, identity, rng, radio_driver, board, sensors);
#endif

  modem->setRadioCallback(onSetRadio);
  modem->setTxPowerCallback(onSetTxPower);
  modem->setGetCurrentRssiCallback(onGetCurrentRssi);
  modem->setGetStatsCallback(onGetStats);
  modem->setPollRxCallback(pollRadioRx);
  if (radio_driver.supportsRxBoostedGain()) {
    modem->setRxBoostedGainCallbacks(onSetRxBoostedGain, onGetRxBoostedGain);
  }
  modem->begin();
  loadRadio();

  board.onBootComplete();
}

/// Service KISS, radio reception, board housekeeping and calibration.
void loop() {
  modem->loop();

  if (!modem->isActuallyTransmitting() && !modem->isHostOutputBackedUp()) {
    pollRadioRx();
  }

  board.loop();

  if ((uint32_t)(arduinoMonotonicMillis() - next_noise_floor_calib_ms) >= NOISE_FLOOR_CALIB_INTERVAL_MS) {
    radio_driver.triggerNoiseFloorCalibrate(0);
    next_noise_floor_calib_ms = arduinoMonotonicMillis();
  }
  radio_driver.loop();
}
