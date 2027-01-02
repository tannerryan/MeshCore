#include <gtest/gtest.h>
#include <Arduino.h>
#include <string>
#include <utility>

namespace {
Stream Serial;
}

#include "helpers/observer/ObserverConfig.cpp"

namespace {

constexpr uint8_t NodeKey[PUB_KEY_SIZE] = {0x42};

/// Fixture for observer config cases.
class ObserverConfigTest : public ::testing::Test {
protected:
  observer::Config config;
  observer::BrokerConfig& broker = config.brokers[0];
  observer::BrokerEndpoint target{};

  /// Reset fixture state before each test case.
  void SetUp() override {
    Preferences::reset();
    ASSERT_TRUE(observer::load(config, NodeKey));
    ASSERT_TRUE(observer::configure(config, "mqtt.iata", "TST"));
  }
};

/// At 64 characters a Wi-Fi key must be hexadecimal and survive a settings reload.
TEST_F(ObserverConfigTest, WifiCredentialsAcceptPassphrasesAndCompleteHexKeys) {
  const auto setPassword = [&](const char* value) {
    return observer::configure(config, "mqtt.wifi.password", value);
  };
  EXPECT_TRUE(setPassword(""));
  EXPECT_FALSE(setPassword("1234567"));
  EXPECT_TRUE(setPassword("valid passphrase"));
  EXPECT_TRUE(setPassword(std::string(63, 'p').c_str()));
  EXPECT_FALSE(setPassword(std::string(64, 'p').c_str()));
  EXPECT_FALSE(setPassword(std::string(65, 'a').c_str()));
  EXPECT_FALSE(setPassword("control\ncharacter"));
  const std::string psk = std::string(32, 'a') + std::string(32, 'B');
  ASSERT_TRUE(setPassword(psk.c_str()));
  ASSERT_TRUE(observer::save(config));
  ASSERT_TRUE(observer::load(config, NodeKey));
  EXPECT_STREQ(config.wifiPassword, psk.c_str());
}

/// Keep reporting disabled at provision time, with role-specific per-slot TX preferences.
TEST_F(ObserverConfigTest, PerSlotTxModesAndFactoryDefaults) {
  ASSERT_TRUE(observer::load(config, NodeKey, observer::TxAdvert));
  EXPECT_EQ(broker.tx, observer::TxAdvert);
  EXPECT_FALSE(observer::endpoint(broker, target));
  ASSERT_TRUE(observer::configure(config, "mqtt.iata", "TST"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "analyzer-us"));
  ASSERT_TRUE(observer::configure(config, "mqtt2.tx", "off"));
  ASSERT_TRUE(observer::configure(config, "mqtt3.tx", "on"));
  ASSERT_TRUE(observer::configure(config, "mqtt4.tx", "advert"));
  EXPECT_FALSE(observer::configure(config, "mqtt4.tx", "other"));
  ASSERT_TRUE(observer::save(config));
  observer::Config reloaded;
  ASSERT_TRUE(observer::load(reloaded, NodeKey));
  EXPECT_EQ(reloaded.brokers[0].tx, observer::TxAdvert);
  EXPECT_EQ(reloaded.brokers[1].tx, observer::TxOff);
  EXPECT_EQ(reloaded.brokers[2].tx, observer::TxOn);
  EXPECT_EQ(reloaded.brokers[3].tx, observer::TxAdvert);
}

/// A rejected NVS write must leave the committed broker selection intact.
TEST_F(ObserverConfigTest, FailedSavePreservesBroker) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "analyzer-us"));
  ASSERT_TRUE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "none"));
  Preferences::failPut = true;
  EXPECT_FALSE(observer::save(config));
  ASSERT_TRUE(observer::load(config, NodeKey));
  EXPECT_TRUE(observer::endpoint(broker, target));
}

