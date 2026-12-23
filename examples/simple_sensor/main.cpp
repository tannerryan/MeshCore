#include <helpers/FileSnapshot.h>
#include "SensorMesh.h"
#include <helpers/SerialCommandReader.h>

/// Monitor battery history and send alerts at two voltage thresholds.
class MyMesh : public SensorMesh {
public:
  /// Bind the mesh services and configure a day of five-minute battery samples.
  MyMesh(mesh::MainBoard& board, mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::MeshTables& tables)
     : SensorMesh(board, radio, ms, rng, rtc, tables), 
       battery_data(battery_samples, sizeof(battery_samples) / sizeof(battery_samples[0]), 5 * 60 * 1000)
  {
  }

protected:
  Trigger low_batt, critical_batt;
  TimeSeriesData::Sample battery_samples[12 * 24];  // 24 hours at five-minute intervals
  TimeSeriesData  battery_data;

  /// Record battery voltage and evaluate both low and critical alert conditions.
  void onSensorDataRead(uint32_t sample_time_ms) override {
    float batt_voltage = getVoltage(TELEM_CHANNEL_SELF);

    battery_data.recordData(sample_time_ms, batt_voltage);
    alertIf(batt_voltage < 3.4f, critical_batt, HIGH_PRI_ALERT, "Battery is critical!");
    alertIf(batt_voltage < 3.6f, low_batt, LOW_PRI_ALERT, "Battery is low");
  }

  /// Write one battery summary for the requested age range if the result fits.
  int querySeriesData(uint32_t start_secs_ago, uint32_t end_secs_ago, MinMaxAvg dest[], int max_num) override {
    if (max_num <= 0) return 0;
    battery_data.calcMinMaxAvg(_ms->getMillis(), start_secs_ago, end_secs_ago, &dest[0], TELEM_CHANNEL_SELF, LPP_VOLTAGE);
    return 1;
  }

  /// Handle the example magic command and leave other commands to the common CLI.
  bool handleCustomCommand(uint32_t sender_timestamp, char* command, char* reply) override {
    if (strcmp(command, "magic") == 0) {
      strcpy(reply, "**Magic now done**");
      return true;
    }
    return false;
  }
};

StdRNG fast_rng;
SimpleMeshTables tables;

MyMesh the_mesh(board, radio_driver, *new ArduinoMillis(), fast_rng, rtc_clock, tables);

static char command[160];

/// Initialize the sensor hardware and storage, load the node identity and start the mesh.
void setup() {
  Serial.begin(115200);
  delay(1000);

  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

#ifdef DISPLAY_CLASS
  if (display.begin()) {
    display.startFrame();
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
#else
  #error "need to define filesystem"
#endif
  if (!store.loadOrCreateMain(the_mesh.self_id, radio_new_identity)) {
    file_snapshot::storageError();
  }

  Serial.print("Sensor ID: ");
  mesh::Utils::printHex(Serial, the_mesh.self_id.pub_key, PUB_KEY_SIZE); Serial.println();

  command[0] = 0;

  sensors.begin();

  the_mesh.begin(fs);

#ifdef DISPLAY_CLASS
  ui_task.begin(the_mesh.getNodePrefs(), FIRMWARE_BUILD_DATE, FIRMWARE_VERSION, "< Sensor >");
#endif

}

/// Service local commands, sensor readings, mesh traffic and board housekeeping.
void loop() {
  static SerialCommandReader reader;
  if (reader.read(Serial, command, true)) {
    char reply[163]{};
    the_mesh.handleCommand(nullptr, 0, command, reply, true);
    if (reply[0]) {
      Serial.print("  -> ");
      Serial.println(reply);
    }
  }

  board.loop();   // let the board feed its watchdog, run periodic housekeeping

  the_mesh.loop();
  sensors.loop();
#ifdef DISPLAY_CLASS
  ui_task.loop();
#endif
  rtc_clock.tick();
#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif
}
