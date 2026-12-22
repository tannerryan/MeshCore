#include <Arduino.h>
#include <target.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/IdentityStore.h>
#include "KissModem.h"
#include <helpers/LoRaStorage.h>

#if defined(NRF52_PLATFORM)
  #include <InternalFileSystem.h>
#elif defined(ESP32)
  #include <SPIFFS.h>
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

static LoRaProfile profile(const RadioConfig& config) {
  return {config.freq_hz / 1000000.0f, config.bw_hz / 1000.0f, config.sf, config.cr,
          static_cast<int8_t>(config.tx_power)};
}

static bool savePermission(const RadioConfig& config, const LoRaProfile& p, bool enabled) {
  return lora::save(storage, ProfilePath, "kiss", p, enabled, [&](Stream& file) {
    return file.write(reinterpret_cast<const uint8_t*>(&config), RadioBytes) == RadioBytes;
  });
}

static uint8_t setPermission(const RadioConfig& config, bool enable) {
  const auto p = profile(config);
  if (!enable) {
    radio_driver.disableTx();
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
  if (!lora::clearRevocation(storage)) {
    radio_driver.disableTx();
    return HW_ERR_STORAGE;
  }
  return radio_driver.authorize(p) ? 0 : HW_ERR_INVALID_PARAM;
}

static void loadRadio() {
  RadioConfig config{};
  File file = storage->open(ProfilePath);
  // An unreadable primary may still contain a valid grant on the next boot.
  bool storedGrant = file || !file_snapshot::missing(storage, ProfilePath);
  if (file) {
    if ((file.size() == RadioBytes + lora::TailSize
#ifdef ARDUINO_ARCH_ESP32
         || file.size() == RadioBytes + lora::BindingSize + lora::TailSize
#endif
        ) &&
        file.read(reinterpret_cast<uint8_t*>(&config), RadioBytes) == RadioBytes) {
      const auto p = profile(config);
      const auto state = lora::verify(file, lora::seed("kiss", p));
      if (state != lora::State::Unknown && p.valid()) {
        storedGrant = state == lora::State::On && !lora::revoked(storage);
        radio_driver.configure(p, storedGrant);
      } else {
        config = {};
      }
    } else {
      config = {};
    }
    file.close();
  }
  modem->setProvisioning(config, setPermission, storedGrant && !lora::revoked(storage));
}

void loadOrCreateIdentity() {
#if defined(NRF52_PLATFORM)
  mountNrf52Filesystem(InternalFS);
  storage = &InternalFS;
  IdentityStore store(InternalFS, "");
#elif defined(ESP32)
  mountM7Filesystem();
  storage = &SPIFFS;
  IdentityStore store(SPIFFS, "/identity");
#else
  #error "Filesystem not defined"
#endif

  if (!store.loadOrCreateMain(identity, radio_new_identity)) {
    file_snapshot::storageError();
  }

}

void onSetRadio(float freq, float bw, uint8_t sf, uint8_t cr) {
  radio_driver.setParams(freq, bw, sf, cr);
}

void onSetTxPower(uint8_t power) {
  radio_driver.setTxPower(power);
}

float onGetCurrentRssi() {
  return radio_driver.getCurrentRSSI();
}

void onGetStats(uint32_t* rx, uint32_t* tx, uint32_t* errors) {
  *rx = radio_driver.getPacketsRecv();
  *tx = radio_driver.getPacketsSent();
  *errors = radio_driver.getPacketsRecvErrors();
}

void pollRadioRx() {
  uint8_t rx_buf[256];
  int rx_len = radio_driver.recvRaw(rx_buf, sizeof(rx_buf));
  if (rx_len > 0) {
    int8_t snr = (int8_t)(radio_driver.getLastSNR() * 4);
    int8_t rssi = (int8_t)radio_driver.getLastRSSI();
    modem->onPacketReceived(snr, rssi, rx_buf, rx_len);
  }
}

bool onSetRxBoostedGain(bool enable) {
  return radio_driver.setRxBoostedGainMode(enable);
}

bool onGetRxBoostedGain() {
  return radio_driver.getRxBoostedGainMode();
}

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
  // HWCDC only; TinyUSB's USBCDC TX buffer is fixed at build time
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