/// Require local MQTT configuration after an identity change or reset.
TEST_F(ObserverConfigTest, IdentityChangeAndResetDisableReporting) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "analyzer-us"));
  ASSERT_TRUE(observer::configure(config, "mqtt.wifi.ssid", "fixture-network"));
  ASSERT_TRUE(observer::configure(config, "mqtt.wifi.password", "fixture-secret"));
  ASSERT_TRUE(observer::save(config));
  constexpr uint8_t ReplacementKey[PUB_KEY_SIZE] = {0x42, 0x01};
  ASSERT_FALSE(observer::load(config, ReplacementKey));
  EXPECT_FALSE(observer::endpoint(broker, target));
  EXPECT_STREQ(config.wifiSsid, "");
  EXPECT_STREQ(config.wifiPassword, "");
  ASSERT_TRUE(observer::load(config, NodeKey));
  EXPECT_TRUE(observer::endpoint(broker, target));
  EXPECT_STREQ(config.wifiPassword, "fixture-secret");
  Preferences other;
  ASSERT_TRUE(other.begin("unrelated"));
  ASSERT_EQ(other.putBytes("record", "x", 1), 1U);
  ASSERT_TRUE(observer::eraseSavedConfig());
  ASSERT_TRUE(observer::load(config, NodeKey));
  EXPECT_FALSE(observer::endpoint(broker, target));
  EXPECT_STREQ(config.wifiSsid, "");
  EXPECT_STREQ(config.wifiPassword, "");
  EXPECT_EQ(other.getBytesLength("record"), 1U);
}

/// Verify observer config switching presets clears endpoint and credentials for that slot.
TEST_F(ObserverConfigTest, SwitchingPresetsClearsEndpointAndCredentialsForThatSlot) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "custom"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://old.example:8883"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.audience", "old.example"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.username", "fixture-user"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.password", "fixture-password"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.token", "fixture-token"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.iata", "ABC"));
  ASSERT_TRUE(observer::configure(config, "mqtt2.username", "second-slot"));

  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "analyzer-us"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_FALSE(target.passwordAuth);
  EXPECT_STREQ(broker.uri, "");
  EXPECT_STREQ(broker.audience, "");
  EXPECT_STREQ(broker.username, "");
  EXPECT_STREQ(broker.password, "");
  EXPECT_STREQ(broker.token, "");
  EXPECT_STREQ(broker.region, "ABC");
  EXPECT_STREQ(config.brokers[1].username, "second-slot");

  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "none"));
  EXPECT_FALSE(observer::endpoint(broker, target));
}

/// Verify observer config changing custom server clears old authentication settings.
TEST_F(ObserverConfigTest, ChangingCustomServerClearsOldAuthenticationSettings) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "custom"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://old.example:8883"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.username", "fixture-user"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.password", "fixture-password"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.token", "test-topic"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.topic", "station/{token}/{type}"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_TRUE(target.passwordAuth);

  for (const char* invalid : {"mqtts://:8883", "ws://:80/mqtt", "wss://[]/mqtt", "ws://[::1/mqtt"}) {
    EXPECT_FALSE(observer::configure(config, "mqtt1.server", invalid));
    EXPECT_STREQ(broker.uri, "mqtts://old.example:8883");
    EXPECT_STREQ(broker.password, "fixture-password");
  }
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://old.example:8883"));
  EXPECT_STREQ(broker.username, "fixture-user");
  EXPECT_STREQ(broker.password, "fixture-password");
  EXPECT_STREQ(broker.token, "test-topic");
  ASSERT_TRUE(observer::configure(config, "mqtt1.audience", "old.example"));
  EXPECT_STREQ(broker.username, "");
  EXPECT_STREQ(broker.password, "");
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_FALSE(target.passwordAuth);

  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "wss://new.example/mqtt"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_STREQ(target.uri, "wss://new.example/mqtt");
  EXPECT_STREQ(target.audience, "");
  EXPECT_STREQ(broker.token, "");
  EXPECT_FALSE(target.passwordAuth);
  EXPECT_STREQ(broker.username, "");
  EXPECT_STREQ(broker.password, "");
}

