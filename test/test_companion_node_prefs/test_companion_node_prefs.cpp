#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <utility>

#include "helpers/CompanionNodePrefs.h"

namespace {

/// Synthetic replay stream used by the companion node prefs test.
class ReplayStream : public Stream {
  std::string text;
  size_t pos = 0;

public:
  /// Initialize the input stream from fixture text.
  explicit ReplayStream(std::string input) : text(std::move(input)) { }

  /// Return unread bytes from the simulated input stream.
  int available() override { return static_cast<int>(text.size() - pos); }
  /// Read one byte from the simulated input stream.
  int read() override { return pos < text.size() ? static_cast<unsigned char>(text[pos++]) : -1; }
  /// Inspect the next simulated input byte without consuming it.
  int peek() override { return pos < text.size() ? static_cast<unsigned char>(text[pos]) : -1; }
};

/// Synthetic capture stream used by the companion node prefs test.
class CaptureStream : public Stream {
  std::string _text;

public:
  /// Write bytes to the simulated output stream.
  size_t write(uint8_t value) override {
    _text.push_back(static_cast<char>(value));
    return 1;
  }

  /// Write bytes to the simulated output stream.
  size_t write(const uint8_t* buffer, size_t size) override {
    _text.append(reinterpret_cast<const char*>(buffer), size);
    return size;
  }

  /// Return captured text from the fixture stream.
  const std::string& text() const { return _text; }
};

} // namespace

/// Check the same tuning limits on CLI input and stored settings.
TEST(CompanionNodePrefs, RejectsOutOfRangeRadioTuningBeforeSaving) {
  NodePrefs prefs;
  char reply[80];
  const char* valid[] = {"set int.thresh 255", "set rxdelay 19.875", "set multi.acks 1"};
  for (const char* command : valid) {
    ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand(command, 0, reply));
    EXPECT_STREQ(reply, "OK") << command;
  }
  const char* invalid[] = {"set int.thresh 256", "set int.thresh -1", "set int.thresh 12x",
                           "set rxdelay 20.000001", "set rxdelay nan", "set rxdelay 1x", "set multi.acks 2"};
  for (const char* command : invalid) {
    ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand(command, 0, reply));
    EXPECT_EQ(strncmp(reply, "Error", 5), 0) << command;
  }
  CaptureStream output;
  ASSERT_TRUE(prefs.saveSerial(output));
  ReplayStream input(output.text());
  NodePrefs loaded;
  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_EQ(loaded.interference_threshold, 255);
  EXPECT_FLOAT_EQ(loaded.rx_delay_base, 19.875f);
  EXPECT_EQ(loaded.multi_acks, 1);

  for (const char* record : {"{radio:{int_thr:256}}", "{radio:{rxdelay:21}}", "{radio:{multi_ack:2}}"}) {
    ReplayStream invalidRecord(record);
    EXPECT_FALSE(loaded.loadSerial(invalidRecord)) << record;
  }
}

/// Only a valid radio edit should mark the node settings dirty.
TEST(CompanionNodePrefs, RejectsMalformedAgcAndPathMode) {
  NodePrefs prefs;
  char reply[80];
  for (const char* command : {"set agc.reset.interval nonsense", "set agc.reset.interval -4",
                              "set agc.reset.interval 1021", "set path.hash.mode nonsense",
                              "set path.hash.mode 256", "set path.hash.mode -1"}) {
    ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand(command, 0, reply));
    EXPECT_EQ(strncmp(reply, "Error", 5), 0) << command;
  }
  EXPECT_EQ(prefs.agc_reset_interval, settings::DefaultAgcResetSeconds / 4);
  EXPECT_EQ(prefs.path_hash_mode, 2);
  EXPECT_FALSE(prefs.isDirty());
  ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand("set path.hash.mode 1", 0, reply));
  EXPECT_STREQ(reply, "OK");
  EXPECT_EQ(prefs.path_hash_mode, 1);
  EXPECT_TRUE(prefs.isDirty());
  prefs.clearDirty();
  EXPECT_FALSE(prefs.getRadioPrefs()->isDirty());
}

