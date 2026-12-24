#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>
#include "MyMesh.h"

#if defined(ENABLE_WIFI_INTERFACE) && defined(ENABLE_ESP_MDNS)
#define HAS_ESP_MDNS
#include <ESPmDNS.h>
#endif

/// Parse unsigned decimal input without relying on target C library conversion.
static uint32_t _atoi(const char* sp) {
  uint32_t n = 0;
  while (*sp && *sp >= '0' && *sp <= '9') {
    n *= 10;
    n += (*sp++ - '0');
  }
  return n;
}

// interface manager
#include <helpers/MultiSerialInterface.h>
MultiSerialInterface interface_manager;

// include bluetooth interface
#if defined(BLE_PIN_CODE)
  #ifdef ESP32
    // include esp32 bluetooth interface
    #include <helpers/esp32/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #elif defined(NRF52_PLATFORM)
    // include nrf52 bluetooth interface
    #include <helpers/nrf52/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #else
    #error "SerialBLEInterface is not defined for this platform"
  #endif
#endif

#ifdef ENABLE_WIFI_INTERFACE
  #ifndef TCP_PORT
    #define TCP_PORT 5000
  #endif
  #include <helpers/wifi/SerialWifiInterface.h>
  #ifndef ETHERNET_USE_CH390
    SerialWifiInterface wifi_interface;
  #endif
#endif

// include usb interface
#if defined(ENABLE_USB_INTERFACE)
  #include <helpers/ArduinoSerialInterface.h>
  ArduinoSerialInterface usb_serial_interface;
#endif

// include ethernet interface
#if defined(ETHERNET_ENABLED)
  #include <helpers/ethernet/EthernetInterface.h>
  ETHERNET_CLASS ethernet_interface;
#endif

// include hardware serial interface
#if defined(SERIAL_RX)
  #include <helpers/ArduinoSerialInterface.h>
  ArduinoSerialInterface hardware_serial_interface;
  HardwareSerial companion_serial(1);
#endif

// platform file system
#if defined(NRF52_PLATFORM)
  #include <InternalFileSystem.h>
  DataStore store(InternalFS, rtc_clock);

  /// Mount the separate M1 contact filesystem.
  static Adafruit_LittleFS& mountContactStorage() {
    static Adafruit_LittleFS contacts;
    if (!m1::mountSecondary(contacts)) m1::storageError();
    return contacts;
  }
#elif defined(ESP32)
  #include <LittleFS.h>
  DataStore store(LittleFS, rtc_clock);
#endif

/* GLOBAL OBJECTS */
StdRNG fast_rng;
SimpleMeshTables tables;
MyMesh the_mesh(radio_driver, fast_rng, rtc_clock, tables, store);

/* END GLOBAL OBJECTS */