/// An invalid broker region requires a valid shared code for standard presets.
TEST_F(ObserverConfigTest, StandardRegionFallsBackOnlyToAValidSharedCode) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "analyzer-us"));
  for (const char* invalid : {"XXX", "ABCD", "X-Y", "AB"}) {
    ASSERT_TRUE(observer::configure(config, "mqtt1.iata", invalid));
    EXPECT_STREQ(observer::effectiveRegion(config, 0), "TST");
    EXPECT_TRUE(observer::save(config));
    auto next = config;
    ASSERT_TRUE(observer::configure(next, "mqtt.iata", invalid));
    EXPECT_FALSE(observer::save(next));
    ASSERT_TRUE(observer::configure(next, "mqtt.iata", "a7z"));
    EXPECT_TRUE(observer::invalidatesCaptures(config, next, 0));
    EXPECT_STREQ(observer::effectiveRegion(next, 0), "A7Z");
    ASSERT_TRUE(observer::configure(next, "mqtt1.iata", "TST"));
    EXPECT_FALSE(observer::invalidatesCaptures(config, next, 0));
  }
}

/// Verify observer config only changes to capture policy or destination discard queued traffic.
TEST_F(ObserverConfigTest, OnlyChangesToCapturePolicyOrDestinationDiscardQueuedTraffic) {
  for (const char* key : {"mqtt1.preset", "mqtt2.preset"}) {
    ASSERT_TRUE(observer::configure(config, key, "custom"));
  }
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://first.example"));
  ASSERT_TRUE(observer::configure(config, "mqtt2.server", "mqtts://second.example"));
  ASSERT_TRUE(observer::configure(config, "mqtt2.iata", "ALT"));
  observer::Config next = config;
  ASSERT_TRUE(observer::configure(next, "mqtt.interval", "10"));
  ASSERT_TRUE(observer::configure(next, "mqtt1.neighbors", "off"));
  EXPECT_FALSE(observer::invalidatesCaptures(config, next, 0));
  ASSERT_TRUE(observer::configure(next, "mqtt.iata", "NEW"));
  EXPECT_TRUE(observer::invalidatesCaptures(config, next, 0));
  EXPECT_FALSE(observer::invalidatesCaptures(config, next, 1));
  for (const auto& change : {std::pair{"mqtt2.rx", "off"}, std::pair{"mqtt2.packets", "off"},
                             std::pair{"mqtt2.raw", "on"}, std::pair{"mqtt2.tx", "on"}}) {
    SCOPED_TRACE(change.first);
    next = config;
    ASSERT_TRUE(observer::configure(next, change.first, change.second));
    EXPECT_FALSE(observer::invalidatesCaptures(config, next, 0));
    EXPECT_TRUE(observer::invalidatesCaptures(config, next, 1));
  }
  next = config;
  ASSERT_TRUE(observer::configure(next, "mqtt1.preset", "none"));
  EXPECT_TRUE(observer::invalidatesCaptures(config, next, 0));
  EXPECT_FALSE(observer::invalidatesCaptures(config, next, 1));
}

/// Verify observer config fallback password stays with its network.
TEST_F(ObserverConfigTest, FallbackPasswordStaysWithItsNetwork) {
  ASSERT_TRUE(observer::configure(config, "mqtt.wifi.ssid", "first"));
  ASSERT_TRUE(observer::configure(config, "mqtt.wifi.password", "fixture-only"));
  ASSERT_TRUE(observer::configure(config, "mqtt.wifi.ssid", "first"));
  EXPECT_STREQ(config.wifiPassword, "fixture-only");
  ASSERT_TRUE(observer::configure(config, "mqtt.wifi.ssid", "second"));
  EXPECT_STREQ(config.wifiPassword, "");
}

/// Verify observer config renewal follows applied token expiry across clock boundaries.
TEST_F(ObserverConfigTest, RenewalFollowsAppliedTokenExpiryAcrossClockBoundaries) {
  const uint64_t issued = UINT32_MAX - 300;
  EXPECT_EQ(observer::tokenLifetime(86400, 0), 86400U);
  EXPECT_EQ(observer::tokenLifetime(86400, 5), 84900U);
  EXPECT_EQ(observer::renewalTime("custom", issued, 84900), issued + 84600);
  EXPECT_EQ(observer::tokenLifetime(3300, 5), 2475U);
  EXPECT_EQ(observer::renewalTime("waev", issued, 2475), 0U);
  EXPECT_EQ(observer::renewalTime("custom", issued, 2475), issued + 2228);
}