/// Validate the full token before reducing a mode to a byte or a timeout to milliseconds.
TEST(CompanionNodePrefs, RestoresInvalidFieldsIndependently) {
  NodePrefs prefs;
  prefs.path_hash_mode = 1;
  ReplayStream input("{radio:{hash_mode:256,multi_ack:1},gps:{ffix:4294968,int:17}}");
  ASSERT_TRUE(prefs.loadSerial(input));
  EXPECT_EQ(prefs.path_hash_mode, 2);
  EXPECT_EQ(prefs.multi_acks, 1);
  EXPECT_EQ(prefs.gps_first_fix, -1);
  EXPECT_EQ(prefs.gps_interval, 17U);
  EXPECT_FALSE(prefs.isDirty());
}

/// Preserve coordinate precision, fractional time zones and the GPS interval across reloads.
TEST(CompanionNodePrefs, SettingsPreserveValidCoordinatesAndGpsInterval) {
  NodePrefs prefs;
  ASSERT_TRUE(settings::parseDecimal("-90", -90, 90, prefs.node_lat));
  ASSERT_TRUE(settings::parseDecimal("179.123456", -180, 180, prefs.node_lon));
  for (const char* input : {"", "nan", "inf", "1e999", "91", "5.0x", "0x1"}) {
    EXPECT_FALSE(settings::parseDecimal(input, -90, 90, prefs.node_lat)) << input;
  }
  ASSERT_TRUE(prefs.setTimeZone("-12"));
  ASSERT_TRUE(prefs.setTimeZone("+14"));
  ASSERT_TRUE(prefs.setTimeZone("+5.75"));
  for (const char* input : {"", "nan", "inf", "-12.01", "14.01", "5h", "1.2.3"}) {
    EXPECT_FALSE(prefs.setTimeZone(input)) << input;
  }
  prefs.gps_interval = 473;
  CaptureStream output;
  ASSERT_TRUE(prefs.saveSerial(output));
  ReplayStream input(output.text());
  NodePrefs loaded;
  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_EQ(loaded.node_lat, -90);
  EXPECT_DOUBLE_EQ(loaded.node_lon, 179.123456);
  EXPECT_EQ(loaded.gps_interval, 473U);
  EXPECT_FLOAT_EQ(loaded.tz_offset, 5.75f);
  ReplayStream invalidZone("{comp:{tz_offset:15}}");
  EXPECT_FALSE(loaded.loadSerial(invalidZone));
  ReplayStream invalid("{lat:91,lon:181}");
  EXPECT_FALSE(loaded.loadSerial(invalid));
}

/// Keep the saved gain preference when the hardware rejects a requested change.
TEST(CompanionNodePrefs, RejectedGainDoesNotChangePreference) {
  NodePrefs prefs;
  char reply[64]{};
  prefs.rx_boosted_gain = 0;
  ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand("set radio.rxgain on", 0, reply));
  EXPECT_STREQ(reply, "Error: unsupported");
  EXPECT_EQ(prefs.rx_boosted_gain, 0);
}

/// Validate regional duty limits and preserve the actual rate across settings serialization.
TEST(CompanionNodePrefs, DutyCycleValidationAndPersistence) {
  NodePrefs prefs;
  char reply[80];
  for (const char* command : {"set dutycycle 0.1", "set dutycycle 1", "set dutycycle 5.125", "set dutycycle 100"}) {
    ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand(command, 0, reply));
    ASSERT_EQ(strncmp(reply, "OK", 2), 0) << reply;
    CaptureStream output;
    ASSERT_TRUE(prefs.saveSerial(output));
    ReplayStream input(output.text());
    NodePrefs loaded;
    ASSERT_TRUE(loaded.loadSerial(input));
    EXPECT_NEAR(loaded.airtime_factor, prefs.airtime_factor, 0.000001f);
  }
  for (const char* command : {"set dutycycle 0", "set dutycycle 101", "set dutycycle nan",
                              "set dutycycle 1 junk", "set dutycycle 1e99", "set dutycycle 0x1"}) {
    ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand(command, 0, reply));
    EXPECT_EQ(strncmp(reply, "ERROR", 5), 0) << reply;
    EXPECT_FLOAT_EQ(prefs.airtime_factor, 0.0f);
  }
  ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand("set dutycycle 0.1", 0, reply));
  ASSERT_STREQ(reply, "OK - 0.1%");
  ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand("get dutycycle", 0, reply));
  EXPECT_STREQ(reply, "> 0.1%");
}