/// Initialize hardware, storage, radio and companion transports.
void setup() {
  Serial.begin(115200);
  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

#ifdef DISPLAY_CLASS
  DisplayDriver* disp = NULL;
  if (display.begin()) {
    disp = &display;
    disp->startFrame();
  #ifdef ST7789
    disp->setTextSize(2);
  #endif
    disp->drawTextCentered(disp->width() / 2, 28, "Loading...");
    disp->endFrame();
  }
#endif

  radio_init();

  fast_rng.begin(radio_driver.getRngSeed());

#if defined(NRF52_PLATFORM)
  mountNrf52Filesystem(InternalFS);
  store.begin(&mountContactStorage());
  the_mesh.begin();
#elif defined(ESP32)
  mountM7Filesystem();
  store.begin();
  the_mesh.begin();
#else
  #error "need to define filesystem"
#endif

#ifdef BLE_PIN_CODE // 123456 by default
  if (the_mesh.getNodePrefs()->ble_pin == 0) {
#ifdef DISPLAY_CLASS
    if (disp != NULL && BLE_PIN_CODE == 123456) {
      StdRNG rng;
      the_mesh.setBLEPin(rng.nextInt(100000, 999999)); // random pin each session
    } else {
      the_mesh.setBLEPin(BLE_PIN_CODE); // otherwise static pin
    }
#else
    the_mesh.setBLEPin(BLE_PIN_CODE); // otherwise static pin
#endif
  } else {
    the_mesh.setBLEPin(the_mesh.getNodePrefs()->ble_pin);
  }
#else
  the_mesh.setBLEPin(0);
#endif

// add bluetooth interface
#if defined(BLE_PIN_CODE)
  char *prefix = BLE_NAME_PREFIX;
  char *ble_name = the_mesh.getNodePrefs()->node_name;
  if (the_mesh.getNodePrefs()->ble_name[0]) {
    prefix = "";
    ble_name = the_mesh.getNodePrefs()->ble_name;
  }
  bluetooth_interface.begin((const char *) prefix, ble_name, the_mesh.getBLEPin());
  interface_manager.addInterface(InterfaceType::Bluetooth, &bluetooth_interface);
#endif

// Join only an explicitly configured network. Preferences take effect at reboot.
#ifdef ENABLE_WIFI_INTERFACE
  const auto* prefs = the_mesh.getNodePrefs();
  const bool wifiConfigured = prefs->wifi_enabled && prefs->wifi_ssid[0] &&
      settings::validWifiPassword(prefs->wifi_pwd);
  if (wifiConfigured) {
    board.setInhibitSleep(true);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(prefs->wifi_ssid, prefs->wifi_pwd);
  }
#endif

// add usb interface
#if defined(ENABLE_USB_INTERFACE)
  usb_serial_interface.begin(Serial);
  interface_manager.addInterface(InterfaceType::USB, &usb_serial_interface);
#endif

// Both Ethernet implementations recover asynchronously. Register once even
// if the cable or a DHCP server is absent at boot.
#if defined(ETHERNET_ENABLED)
  ethernet_interface.begin();
  interface_manager.addInterface(InterfaceType::Ethernet, &ethernet_interface);
#endif

// The CH390 listener binds all local interfaces, including Wi-Fi.
#if defined(ENABLE_WIFI_INTERFACE) && !defined(ETHERNET_USE_CH390)
  if (wifiConfigured) {
    wifi_interface.begin(TCP_PORT);
    interface_manager.addInterface(InterfaceType::WiFi, &wifi_interface);
  }
#endif

#ifdef HAS_ESP_MDNS
  if (wifiConfigured && the_mesh.tcpEnabled()) {
    const char* nodeName = the_mesh.getNodeName();

    // "meshcore_" prefix + sanitized node name, capped at 63 chars (max DNS label length)
    char mdnsName[64];
    const size_t prefixLen = snprintf(mdnsName, sizeof(mdnsName), "meshcore_");
    size_t pos = prefixLen;
    for (size_t i = 0; nodeName[i] != '\0' && pos < sizeof(mdnsName) - 1; ++i) {
      const char c = nodeName[i];
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_') {
        mdnsName[pos++] = c;
      }
    }
    mdnsName[pos] = '\0';

    if (!MDNS.begin(mdnsName)) {
      WIFI_DEBUG_PRINTLN("mDNS failed to start!");
    } else {
      MDNS.addService("meshcore", "tcp", TCP_PORT);
      MDNS.addServiceTxt("meshcore", "tcp", "node-name", nodeName);
      MDNS.addServiceTxt("meshcore", "tcp", "firmware-version", FIRMWARE_VERSION);
      char protocol[12];
      snprintf(protocol, sizeof(protocol), "%d", (int)FIRMWARE_VER_CODE);
      MDNS.addServiceTxt("meshcore", "tcp", "protocol-version", (const char*)protocol);
      MDNS.addServiceTxt("meshcore", "tcp", "build-date", __DATE__);
      MDNS.addServiceTxt("meshcore", "tcp", "build-time", __TIME__);
    }
  }
#endif

// add hardware serial interface
#if defined(SERIAL_RX)
  companion_serial.setPins(SERIAL_RX, SERIAL_TX);
  companion_serial.begin(115200);
  hardware_serial_interface.begin(companion_serial);
  interface_manager.addInterface(InterfaceType::HardwareSerial, &hardware_serial_interface);
#endif

  the_mesh.startInterface(interface_manager);
  sensors.begin();

#if ENV_INCLUDE_GPS == 1
  the_mesh.applyGpsPrefs();
#endif

#ifdef DISPLAY_CLASS
  ui_task.begin(disp, &sensors, the_mesh.getNodePrefs(), &interface_manager, &the_mesh, the_mesh.getBLEPin(), FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
  the_mesh.setListener(&ui_task);
#endif

  board.onBootComplete();
}

/// Service transports, mesh and sensors during display refresh waits.
/// Called from loop and the display busy hook.
static void loopCore() {
  interface_manager.loop();
  the_mesh.loop();
  sensors.loop();
}

/// Advance device work, UI, clock, watchdog and idle sleep.
void loop() {
  loopCore();
#ifdef DISPLAY_CLASS
  ui_task.loop();
#endif
  rtc_clock.tick();
  board.loop();
#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif

  if (!the_mesh.hasPendingWork()) {
#if defined(NRF52_PLATFORM)
    board.sleep(0); // nrf ignores seconds param, sleeps whenever possible
#endif
  }

}
