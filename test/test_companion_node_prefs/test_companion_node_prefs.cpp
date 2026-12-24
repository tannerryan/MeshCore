#include <gtest/gtest.h>

#include <cstdio>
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

  /// Append a numeric value to captured output.
  template<class T>
  size_t emit(T value) {
    const std::string number = std::to_string(value);
    _text.append(number);
    return number.size();
  }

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

  /// Format a value into the simulated output stream.
  size_t print(unsigned char value, int = DEC) override { return emit(value); }
  /// Format a value into the simulated output stream.
  size_t print(int value, int = DEC) override { return emit(value); }
  /// Format a value into the simulated output stream.
  size_t print(unsigned int value, int = DEC) override { return emit(value); }
  /// Format a value into the simulated output stream.
  size_t print(long value, int = DEC) override { return emit(value); }
  /// Format a value into the simulated output stream.
  size_t print(unsigned long value, int = DEC) override { return emit(value); }
  /// Format a value into the simulated output stream.
  size_t print(long long value, int = DEC) override { return emit(value); }
  /// Format a value into the simulated output stream.
  size_t print(unsigned long long value, int = DEC) override { return emit(value); }
  /// Format a value into the simulated output stream.
  size_t print(double value, int precision = 2) override {
    char number[64];
    int length = snprintf(number, sizeof(number), "%.*f", precision, value);
    if (length < 0 || static_cast<size_t>(length) >= sizeof(number)) return 0;
    _text.append(number, length);
    return length;
  }

  /// Return captured text from the fixture stream.
  const std::string& text() const { return _text; }
};

} // namespace

/// Keep the saved gain preference when the hardware rejects a requested change.
TEST(CompanionNodePrefs, RejectedGainDoesNotChangePreference) {
  NodePrefs prefs;
  char reply[64]{};
  prefs.rx_boosted_gain = 0;
  ASSERT_TRUE(prefs.getRadioPrefs()->handleCommand("set radio.rxgain on", 0, reply));
  EXPECT_STREQ(reply, "Error: unsupported");
  EXPECT_EQ(prefs.rx_boosted_gain, 0);
}

/// Verify companion node prefs two byte default preserves explicit widths.
TEST(CompanionNodePrefs, TwoByteDefaultPreservesExplicitWidths) {
  for (uint8_t mode : {0, 1, 2}) {
    NodePrefs saved;
    EXPECT_EQ(1, saved.path_hash_mode);
    saved.getRadioPrefs()->setHashMode(mode);
    CaptureStream output;
    ASSERT_TRUE(saved.saveSerial(output));
    ReplayStream input(output.text());
    NodePrefs loaded;
    ASSERT_TRUE(loaded.loadSerial(input));
    EXPECT_EQ(mode, loaded.path_hash_mode);
  }
}

/// Verify companion node prefs RX gain settings round trip independently.
TEST(CompanionNodePrefs, RxGainSettingsRoundTripIndependently) {
  for (int enabled = 0; enabled < 2; ++enabled) {
    NodePrefs saved;
    saved.getRadioPrefs()->setRxGain(enabled);
    saved.getRadioPrefs()->setFEMRxGain(!enabled);
    saved.getRadioPrefs()->setFEMTxGain(enabled);

    CaptureStream output;
    ASSERT_TRUE(saved.saveSerial(output));

    ReplayStream input(output.text());
    NodePrefs loaded;
    loaded.getRadioPrefs()->setRxGain(!enabled);
    loaded.getRadioPrefs()->setFEMRxGain(enabled);
    loaded.getRadioPrefs()->setFEMTxGain(!enabled);

    ASSERT_TRUE(loaded.loadSerial(input));
    EXPECT_EQ(enabled, loaded.getRadioPrefs()->getRxGain());
    EXPECT_EQ(!enabled, loaded.getRadioPrefs()->getFEMRxGain());
    EXPECT_EQ(enabled, loaded.getRadioPrefs()->getFEMTxGain());
  }
}

/// Verify companion node prefs setup radio commands reject invalid profiles.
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

/// Verify companion node prefs radio GPS and repeater settings survive reload.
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