/// Verify observer config password preset requires complete credentials before saving.
TEST_F(ObserverConfigTest, PasswordPresetRequiresCompleteCredentialsBeforeSaving) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "inwmesh"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_TRUE(target.passwordAuth);
  EXPECT_FALSE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.username", "fixture-user"));
  EXPECT_FALSE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.password", "fixture-password"));
  EXPECT_TRUE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.username", ""));
  EXPECT_FALSE(observer::save(config));
}

/// Custom brokers allow a username alone but require one when a password is set.
TEST_F(ObserverConfigTest, CustomUsernameCanOmitPassword) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "custom"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://local.example:8883"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.username", "fixture-user"));
  ASSERT_TRUE(observer::save(config));
  ASSERT_TRUE(observer::load(config, NodeKey));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_TRUE(target.passwordAuth);
  EXPECT_STREQ(broker.username, "fixture-user");
  EXPECT_STREQ(broker.password, "");
  ASSERT_TRUE(observer::configure(config, "mqtt1.password", "fixture-password"));
  EXPECT_TRUE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.username", ""));
  EXPECT_FALSE(observer::save(config));
}

/// Turning status reports off and back on keeps the interval and pending packets.
TEST_F(ObserverConfigTest, StatusSwitchPreservesIntervalAndQueuedCaptures) {
  EXPECT_EQ(config.statusDisabled, 0);
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "analyzer-us"));
  ASSERT_TRUE(observer::configure(config, "mqtt2.preset", "analyzer-eu"));
  ASSERT_TRUE(observer::configure(config, "mqtt.interval", "17"));
  const auto original = config;
  ASSERT_TRUE(observer::configure(config, "mqtt.status", "off"));
  EXPECT_FALSE(observer::configure(config, "mqtt.status", "auto"));
  ASSERT_TRUE(observer::save(config));
  ASSERT_TRUE(observer::load(config, NodeKey));
  EXPECT_EQ(config.statusDisabled, 1);
  for (size_t slot : {0, 1}) {
    EXPECT_FALSE(observer::invalidatesCaptures(original, config, slot));
    EXPECT_TRUE(observer::disablesReports(original, config, slot));
    EXPECT_FALSE(observer::disablesReports(config, config, slot));
    EXPECT_FALSE(observer::disablesReports(config, original, slot));
  }
  ASSERT_TRUE(observer::configure(config, "mqtt.status", "on"));
  EXPECT_EQ(config.statusDisabled, 0);
  EXPECT_EQ(config.options.statusMinutes, 17);
  config.statusDisabled = 2;
  EXPECT_FALSE(observer::save(config));
}

/// Verify observer config uses only the explicitly selected transport.
TEST_F(ObserverConfigTest, UsesOnlyTheExplicitlySelectedTransport) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "custom"));
  EXPECT_FALSE(observer::endpoint(broker, target));

  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://local.example:8883"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_STREQ(target.uri, "mqtts://local.example:8883");
  EXPECT_FALSE(target.plaintext);
  EXPECT_FALSE(observer::configure(config, "mqtt1.server", "https://local.example/mqtt"));
  EXPECT_FALSE(observer::configure(config, "mqtt1.server", "mqtts://"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "wss://[::1]:443/mqtt?client=test"));

  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtt://local.example:1883"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_TRUE(target.plaintext);
  EXPECT_FALSE(target.passwordAuth);
  ASSERT_TRUE(observer::configure(config, "mqtt1.audience", "local.example"));
  EXPECT_FALSE(observer::save(config));

  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "wss://local.example/mqtt"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_FALSE(target.plaintext);
  EXPECT_STREQ(broker.audience, "");
}

/// Verify observer config plaintext presets require their configured authentication.
TEST_F(ObserverConfigTest, PlaintextPresetsRequireTheirConfiguredAuthentication) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "eastidahomesh"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_TRUE(target.plaintext);
  EXPECT_TRUE(target.retain);
  EXPECT_FALSE(target.passwordAuth);
  EXPECT_TRUE(observer::save(config));

  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "mesh-chaun14"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_TRUE(target.publicKeyUsername);
  EXPECT_EQ(target.keepAlive, 60);
  EXPECT_FALSE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.password", "fixture-password"));
  EXPECT_TRUE(observer::save(config));

  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "ctmesh"));
  ASSERT_TRUE(observer::endpoint(broker, target));
  EXPECT_FALSE(target.publicKeyUsername);
  EXPECT_FALSE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.username", "fixture-user"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.password", "fixture-password"));
  EXPECT_TRUE(observer::save(config));
}

