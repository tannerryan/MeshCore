#include <helpers/FileSnapshot.h>
#include <helpers/IdentityBackup.h>
#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>

#include "MyMesh.h"
#include <helpers/SerialCommandReader.h>
#ifdef WITH_MQTT_OBSERVER
#include <helpers/observer/Observer.h>
#endif

#ifdef ETHERNET_ENABLED
  #define ETHERNET_CLI_BANNER "MeshCore Repeater CLI"
  #include <helpers/nrf52/EthernetCLI.h>
#endif

StdRNG fast_rng;
SimpleMeshTables tables;

MyMesh the_mesh(board, radio_driver, *new ArduinoMillis(), fast_rng, rtc_clock, tables);

#ifdef OBSERVER_ONLY
static char command[160];
#else
static char command[176];  // Room for a tagged identity import and the full admin password.
#endif
static SerialCommandReader commandReader;
#ifdef ETHERNET_ENABLED
static char ethernet_command[160];
#endif

#if !defined(NRF52_PLATFORM)
static constexpr unsigned long FirstSleepMs = 120000;
static bool firstSleepDelayElapsed;
#endif

/// Initialize hardware and storage, load the identity and start the selected repeater or observer services.
void setup() {
  Serial.begin(115200);
  delay(1000);

  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

#if defined(MESH_DEBUG) && defined(NRF52_PLATFORM)
  // give some extra time for serial to settle so
  // boot debug messages can be seen on terminal
  delay(5000);
#endif

#ifdef DISPLAY_CLASS
  if (display.begin()) {
    display.startFrame();
    display.setCursor(0, 0);
    display.print("Please wait...");
    display.endFrame();
  }
#endif

  radio_init();

  fast_rng.begin(radio_driver.getRngSeed());

  FILESYSTEM* fs;
#if defined(NRF52_PLATFORM)
  mountNrf52Filesystem(InternalFS);
  fs = &InternalFS;
  IdentityStore store(InternalFS, "");
#elif defined(ESP32)
  mountM7Filesystem();
  fs = &LittleFS;
  IdentityStore store(LittleFS, "/identity");
#else
  #error "need to define filesystem"
#endif
  const auto initialize = !strcmp(the_mesh.getRole(), "repeater") ? identity_backup::initializeAdmin : nullptr;
  if (!store.loadOrCreateMain(the_mesh.self_id, radio_new_identity, initialize)) {
    file_snapshot::storageError();
  }

#ifdef OBSERVER_ONLY
  Serial.print("Observer ID: ");
#else
  Serial.print("Repeater ID: ");
#endif
  mesh::Utils::printHex(Serial, the_mesh.self_id.pub_key, PUB_KEY_SIZE); Serial.println();

  command[0] = 0;
#ifdef ETHERNET_ENABLED
  ethernet_command[0] = 0;
#endif

  sensors.begin();

  the_mesh.begin(fs);

#ifdef WITH_MQTT_OBSERVER
  const auto* prefs = the_mesh.getNodePrefs();
  observer::reportRadio(
#ifdef OBSERVER_ONLY
                        false);
#else
                        !prefs->disable_fwd);
#endif
  board.setInhibitSleep(observer::start(the_mesh.self_id, prefs->node_name, !strcmp(the_mesh.getRole(), "repeater")));
#endif

#ifdef DISPLAY_CLASS
  ui_task.begin(the_mesh.getNodePrefs(), FIRMWARE_BUILD_DATE, FIRMWARE_VERSION, "< Repeater >");
#endif

#ifdef ETHERNET_ENABLED
  ethernet_start_task(the_mesh.getNodePrefs()->ethernet_password, "repeater");
#endif


  board.onBootComplete();
}

/// Service commands, mesh traffic and peripherals, then request sleep when idle and enabled.
void loop() {
  if (commandReader.read(Serial, command, true, [] { the_mesh.invalidateRegionsLoad(); })) {
#ifdef WITH_MQTT_OBSERVER
    if (observer::handleCommand(command)) {
      board.setInhibitSleep(observer::active());
    } else {
#endif
    char reply[163];
    reply[0] = 0;
#ifdef ETHERNET_ENABLED
    if (!ethernet_local(command, reply, "repeater") && !ethernet_handle_command(command, reply)) {
      if (!strcmp(command, "erase")) ethernet_enable(false);
      the_mesh.handleCommand(0, command, reply, true);
      ethernet_set_password(the_mesh.getNodePrefs()->ethernet_password);
    }
#else
    the_mesh.handleCommand(0, command, reply, true);  // NOTE: there is no sender_timestamp via serial!
#endif
    if (reply[0]) {
      Serial.print("  -> "); Serial.println(reply);
      IdentityStore::clearBytes(reply, sizeof(reply));
    }

#ifdef WITH_MQTT_OBSERVER
      const auto* prefs = the_mesh.getNodePrefs();
      observer::reportRadio(
#ifdef OBSERVER_ONLY
                            false);
#else
                            !prefs->disable_fwd);
#endif
    }
#endif
    IdentityStore::clearBytes(command, sizeof(command));
  }

  board.loop();   // let the board feed its watchdog, run periodic housekeeping

#ifdef ETHERNET_ENABLED
  if (ethernet_read_line(ethernet_command, sizeof(ethernet_command), the_mesh)) {
    char reply[163];
    reply[0] = 0;
    if (!ethernet_handle_command(ethernet_command, reply)) {
      the_mesh.handleCommand(0, ethernet_command, reply, false, ethernetReplySession);
    }
    ethernet_send_reply(reply);
    ethernet_command[0] = 0;
  }
#endif

  the_mesh.loop();
  sensors.loop();
#ifdef DISPLAY_CLASS
  ui_task.loop();
#endif
  rtc_clock.tick();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif
#if !defined(NRF52_PLATFORM)
  if (!firstSleepDelayElapsed) firstSleepDelayElapsed = millis() > FirstSleepMs;
#endif
  if (!the_mesh.getNodePrefs()->powersaving_enabled) return;
#if defined(NRF52_PLATFORM)
  if (!the_mesh.hasPendingWork()) board.sleep(0);
#else
  if (firstSleepDelayElapsed && !Serial.available()) {
    const uint32_t sleepMs = the_mesh.idleSleepMillis();
    if (sleepMs) board.sleepMillis(sleepMs);
  }
#endif
}