TEST(CompanionNodePrefs, ThreeByteDefaultPreservesExplicitWidths) {
  for (uint8_t mode : {0, 1, 2}) {
    NodePrefs saved;
    EXPECT_EQ(2, saved.path_hash_mode);
    saved.getRadioPrefs()->setHashMode(mode);
    CaptureStream output;
    ASSERT_TRUE(saved.saveSerial(output));
    ReplayStream input(output.text());
    NodePrefs loaded;
    ASSERT_TRUE(loaded.loadSerial(input));
    EXPECT_EQ(mode, loaded.path_hash_mode);
  }
}

/// Loading either gain setting must replace the opposite value in memory.
TEST(CompanionNodePrefs, BoostedRxPreferenceSurvivesReload) {
  for (int enabled = 0; enabled < 2; ++enabled) {
    NodePrefs saved;
    saved.getRadioPrefs()->setRxGain(enabled);

    CaptureStream output;
    ASSERT_TRUE(saved.saveSerial(output));

    ReplayStream input(output.text());
    NodePrefs loaded;
    loaded.getRadioPrefs()->setRxGain(!enabled);

    ASSERT_TRUE(loaded.loadSerial(input));
    EXPECT_EQ(enabled, loaded.getRadioPrefs()->getRxGain());
  }
}

TEST(CompanionNodePrefs, SetupRadioCommandsRejectInvalidProfiles) {
  NodePrefs p;
  char reply[80];
  for (const auto* args : {"set radio 800.125,62.5.0,7,5", "set radio 450,125.0,10,7"}) {
    ASSERT_TRUE(p.getRadioPrefs()->handleCommand(args, 0, reply));
    EXPECT_STREQ("OK - reboot to apply", reply);
  }
  for (const auto* args : {"set radio nan,125,7,5", "set radio 450,124,7,5",
                           "set radio 450,125,263,5", "set tx 256"}) {
    ASSERT_TRUE(p.getRadioPrefs()->handleCommand(args, 0, reply));
    EXPECT_EQ(strncmp(reply, "Error", 5), 0);
  }
  EXPECT_FLOAT_EQ(p.freq, 450);
  EXPECT_EQ(p.sf, 10);
}

TEST(CompanionNodePrefs, RadioGpsAndRepeaterSettingsSurviveReload) {
  NodePrefs saved;
  strcpy(saved.node_name, "Companion 1");
  saved.getRadioPrefs()->setFreq(915.25f);
  saved.getRadioPrefs()->setBandwidth(62.5f);
  saved.getGpsPrefs()->setGpsPeriod(600);
  saved.getGpsPrefs()->setGpsEnabled(true);
  saved.setRepeatEn(true);

  CaptureStream output;
  ASSERT_TRUE(saved.saveSerial(output));
  ReplayStream input(output.text());
  NodePrefs loaded;
  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_STREQ("Companion 1", loaded.node_name);
  EXPECT_FLOAT_EQ(915.25f, loaded.getRadioPrefs()->getFreq());
  EXPECT_FLOAT_EQ(62.5f, loaded.getRadioPrefs()->getBandwidth());
  EXPECT_TRUE(loaded.getGpsPrefs()->isGpsEnabled());
  EXPECT_EQ(600U, loaded.getGpsPrefs()->getGpsPeriod());
  EXPECT_TRUE(loaded.isRepeatEn());
}

/// Run preference validation, defaults and reload checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