/// Verify observer config persists new settings without changing other slots.
TEST_F(ObserverConfigTest, PersistsNewSettingsWithoutChangingOtherSlots) {
  ASSERT_TRUE(observer::configure(config, "mqtt.origin", "North hill"));
  ASSERT_TRUE(observer::configure(config, "mqtt.interval", "1"));
  ASSERT_TRUE(observer::configure(config, "mqtt.neighbors.interval", "336"));
  ASSERT_TRUE(observer::configure(config, "mqtt.neighbors", "on"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.preset", "custom"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.server", "mqtts://local.example:8883"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.iata", "ny-us"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.topic", "test/{iata}/{device}/{type}"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.neighbors", "off"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.rx", "off"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.packets", "off"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.raw", "on"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.tx", "on"));
  ASSERT_TRUE(observer::configure(config, "mqtt6.filter", "ack,4,raw_custom"));
  ASSERT_TRUE(observer::save(config));

  observer::Config saved;
  ASSERT_TRUE(observer::load(saved, NodeKey));
  EXPECT_STREQ(saved.options.origin, "North hill");
  EXPECT_EQ(saved.options.statusMinutes, 1);
  EXPECT_EQ(saved.options.neighborHours, 336);
  EXPECT_EQ(saved.options.neighbors, observer::NeighborsOn);
  EXPECT_STREQ(saved.brokers[5].region, "NY-US");
  EXPECT_STREQ(saved.options.slots[5].topic, "test/{iata}/{device}/{type}");
  EXPECT_EQ(saved.options.slots[5].neighbors, observer::NeighborsOff);
  EXPECT_EQ(saved.options.slots[5].rxDisabled, 1);
  EXPECT_EQ(saved.options.slots[5].packetsDisabled, 1);
  EXPECT_EQ(saved.brokers[5].raw, 1);
  EXPECT_EQ(saved.brokers[5].tx, 1);
  EXPECT_EQ(saved.brokers[5].filter, (1U << 3) | (1U << 4) | (1U << 15));
  EXPECT_EQ(saved.brokers[0].filter, 0xffff);
  EXPECT_EQ(saved.options.slots[0].neighbors, observer::NeighborsAuto);
  EXPECT_EQ(saved.options.slots[0].rxDisabled, 0);
  EXPECT_EQ(saved.options.slots[0].packetsDisabled, 0);
}

/// Verify observer config requires the complete initial configuration.
TEST_F(ObserverConfigTest, RequiresTheCompleteInitialConfiguration) {
  EXPECT_EQ(config.version, 1);
  Preferences prefs;
  ASSERT_TRUE(prefs.begin("mqtt-observer"));
  const size_t truncatedSize = sizeof(config) - 1;
  ASSERT_EQ(prefs.putBytes("config", &config, truncatedSize), truncatedSize);
  EXPECT_FALSE(observer::load(config, NodeKey));
  EXPECT_EQ(config.version, 1);
  EXPECT_STREQ(config.region, "");
  EXPECT_STREQ(config.ntp, "time.cloudflare.com");
  ASSERT_TRUE(observer::save(config));
  EXPECT_EQ(prefs.getBytesLength("config"), sizeof(config));
}

/// Verify observer config corrupt options use defaults and rejected save retains previous settings.
TEST_F(ObserverConfigTest, CorruptOptionsUseDefaultsAndRejectedSaveRetainsPreviousSettings) {
  ASSERT_TRUE(observer::configure(config, "mqtt.origin", "Original title"));
  ASSERT_TRUE(observer::save(config));
  config.options.slots[4].neighbors = 255;
  EXPECT_FALSE(observer::save(config));

  observer::Config saved;
  ASSERT_TRUE(observer::load(saved, NodeKey));
  EXPECT_STREQ(saved.options.origin, "Original title");
  EXPECT_EQ(saved.options.slots[4].neighbors, observer::NeighborsAuto);

  Preferences prefs;
  ASSERT_TRUE(prefs.begin("mqtt-observer"));
  ASSERT_EQ(prefs.putBytes("config", &config, sizeof(config)), sizeof(config));
  EXPECT_FALSE(observer::load(saved, NodeKey));
  EXPECT_STREQ(saved.options.origin, "");
  EXPECT_STREQ(saved.ntp, "time.cloudflare.com");
  EXPECT_EQ(saved.brokers[0].filter, 0xffff);
  EXPECT_EQ(saved.options.slots[4].neighbors, observer::NeighborsAuto);
}

/// Keep an NTP override after saving and loading the current configuration.
TEST_F(ObserverConfigTest, PreservesSavedNtpOverride) {
  EXPECT_STREQ(config.ntp, "time.cloudflare.com");
  for (const auto& slot : config.brokers) {
    EXPECT_FALSE(observer::endpoint(slot, target));
  }
  ASSERT_TRUE(observer::configure(config, "mqtt.ntp", "ntp.example.test"));
  ASSERT_TRUE(observer::save(config));

  observer::Config saved;
  ASSERT_TRUE(observer::load(saved, NodeKey));
  EXPECT_STREQ(saved.ntp, "ntp.example.test");
}

/// Verify observer config neighbor mode defaults and overrides.
TEST_F(ObserverConfigTest, NeighborModeDefaultsAndOverrides) {
  using observer::NeighborsAuto;
  using observer::NeighborsOff;
  using observer::NeighborsOn;
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "meshmapper"));
  EXPECT_TRUE(observer::wantsNeighbors(broker, NeighborsAuto, NeighborsAuto));
  EXPECT_FALSE(observer::wantsNeighbors(broker, NeighborsAuto, NeighborsOff));
  EXPECT_FALSE(observer::wantsNeighbors(broker, NeighborsOff, NeighborsOn));

  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "custom"));
  EXPECT_FALSE(observer::wantsNeighbors(broker, NeighborsAuto, NeighborsAuto));
  EXPECT_TRUE(observer::wantsNeighbors(broker, NeighborsAuto, NeighborsOn));
  EXPECT_TRUE(observer::wantsNeighbors(broker, NeighborsOn, NeighborsAuto));
  EXPECT_FALSE(observer::wantsNeighbors(broker, NeighborsOn, NeighborsOff));
}

/// Verify observer config interval and filter bounds preserve previous settings.
TEST_F(ObserverConfigTest, IntervalAndFilterBoundsPreservePreviousSettings) {
  ASSERT_TRUE(observer::configure(config, "mqtt.interval", "60"));
  ASSERT_TRUE(observer::configure(config, "mqtt.neighbors.interval", "12"));
  EXPECT_FALSE(observer::configure(config, "mqtt.interval", "0"));
  EXPECT_FALSE(observer::configure(config, "mqtt.interval", "61"));
  EXPECT_FALSE(observer::configure(config, "mqtt.interval", "5x"));
  EXPECT_FALSE(observer::configure(config, "mqtt.neighbors.interval", "11"));
  EXPECT_FALSE(observer::configure(config, "mqtt.neighbors.interval", "337"));
  EXPECT_EQ(config.options.statusMinutes, 60);
  EXPECT_EQ(config.options.neighborHours, 12);

  ASSERT_TRUE(observer::configure(config, "mqtt1.filter", "0,ack,15"));
  EXPECT_FALSE(observer::configure(config, "mqtt1.filter", "ack,"));
  EXPECT_FALSE(observer::configure(config, "mqtt1.filter", "16"));
  EXPECT_EQ(broker.filter, (1U << 0) | (1U << 3) | (1U << 15));
}

/// A missing region may leave an empty topic level if the full topic still has content.
TEST_F(ObserverConfigTest, CustomRegionFallsBackAndMayExpandToAnEmptyLevel) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "custom"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://local.example:8883"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.topic", "feed/{iata}/{type}"));
  ASSERT_TRUE(observer::configure(config, "mqtt.iata", "SEA"));
  for (const char* region : {"", "XXX", "A-B", "ABCD"}) {
    ASSERT_TRUE(observer::configure(config, "mqtt1.iata", region));
    EXPECT_STREQ(observer::effectiveRegion(config, 0), "SEA");
  }
  ASSERT_TRUE(observer::configure(config, "mqtt1.iata", "y7z"));
  EXPECT_STREQ(observer::effectiveRegion(config, 0), "Y7Z");
  ASSERT_TRUE(observer::configure(config, "mqtt1.iata", ""));
  ASSERT_TRUE(observer::configure(config, "mqtt.iata", ""));
  ASSERT_TRUE(observer::save(config));
  char topic[observer::TopicSize];
  ASSERT_TRUE(observer::expandTopic(config.options.slots[0].topic, observer::effectiveRegion(config, 0),
                                   "A1", "", "packets", topic));
  EXPECT_STREQ(topic, "feed//packets");
  ASSERT_TRUE(observer::configure(config, "mqtt1.topic", "{iata}"));
  EXPECT_FALSE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.topic", ""));
  EXPECT_FALSE(observer::save(config));
}

/// Verify observer config custom topic uses typed messages and rejects invalid patterns.
TEST_F(ObserverConfigTest, CustomTopicUsesTypedMessagesAndRejectsInvalidPatterns) {
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "custom"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.server", "mqtts://local.example:8883"));
  const char* pattern = "station/{iata}/{device}/{token}/{type}";
  ASSERT_TRUE(observer::configure(config, "mqtt1.topic", pattern));
  EXPECT_TRUE(observer::save(config));

  char topic[observer::TopicSize];
  ASSERT_TRUE(observer::expandTopic(pattern, "TST", "A1", "route-1", "packets", topic));
  EXPECT_STREQ(topic, "station/TST/A1/route-1/packets");
  ASSERT_TRUE(observer::expandTopic(pattern, "TST", "A1", "route-1", "status", topic));
  EXPECT_STREQ(topic, "station/TST/A1/route-1/status");
  ASSERT_TRUE(observer::expandTopic(pattern, "TST", "A1", "route-1", "neighbors", topic));
  EXPECT_STREQ(topic, "station/TST/A1/route-1/neighbors");
  ASSERT_TRUE(observer::expandTopic("station/{unknown}/{type}}/{bad", "", "", "", "raw", topic));
  EXPECT_STREQ(topic, "station/{unknown}/raw}/{bad");
  for (const char* invalid : {"station/+", "station/#", "station/\xc0\x80"}) {
    EXPECT_FALSE(observer::expandTopic(invalid, "TST", "A1", "route-1", "status", topic));
    EXPECT_STREQ(topic, "");
  }

  const std::string maximum(observer::TopicSize - 1, 'x');
  ASSERT_TRUE(observer::expandTopic("{device}", "TST", maximum.c_str(), "", "status", topic));
  EXPECT_STREQ(topic, maximum.c_str());
  EXPECT_FALSE(observer::expandTopic("x{device}", "TST", maximum.c_str(), "", "status", topic));
  EXPECT_STREQ(topic, "");
  EXPECT_FALSE(observer::expandTopic("{token}", "TST", "A1", "", "status", topic));

  ASSERT_TRUE(observer::configure(config, "mqtt1.topic", "station/{unknown}/{token}"));
  ASSERT_TRUE(observer::configure(config, "mqtt1.token", "a.b:c=@!$%/x"));
  EXPECT_TRUE(observer::save(config));
  ASSERT_TRUE(observer::expandTopic(config.options.slots[0].topic, "", "", broker.token, "status", topic));
  EXPECT_STREQ(topic, "station/{unknown}/a.b:c=@!$%/x");
  EXPECT_FALSE(observer::configure(config, "mqtt1.token", "a+b"));
  EXPECT_FALSE(observer::expandTopic("{token}", "", "", "a/#", "status", topic));
  EXPECT_STREQ(topic, "");
  strcpy(config.options.slots[0].topic, "station/#");
  EXPECT_FALSE(observer::save(config));
  ASSERT_TRUE(observer::configure(config, "mqtt1.preset", "meshmapper"));
  EXPECT_STREQ(config.options.slots[0].topic, "");
  EXPECT_FALSE(observer::configure(config, "mqtt1.topic", pattern));
}

} // namespace

/// Run broker settings and capture invalidation checks.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
