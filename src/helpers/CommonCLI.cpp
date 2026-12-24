#include <Arduino.h>
#include "CommonCLI.h"
#include "TxtDataHelpers.h"
#include "AdvertDataHelpers.h"
#include <RTClib.h>
#include <helpers/LoRaStorage.h>
#include <helpers/radiolib/RadioLibWrappers.h>

#ifndef BRIDGE_MAX_BAUD
#define BRIDGE_MAX_BAUD 115200
#endif

/// Parse an unsigned decimal prefix for CLI numeric settings.
static uint32_t _atoi(const char* sp) {
  uint32_t n = 0;
  while (*sp && *sp >= '0' && *sp <= '9') {
    n *= 10;
    n += (*sp++ - '0');
  }
  return n;
}

/// Reject characters reserved by the CLI and region parser.
static bool isValidName(const char *n) {
  while (*n) {
    if (*n == '[' || *n == ']' || *n == '\\' || *n == ':' || *n == ',' || *n == '?' || *n == '*') return false;
    n++;
  }
  return true;
}

bool CommonCLI::loadPrefs(FILESYSTEM* fs, RadioLibWrapper& radio) {
  driver = &radio;
  storage = fs;
  lora::State state;
  const bool loaded = lora::loadConfig(fs, _callbacks->getRole(), *_prefs, state);
  if (state == lora::State::Fault) file_snapshot::storageError();
  if (loaded && state == lora::State::Unknown) {
    _prefs->advert_interval = _prefs->flood_advert_interval = 0;
  }
  return state == lora::State::On;
}

bool CommonCLI::savePrefs(FILESYSTEM* fs) {
  driver->checkProfile(LoRaProfile::from(*_prefs));
  return lora::saveConfig(fs, _callbacks->getRole(), *_prefs, driver->txGranted());
}

#define MIN_LOCAL_ADVERT_INTERVAL   60

bool CommonCLI::savePrefs() {
  if (!_callbacks->savePrefs()) return false;
  _prefs->clearDirty();
  return true;
}

bool CommonCLI::savePrefs(char* reply, const char* success) {
  if (savePrefs()) {
    if (success) strcpy(reply, success);
    return true;
  }
  strcpy(reply, "Error: save failed, check after reboot");
  return false;
}

void CommonCLI::savePassword(char (&field)[sizeof(NodePrefs::password)], const char* value, char* reply) {
  char previous[sizeof(field)];
  memcpy(previous, field, sizeof(field));
  const auto interval = _prefs->advert_interval;
  StrHelper::strzcpy(field, value, sizeof(field));
  if (savePrefs()) {
    strcpy(reply, "OK");
  } else {
    memcpy(field, previous, sizeof(field));
    _prefs->advert_interval = interval;
    strcpy(reply, "Error, could not save password");
  }
}

uint8_t CommonCLI::buildAdvertData(uint8_t node_type, uint8_t* app_data) {
  if (_prefs->advert_loc_policy == ADVERT_LOC_SHARE) {
    AdvertDataBuilder builder(node_type, _prefs->node_name, _sensors->node_lat, _sensors->node_lon);
    return builder.encodeTo(app_data);
  } else if (_prefs->advert_loc_policy == ADVERT_LOC_PREFS) {
    AdvertDataBuilder builder(node_type, _prefs->node_name, _prefs->node_lat, _prefs->node_lon);
    return builder.encodeTo(app_data);
  }
  AdvertDataBuilder builder(node_type, _prefs->node_name);
  return builder.encodeTo(app_data);
}

/// Recognize both the getter and setter for a setting key.
static bool settingCommand(const char* command, const char* key) {
  const size_t len = strlen(key);
  return (!strncmp(command, "get ", 4) && !strcmp(command + 4, key)) ||
      (!strncmp(command, "set ", 4) && !strncmp(command + 4, key, len) &&
       (command[4 + len] == ' ' || command[4 + len] == '\0'));
}

void CommonCLI::handleCommand(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole) {
    if (temporary && !strcmp(command, "lora tx confirm")) {
      strcpy(reply, "Error: temporary radio settings");
      return;
    }
    if (lora::command(*driver, storage, "/prefs.json", _callbacks->getRole(),
          LoRaProfile::from(*_prefs), command, reply, usbConsole,
          [&](bool enable) { return lora::saveConfig(storage, _callbacks->getRole(), *_prefs, enable); })) return;
    if (!driver->txAllowed() && strncmp(command, "advert", 6) == 0) {
      strcpy(reply, "Error: LoRa TX off");
      return;
    }
#ifdef OBSERVER_ONLY
    if (!strncmp(command, "set ", 4)) {
      static constexpr const char* unused[] = {
          "dutycycle", "cad", "rxdelay", "txdelay", "direct.txdelay", "multi.acks",
          "path.hash.mode", "flood.max", "flood.max.unscoped", "flood.max.advert",
      };
      for (const char* field : unused) {
        if (settingCommand(command, field)) {
          strcpy(reply, "Error: unsupported in receive-only observer mode");
          return;
        }
      }
    }
#endif
    const char* role = _callbacks->getRole();
    const bool sensor = !strcmp(role, "sensor");
    const bool repeater = !strcmp(role, "repeater");
    const bool room = !strcmp(role, "room_server");
    if ((!repeater && settingCommand(command, "loop.detect")) ||
        (!room && settingCommand(command, "allow.read.only")) ||
        (room && settingCommand(command, "ro.password")) ||
        (sensor && (settingCommand(command, "multi.acks") || settingCommand(command, "flood.max.advert") ||
                    settingCommand(command, "flood.max.unscoped"))) ||
        ((sensor || room) && !strncmp(command, "powersaving", 11))) {
      strcpy(reply, "Error: unsupported");
      return;
    }
    if (_prefs->getRadioPrefs()->handleCommand(command, sender_timestamp, reply)) {   // is a radio CLI command?
      if (_prefs->getRadioPrefs()->isDirty()) savePrefs(reply);
      return;
    }
    // hook for variant-specific CLI processing
    if (_board->handleCommand(command, sender_timestamp, reply)) {
      if (_prefs->isDirty()) savePrefs(reply);
      return;
    }

    if (memcmp(command, "poweroff", 8) == 0 || memcmp(command, "shutdown", 8) == 0) {
      _board->powerOff();  // doesn't return
    } else if (memcmp(command, "reboot", 6) == 0) {
      _board->reboot();  // doesn't return
    } else if (memcmp(command, "clkreboot", 9) == 0) {
      // Reset clock
      getRTCClock()->setCurrentTime(1715770351);  // 15 May 2024, 8:50pm
      _board->reboot();  // doesn't return
     } else if (memcmp(command, "advert.zerohop", 14) == 0 && (command[14] == 0 || command[14] == ' ')) {
      // send zerohop advert
      _callbacks->sendSelfAdvertisement(1500, false);  // longer delay, give CLI response time to be sent first
      strcpy(reply, "OK - zerohop advert sent");
    } else if (memcmp(command, "advert", 6) == 0) {
      // send flood advert
      _callbacks->sendSelfAdvertisement(1500, true);  // longer delay, give CLI response time to be sent first
      strcpy(reply, "OK - Advert sent");
    } else if (memcmp(command, "clock sync", 10) == 0) {
      uint32_t curr = getRTCClock()->getCurrentTime();
      if (sender_timestamp > curr && sender_timestamp != UINT32_MAX) {
        getRTCClock()->setCurrentTime(sender_timestamp + 1);
        CommonGpsPrefs::onClockSetManually(*_sensors);
        uint32_t now = getRTCClock()->getCurrentTime();
        DateTime dt = DateTime(now);
        sprintf(reply, "OK - clock set: %02d:%02d - %d/%d/%d UTC", dt.hour(), dt.minute(), dt.day(), dt.month(), dt.year());
      } else {
        strcpy(reply, "ERR: clock cannot go backwards");
      }
#ifdef NRF52_PLATFORM
    } else if (strcmp(command, "start ota") == 0) {
      if (!usbConsole) {
        strcpy(reply, "Start DFU from the USB console");
      } else if (!_board->startOTAUpdate(_prefs->node_name, reply)) {
        strcpy(reply, "Could not start DFU");
      }
#endif
    } else if (memcmp(command, "clock", 5) == 0) {
      uint32_t now = getRTCClock()->getCurrentTime();
      DateTime dt = DateTime(now);
      sprintf(reply, "%02d:%02d - %d/%d/%d UTC", dt.hour(), dt.minute(), dt.day(), dt.month(), dt.year());
    } else if (memcmp(command, "time ", 5) == 0) {  // set time (to epoch seconds)
      const char* value = command + 5;
      while (isspace(static_cast<unsigned char>(*value))) ++value;
      char* end;
      errno = 0;
      const unsigned long parsed = strtoul(value, &end, 10);
      while (isspace(static_cast<unsigned char>(*end))) ++end;
      if (!*value || *value == '-' || end == value || *end || errno == ERANGE || parsed > UINT32_MAX) {
        strcpy(reply, "ERR: invalid time");
        return;
      }
      const uint32_t secs = static_cast<uint32_t>(parsed);
      uint32_t curr = getRTCClock()->getCurrentTime();
      if (secs > curr) {
        getRTCClock()->setCurrentTime(secs);
        CommonGpsPrefs::onClockSetManually(*_sensors);
        uint32_t now = getRTCClock()->getCurrentTime();
        DateTime dt = DateTime(now);
        sprintf(reply, "OK - clock set: %02d:%02d - %d/%d/%d UTC", dt.hour(), dt.minute(), dt.day(), dt.month(), dt.year());
      } else {
        strcpy(reply, "(ERR: clock cannot go backwards)");
      }
    } else if (memcmp(command, "neighbors", 9) == 0) {
      _callbacks->formatNeighborsReply(reply);
    } else if (memcmp(command, "neighbor.remove ", 16) == 0) {
      const char* hex = &command[16];
      uint8_t pubkey[PUB_KEY_SIZE];
      int hex_len = min((int)strlen(hex), PUB_KEY_SIZE*2);
      int pubkey_len = hex_len / 2;
      if (mesh::Utils::fromHex(pubkey, pubkey_len, hex)) {
        _callbacks->removeNeighbor(pubkey, pubkey_len);
        strcpy(reply, "OK");
      } else {
        strcpy(reply, "ERR: bad pubkey");
      }
    } else if (memcmp(command, "tempradio ", 10) == 0) {
      if (strlen(command + 10) >= sizeof(tmp)) {
        strcpy(reply, "Error, invalid params");
        return;
      }
      strcpy(tmp, &command[10]);
      char* minutes = strrchr(tmp, ',');
      if (minutes) *minutes++ = 0;
      LoRaProfile requested{};
      long temp_timeout_mins;
      if (minutes && requested.parse(tmp) && settings::parseUnsigned(minutes, 35791, temp_timeout_mins) &&
          temp_timeout_mins > 0) {
        requested.power = _prefs->tx_power_dbm;
        if (!(requested == LoRaProfile::from(*_prefs))) {
          driver->disableTx();
          if (!savePrefs()) {
            strcpy(reply, "Error: TX off locally, save failed. Check after reboot");
            return;
          }
        }
        temporary = true;
        _callbacks->applyTempRadioParams(requested.freq, requested.bw, requested.sf, requested.cr, temp_timeout_mins);
        sprintf(reply, "OK - temp params for %d mins", static_cast<int>(temp_timeout_mins));
      } else {
        strcpy(reply, "Error, invalid params");
      }
    } else if (memcmp(command, "password ", 9) == 0) {
      // change admin password
      char pw[sizeof(_prefs->password)];
      StrHelper::strncpy(pw, &command[9], sizeof(pw));
      if (strlen(&command[9]) >= sizeof(pw)) {
        strcpy(reply, "Error, password too long");
      } else if (pw[0] && strcmp(pw, _prefs->ethernet_password) == 0) {
        strcpy(reply, "Error, must differ from the Ethernet password");
      } else if (pw[0] && (strcmp(pw, _prefs->guest_password) == 0 || strcmp(pw, _prefs->ro_password) == 0)) {
        strcpy(reply, "Error, must differ from guest and ro passwords");
      } else {
        savePassword(_prefs->password, pw, reply);
      }
    } else if (memcmp(command, "clear stats", 11) == 0) {
      _callbacks->clearStats();
      strcpy(reply, "(OK - stats reset)");
    } else if (memcmp(command, "get ", 4) == 0) {
      handleGetCmd(sender_timestamp, command, reply);
    } else if (memcmp(command, "set ", 4) == 0) {
      handleSetCmd(sender_timestamp, command, reply, usbConsole);
    } else if (strcmp(command, "erase") == 0) {
      if (!usbConsole) {
        strcpy(reply, "File system erase requires the USB console");
        return;
      }
      driver->disableTx();
      if (_callbacks->formatFileSystem()) {
        memset(_prefs->ethernet_password, 0, sizeof(_prefs->ethernet_password));
        strcpy(reply, "File system erase: OK");
      } else {
        strcpy(reply, "File system erase: Err");
      }
    } else if (memcmp(command, "ver", 3) == 0) {
      if (usbConsole) {
        // Repeater Setup gates supported commands on the first version number in this reply.
        snprintf(reply, 160, "v1.19.0 (Build: %s) tannerryan/MeshCore %s",
                 _callbacks->getBuildDate(), _callbacks->getFirmwareVer());
      } else {
        snprintf(reply, 160, "%s (Build: %s)", _callbacks->getFirmwareVer(), _callbacks->getBuildDate());
      }
    } else if (memcmp(command, "board", 5) == 0) {
      sprintf(reply, "%s", _board->getManufacturerName());
    } else if (strcmp(command, "power") == 0) {
      const char* usb_state = _board->hasUsbPowerDetect()
                                  ? (_board->isUsbPowered() ? "yes" : "no")
                                  : "n/a";
      const char* solar_state = _board->hasSolarChargerDetect()
                                    ? (_board->isSolarChargerActive() ? "yes" : "no")
                                    : "n/a";
      snprintf(reply, 160, "batt:%u mV usb:%s solar_chg:%s ext:%s charger:%s",
              (unsigned)_board->getBattMilliVolts(),
              usb_state,
              solar_state,
              _board->isExternalPowered() ? "yes" : "no",
              _board->isChargerActive() ? "yes" : "no");
    } else if (memcmp(command, "sensor get ", 11) == 0) {
      const char* key = command + 11;
      const char* val = _sensors->getSettingByKey(key);
      if (val != NULL) {
        sprintf(reply, "> %s", val);
      } else {
        strcpy(reply, "null");
      }
    } else if (memcmp(command, "sensor set ", 11) == 0) {
      if (strlen(command + 11) >= sizeof(tmp)) {
        strcpy(reply, "Error: sensor setting too long");
        return;
      }
      strcpy(tmp, &command[11]);
      const char *parts[2];
      int num = mesh::Utils::parseTextParts(tmp, parts, 2, ' ');
      const char *key = (num > 0) ? parts[0] : "";
      const char *value = (num > 1) ? parts[1] : "null";
#if ENV_INCLUDE_GPS == 1
      if (!strcmp(key, "gps_interval")) {
        long seconds;
        if (settings::parseUnsigned(value, 86400, seconds) && _sensors->setSettingValue(key, value)) {
          _prefs->gps_interval = seconds;
          savePrefs(reply, "OK");
        } else {
          strcpy(reply, "Error: GPS interval must be 0-86400 seconds");
        }
        return;
      }
#endif
      if (_sensors->setSettingValue(key, value)) {
        strcpy(reply, "ok");
      } else {
        strcpy(reply, "can't find custom var");
      }
    } else if (memcmp(command, "sensor list", 11) == 0) {
      char* dp = reply;
      int start = 0;
      int end = _sensors->getNumSettings();
      if (strlen(command) > 11) {
        start = _atoi(command+12);
      }
      if (start >= end) {
        strcpy(reply, "no custom var");
      } else {
        const int reply_max = 160;    // callers pass a 160-byte reply buffer
        const int next_reserve = 16;  // room for "... next:NNN"
        sprintf(dp, "%d vars\n", end);
        dp = strchr(dp, 0);
        int i;
        for (i = start; i < end; i++) {
          const char* name = _sensors->getSettingName(i);
          const char* value = _sensors->getSettingValue(i);
          if (name == NULL) name = "?";
          if (value == NULL) value = "";
          int room = reply_max - next_reserve - (int)(dp - reply);
          int need = snprintf(NULL, 0, "%s=%s\n", name, value);
          if (need >= room && i > start) break;   // continue on the next page
          snprintf(dp, room, "%s=%s\n", name, value);   // a single oversized entry is truncated
          dp = strchr(dp, 0);
          if (need >= room) { i++; break; }
        }
        if (i < end) {
          snprintf(dp, reply_max - (int)(dp - reply), "... next:%d", i);
        } else if (dp > reply && *(dp-1) == '\n') {
          *(dp-1) = 0; // remove last CR
        }
      }
    } else if (_prefs->getGpsPrefs()->handleCommand(command, *_sensors, reply)) {
      if (_prefs->getGpsPrefs()->isDirty()) savePrefs(reply);
    } else if (memcmp(command, "region", 6) == 0) {
      handleRegionCmd(command, reply);
#if ENV_INCLUDE_GPS == 1
    } else if (memcmp(command, "gps setloc", 10) == 0) {
      if (settings::inRange(_sensors->node_lat, -90, 90) &&
          settings::inRange(_sensors->node_lon, -180, 180)) {
        _prefs->node_lat = _sensors->node_lat;
        _prefs->node_lon = _sensors->node_lon;
        _prefs->getGpsPrefs()->applyGuardReference(*_sensors);
        savePrefs(reply, "OK");
      } else {
        strcpy(reply, "Error: invalid GPS coordinates");
      }
#endif
    } else if (memcmp(command, "powersaving on", 14) == 0) {
#if defined(NRF52_PLATFORM)
      _prefs->powersaving_enabled = 1;
      savePrefs(reply, "on - Immediate effect");
#elif defined(ESP32) && !defined(WITH_BRIDGE)
      _prefs->powersaving_enabled = 1;
      savePrefs(reply, "on - After 2 minutes");
#elif defined(WITH_BRIDGE)
      strcpy(reply, "Bridge not supported");
#else
      strcpy(reply, "Board not supported");
#endif
    } else if (memcmp(command, "powersaving off", 15) == 0) {
      _prefs->powersaving_enabled = 0;
      savePrefs(reply, "off");
    } else if (memcmp(command, "powersaving", 11) == 0) {
      if (_prefs->powersaving_enabled) {
        strcpy(reply, "on");
      } else {
        strcpy(reply, "off");
      }
    } else if (memcmp(command, "log start", 9) == 0) {
      _callbacks->setLoggingOn(true);
      strcpy(reply, "   logging on");
    } else if (memcmp(command, "log stop", 8) == 0) {
      _callbacks->setLoggingOn(false);
      strcpy(reply, "   logging off");
    } else if (memcmp(command, "log erase", 9) == 0) {
      _callbacks->eraseLogFile();
      strcpy(reply, "   log erased");
    } else if (sender_timestamp == 0 && memcmp(command, "log", 3) == 0) {
      _callbacks->dumpLogFile();
      strcpy(reply, "   EOF");
    } else if (sender_timestamp == 0 && memcmp(command, "stats-packets", 13) == 0 && (command[13] == 0 || command[13] == ' ')) {
      _callbacks->formatPacketStatsReply(reply);
    } else if (sender_timestamp == 0 && memcmp(command, "stats-radio", 11) == 0 && (command[11] == 0 || command[11] == ' ')) {
      _callbacks->formatRadioStatsReply(reply);
    } else if (sender_timestamp == 0 && memcmp(command, "stats-core", 10) == 0 && (command[10] == 0 || command[10] == ' ')) {
      _callbacks->formatStatsReply(reply);
    } else {
      strcpy(reply, "Unknown command");
    }
}

void CommonCLI::handleSetCmd(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole) {
  const char* config = &command[4];

  if (memcmp(config, "allow.read.only ", 16) == 0) {
    if (strcmp(config + 16, "on") == 0 || strcmp(config + 16, "off") == 0) {
      _prefs->allow_read_only = strcmp(config + 16, "on") == 0;
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error: use on or off");
    }
  } else if (memcmp(config, "flood.advert.interval ", 22) == 0) {
    long hours;
    if (!settings::parseUnsigned(config + 22, 168, hours) || (hours > 0 && hours < 3)) {
      strcpy(reply, "Error: interval must be 0 or 3-168 hours");
    } else {
      _prefs->flood_advert_interval = (uint8_t)(hours);
      _callbacks->updateFloodAdvertTimer();
      strcpy(reply, savePrefs() ? "OK" : "Error: save failed");
    }
  } else if (memcmp(config, "advert.interval ", 16) == 0) {
    long mins;
    if (!settings::parseUnsigned(config + 16, 240, mins) ||
        (mins > 0 && mins < MIN_LOCAL_ADVERT_INTERVAL) || (mins & 1)) {
      sprintf(reply, "Error: interval must be 0 or an even %d-240 minutes", MIN_LOCAL_ADVERT_INTERVAL);
    } else {
      _prefs->advert_interval = (uint8_t)(mins / 2);
      _callbacks->updateAdvertTimer();
      strcpy(reply, savePrefs() ? "OK" : "Error: save failed");
    }
  } else if (memcmp(config, "advert.loc ", 11) == 0) {
    if (strcmp(config+11, "none") == 0) {
      _prefs->advert_loc_policy = ADVERT_LOC_NONE;
      savePrefs(reply, "OK");
    } else if (strcmp(config+11, "share") == 0) {
      _prefs->advert_loc_policy = ADVERT_LOC_SHARE;
      savePrefs(reply, "OK");
    } else if (strcmp(config+11, "prefs") == 0) {
      _prefs->advert_loc_policy = ADVERT_LOC_PREFS;
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error, invalid policy");
    }    
#ifdef ETHERNET_ENABLED
  } else if (strncmp(config, "eth.password", 12) == 0 && (config[12] == 0 || config[12] == ' ')) {
    const char* value = config[12] ? config + 13 : "";
    auto& password = _prefs->ethernet_password;
    if (!usbConsole) {
      strcpy(reply, "Set the Ethernet password from the USB console");
    } else if (strlen(value) >= sizeof(password)) {
      strcpy(reply, "Error, password too long");
    } else if (*value && (strcmp(value, _prefs->password) == 0 ||
                         strcmp(value, _prefs->guest_password) == 0 ||
                         strcmp(value, _prefs->ro_password) == 0)) {
      strcpy(reply, "Error, must differ from the mesh passwords");
    } else {
      char previous[sizeof(password)];
      memcpy(previous, password, sizeof(password));
      memset(password, 0, sizeof(password));
      strcpy(password, value);
      if (_callbacks->savePrefs()) {
        strcpy(reply, *value ? "OK" : "Ethernet login disabled");
      } else {
        memcpy(password, previous, sizeof(password));
        strcpy(reply, "Error, could not save Ethernet password");
      }
    }
#endif
  } else if (strncmp(config, "guest.password", 14) == 0 && (config[14] == 0 || config[14] == ' ')) {
    char pw[sizeof(_prefs->guest_password)];
    const char* value = config[14] ? config + 15 : "";
    StrHelper::strncpy(pw, value, sizeof(pw));
    if (strlen(value) >= sizeof(pw)) {
      strcpy(reply, "Error, password too long");
    } else if (pw[0] && strcmp(pw, _prefs->ethernet_password) == 0) {
      strcpy(reply, "Error, must differ from the Ethernet password");
    } else if (pw[0] && (strcmp(pw, _prefs->password) == 0 || strcmp(pw, _prefs->ro_password) == 0)) {
      strcpy(reply, "Error, must differ from admin and ro passwords");
    } else {
      savePassword(_prefs->guest_password, pw, reply);
    }
  } else if (memcmp(config, "ro.password", 11) == 0 && (config[11] == 0 || config[11] == ' ')) {
    char pw[sizeof(_prefs->ro_password)];
    const char* value = config[11] ? config + 12 : "";
    StrHelper::strncpy(pw, value, sizeof(pw));
    if (strlen(value) >= sizeof(pw)) {
      strcpy(reply, "Error, password too long");
    } else if (pw[0] && strcmp(pw, _prefs->ethernet_password) == 0) {
      strcpy(reply, "Error, must differ from the Ethernet password");
    } else if (pw[0] && (strcmp(pw, _prefs->password) == 0 || strcmp(pw, _prefs->guest_password) == 0)) {
      strcpy(reply, "Error, must differ from admin and guest passwords");
    } else {
      savePassword(_prefs->ro_password, pw, reply);
    }
  } else if (memcmp(config, "name ", 5) == 0) {
    if (isValidName(&config[5])) {
      StrHelper::strncpy(_prefs->node_name, &config[5], sizeof(_prefs->node_name));
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error, bad chars");
    }
  } else if (memcmp(config, "repeat ", 7) == 0) {
    if (strcmp(config + 7, "on") && strcmp(config + 7, "off")) {
      strcpy(reply, "Error: use on or off");
      return;
    }
    _prefs->disable_fwd = !strcmp(config + 7, "off");
    savePrefs(reply, _prefs->disable_fwd ? "OK - repeat is now OFF" : "OK - repeat is now ON");
  } else if (memcmp(config, "lat ", 4) == 0) {
    if (settings::parseDecimal(config + 4, -90, 90, _prefs->node_lat)) {
      _prefs->getGpsPrefs()->applyGuardReference(*_sensors);
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error: latitude must be -90 to 90");
    }
  } else if (memcmp(config, "lon ", 4) == 0) {
    if (settings::parseDecimal(config + 4, -180, 180, _prefs->node_lon)) {
      _prefs->getGpsPrefs()->applyGuardReference(*_sensors);
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error: longitude must be -180 to 180");
    }
  } else if (memcmp(config, "flood.max.unscoped ", 19) == 0) {
    long m;
    if (settings::parseUnsigned(config + 19, 64, m)) {
      _prefs->flood_max_unscoped = static_cast<uint8_t>(m);
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error, max 64");
    } 
  } else if (memcmp(config, "flood.max.advert ", 17) == 0) {
    long m;
    if (settings::parseUnsigned(config + 17, 64, m)) {
      _prefs->flood_max_advert = static_cast<uint8_t>(m);
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error, max 64");
    }
  } else if (memcmp(config, "flood.max ", 10) == 0) {
    long m;
    if (settings::parseUnsigned(config + 10, 64, m)) {
      _prefs->flood_max = static_cast<uint8_t>(m);
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error, max 64");
    }
  } else if (memcmp(config, "owner.info ", 11) == 0) {
    config += 11;
    char *dp = _prefs->owner_info;
    while (*config && dp - _prefs->owner_info < sizeof(_prefs->owner_info)-1) {
      *dp++ = (*config == '|') ? '\n' : *config;    // translate '|' to newline chars
      config++;
    }
    *dp = 0;
    savePrefs(reply, "OK");
  } else if (memcmp(config, "loop.detect ", 12) == 0) {
    config += 12;
    uint8_t mode;
    if (strcmp(config, "off") == 0) {
      mode = LOOP_DETECT_OFF;
    } else if (strcmp(config, "minimal") == 0) {
      mode = LOOP_DETECT_MINIMAL;
    } else if (strcmp(config, "moderate") == 0) {
      mode = LOOP_DETECT_MODERATE;
    } else if (strcmp(config, "strict") == 0) {
      mode = LOOP_DETECT_STRICT;
    } else {
      mode = 0xFF;
      strcpy(reply, "Error, must be: off, minimal, moderate, or strict");
    }
    if (mode != 0xFF) {
      _prefs->loop_detect = mode;
      savePrefs(reply, "OK");
    }
  } else if (sender_timestamp == 0 && memcmp(config, "freq ", 5) == 0) {
    char* end;
    const float frequency = strtof(config + 5, &end);
    if (*end || !LoRaProfile::validFrequency(frequency)) {
      strcpy(reply, "Error: invalid frequency");
      return;
    }
    _prefs->freq = frequency;
    strcpy(reply, savePrefs() ? "OK - reboot to apply" : "Error: save failed, check after reboot");
#ifdef WITH_BRIDGE
  } else if (memcmp(config, "bridge.enabled ", 15) == 0) {
    if (strcmp(config + 15, "on") == 0 || strcmp(config + 15, "off") == 0) {
      _prefs->bridge_enabled = strcmp(config + 15, "on") == 0;
      _callbacks->setBridgeState(_prefs->bridge_enabled);
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error: use on or off");
    }
  } else if (memcmp(config, "bridge.delay ", 13) == 0) {
    long delay;
    if (settings::parseUnsigned(config + 13, 10000, delay)) {
      _prefs->bridge_delay = (uint16_t)delay;
      savePrefs(reply, "OK");
    } else {
      strcpy(reply, "Error: delay must be between 0-10000 ms");
    }
  } else if (memcmp(config, "bridge.source ", 14) == 0) {
    const char* source = config + 14;
    const bool rx = strcmp(source, "rx") == 0 || strcmp(source, "logRx") == 0;
    if (!rx && strcmp(source, "tx") != 0 && strcmp(source, "logTx") != 0) {
      strcpy(reply, "Error: use rx or tx");
      return;
    }
    _prefs->bridge_pkt_src = rx;
    savePrefs(reply, "OK");
#endif
#ifdef WITH_RS232_BRIDGE
  } else if (memcmp(config, "bridge.baud ", 12) == 0) {
    long baud;
    if (settings::parseUnsigned(config + 12, BRIDGE_MAX_BAUD, baud) && baud >= 9600) {
      _prefs->bridge_baud = (uint32_t)baud;
      _callbacks->restartBridge();
      savePrefs(reply, "OK");
    } else {
      sprintf(reply, "Error: baud rate must be between 9600-%d",BRIDGE_MAX_BAUD);
    }
#endif
  } else if (memcmp(config, "adc.multiplier ", 15) == 0) {
    double parsed;
    if (!settings::parseDecimal(config + 15, 0.0, 10.0, parsed)) {
      strcpy(reply, "Error, must be from 0 to 10");
    } else if (_board->setAdcMultiplier(static_cast<float>(parsed))) {
      const float multiplier = static_cast<float>(parsed);
      _prefs->adc_multiplier = multiplier;
      if (!savePrefs(reply)) return;
      if (_prefs->adc_multiplier == 0.0f) {
        strcpy(reply, "OK - using default board multiplier");
      } else {
        sprintf(reply, "OK - multiplier set to %.3f", _prefs->adc_multiplier);
      }
    } else {
      strcpy(reply, "Error: unsupported");
    }
  } else {
    strcpy(reply, "unknown config: ");
    StrHelper::strncpy(&reply[16], config, 160-17);
  }
}

void CommonCLI::handleGetCmd(uint32_t sender_timestamp, char* command, char* reply, bool usbConsole) {
  const char* config = &command[4];
  if (memcmp(config, "allow.read.only", 15) == 0) {
    sprintf(reply, "> %s", _prefs->allow_read_only ? "on" : "off");
  } else if (memcmp(config, "flood.advert.interval", 21) == 0) {
    sprintf(reply, "> %d", ((uint32_t) _prefs->flood_advert_interval));
  } else if (memcmp(config, "advert.interval", 15) == 0) {
    sprintf(reply, "> %d", ((uint32_t) _prefs->advert_interval) * 2);
  } else if (memcmp(config, "advert.loc", 10) == 0) {
    switch (_prefs->advert_loc_policy) {
      case ADVERT_LOC_NONE:
        strcpy(reply, "> none");
        break;
      case ADVERT_LOC_PREFS:
        strcpy(reply, "> prefs");
        break;
      case ADVERT_LOC_SHARE:
        strcpy(reply, "> share");
        break;
      default:
        strcpy(reply, "Error, invalid policy");
    }    
  } else if (memcmp(config, "guest.password", 14) == 0) {
    strcpy(reply, _prefs->guest_password[0] ? "> set" : "> disabled");
  } else if (memcmp(config, "ro.password", 11) == 0) {
    strcpy(reply, _prefs->ro_password[0] ? "> set" : "> disabled");
  } else if (memcmp(config, "name", 4) == 0) {
    sprintf(reply, "> %s", _prefs->node_name);
  } else if (memcmp(config, "repeat", 6) == 0) {
    sprintf(reply, "> %s", _prefs->disable_fwd ? "off" : "on");
  } else if (memcmp(config, "lat", 3) == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(_prefs->node_lat));
  } else if (memcmp(config, "lon", 3) == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(_prefs->node_lon));
  } else if (memcmp(config, "flood.max.advert", 16) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->flood_max_advert);
  } else if (memcmp(config, "flood.max.unscoped", 18) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->flood_max_unscoped);
  } else if (memcmp(config, "flood.max", 9) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->flood_max);
  } else if (memcmp(config, "owner.info", 10) == 0) {
    auto start = reply;
    *reply++ = '>';
    *reply++ = ' ';
    const char* sp = _prefs->owner_info;
    while (*sp && reply - start < 159) {
      *reply++ = (*sp == '\n') ? '|' : *sp;    // translate newline back to orig '|'
      sp++;
    }
    *reply = 0;  // set null terminator
  } else if (memcmp(config, "loop.detect", 11) == 0) {
    if (_prefs->loop_detect == LOOP_DETECT_OFF) {
      strcpy(reply, "> off");
    } else if (_prefs->loop_detect == LOOP_DETECT_MINIMAL) {
      strcpy(reply, "> minimal");
    } else if (_prefs->loop_detect == LOOP_DETECT_MODERATE) {
      strcpy(reply, "> moderate");
    } else {
      strcpy(reply, "> strict");
    }
  } else if (memcmp(config, "public.key", 10) == 0) {
    strcpy(reply, "> ");
    mesh::Utils::toHex(&reply[2], _callbacks->getSelfId().pub_key, PUB_KEY_SIZE);
  } else if (memcmp(config, "role", 4) == 0) {
    sprintf(reply, "> %s", _callbacks->getRole());
  } else if (memcmp(config, "bridge.type", 11) == 0) {
    sprintf(reply, "> %s",
#ifdef WITH_RS232_BRIDGE
            "rs232"
#else
            "none"
#endif
    );
#ifdef WITH_BRIDGE
  } else if (memcmp(config, "bridge.enabled", 14) == 0) {
    sprintf(reply, "> %s", _prefs->bridge_enabled ? "on" : "off");
  } else if (memcmp(config, "bridge.delay", 12) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->bridge_delay);
  } else if (memcmp(config, "bridge.source", 13) == 0) {
    sprintf(reply, "> %s", _prefs->bridge_pkt_src ? "logRx" : "logTx");
#endif
#ifdef WITH_RS232_BRIDGE
  } else if (memcmp(config, "bridge.baud", 11) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->bridge_baud);
#endif
  } else if (memcmp(config, "bootloader.ver", 14) == 0) {
  #ifdef NRF52_PLATFORM
      char ver[32];
      if (_board->getBootloaderVersion(ver, sizeof(ver))) {
          sprintf(reply, "> %s", ver);
      } else {
          strcpy(reply, "> unknown");
      }
  #else
      strcpy(reply, "Error: unsupported");
  #endif
  } else if (memcmp(config, "adc.multiplier", 14) == 0) {
    float adc_mult = _board->getAdcMultiplier();
    if (adc_mult == 0.0f) {
      strcpy(reply, "Error: unsupported");
    } else {
      sprintf(reply, "> %.3f", adc_mult);
    }
  // Power management commands
  } else if (memcmp(config, "pwrmgt.support", 14) == 0) {
#ifdef NRF52_POWER_MANAGEMENT
    strcpy(reply, "> supported");
#else
    strcpy(reply, "> unsupported");
#endif
  } else if (memcmp(config, "pwrmgt.source", 13) == 0) {
#ifdef NRF52_POWER_MANAGEMENT
    strcpy(reply, _board->isExternalPowered() ? "> external" : "> battery");
#else
    strcpy(reply, "ERROR: Power management not supported");
#endif
  } else if (memcmp(config, "pwrmgt.bootreason", 17) == 0) {
    sprintf(reply, "> Reset: %s; Shutdown: %s",
      _board->getResetReasonString(_board->getResetReason()),
      _board->getShutdownReasonString(_board->getShutdownReason()));
  } else if (memcmp(config, "pwrmgt.bootmv", 13) == 0) {
#ifdef NRF52_POWER_MANAGEMENT
    sprintf(reply, "> %u mV", _board->getBootVoltage());
#else
    strcpy(reply, "ERROR: Power management not supported");
#endif
  } else {
    snprintf(reply, 160, "??: %s", config);
  }
}

/// Return the first character after leading ASCII spaces.
static char* skipSpaces(char* s) {
  while (*s == ' ') s++;
  return s;
}

/// Remove trailing ASCII spaces in a mutable string.
static void rtrimSpaces(char* s) {
  char* e = s + strlen(s);
  while (e > s && e[-1] == ' ') *--e = '\0';
}

/// Split one space-delimited token and advance the mutable cursor.
static char* takeToken(char** cursor) {
  char* p = skipSpaces(*cursor);
  if (*p == '\0') { *cursor = p; return nullptr; }
  char* tok = p;
  while (*p && *p != ' ') p++;
  if (*p) *p++ = '\0';
  *cursor = p;
  return tok;
}

/// Split a region name from an optional jump target in place.
static char* splitNameJump(char* tok) {
  for (char* q = tok; *q; q++) {
    if (*q == '|' || *q == ',') {
      *q = '\0';
      char* jump = skipSpaces(q + 1);
      rtrimSpaces(jump);
      return jump;
    }
  }
  return nullptr;
}

/// Add one region definition segment and update the current parent.
static bool processRegionDefSegment(RegionMap* map, char* tok, RegionEntry** cursor, char* reply) {
  char* jump = splitNameJump(tok);
  char* name = skipSpaces(tok);
  if (*name == '\0') { snprintf(reply, 160, "Err - empty name"); return false; }
  if (jump && *jump == '\0') { snprintf(reply, 160, "Err - empty jump"); return false; }

  RegionEntry* r = map->putRegion(name, (*cursor)->id);
  if (r == NULL) { snprintf(reply, 160, "Err - put failed: %s", name); return false; }
  r->flags = 0;

  if (jump) {
    RegionEntry* j = map->findByNamePrefix(jump);
    if (j == NULL) { snprintf(reply, 160, "Err - unknown jump: %s", jump); return false; }
    *cursor = j;
  } else {
    *cursor = r;
  }
  return true;
}

void CommonCLI::handleRegionCmd(char* command, char* reply) {
  reply[0] = 0;

  // `region def`: must run before parseTextParts mutates the buffer
  char* cmd = skipSpaces(command);
  if (strncmp(cmd, "region def", 10) == 0 && (cmd[10] == ' ' || cmd[10] == '\0')) {
    char* payload = skipSpaces(cmd + 10);
    rtrimSpaces(payload);
    if (*payload == '\0') { snprintf(reply, 160, "Err - empty def"); return; }

    RegionEntry* cursor = &_region_map->getWildcard();
    for (char* tok; (tok = takeToken(&payload)) != nullptr; ) {
      if (!processRegionDefSegment(_region_map, tok, &cursor, reply)) return;
    }
    _region_map->exportTo(reply, 160);
    return;
  }

  const char* parts[4];
  int n = mesh::Utils::parseTextParts(command, parts, 4, ' ');
  if (n == 1) {
    _region_map->exportTo(reply, 160);
  } else if (n >= 2 && strcmp(parts[1], "load") == 0) {
    _callbacks->startRegionsLoad();
  } else if (n >= 2 && strcmp(parts[1], "save") == 0) {
    _prefs->discovery_mod_timestamp = getRTCClock()->getCurrentTime();   // this node is now 'modified' (for discovery info)
    const bool settingsSaved = savePrefs(reply);
    const bool success = _callbacks->saveRegions() && settingsSaved;
    strcpy(reply, success ? "OK" : "Err - save failed");
  } else if (n >= 3 && strcmp(parts[1], "allowf") == 0) {
    auto region = _region_map->findByNamePrefix(parts[2]);
    if (region) {
      region->flags &= ~REGION_DENY_FLOOD;
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n >= 3 && strcmp(parts[1], "denyf") == 0) {
    auto region = _region_map->findByNamePrefix(parts[2]);
    if (region) {
      region->flags |= REGION_DENY_FLOOD;
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n >= 3 && strcmp(parts[1], "get") == 0) {
    auto region = _region_map->findByNamePrefix(parts[2]);
    if (region) {
      auto parent = _region_map->findById(region->parent);
      if (parent && parent->id != 0) {
        sprintf(reply, " %s (%s) %s", region->name, parent->name, (region->flags & REGION_DENY_FLOOD) ? "" : "F");
      } else {
        sprintf(reply, " %s %s", region->name, (region->flags & REGION_DENY_FLOOD) ? "" : "F");
      }
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n >= 3 && strcmp(parts[1], "home") == 0) {
    auto home = _region_map->findByNamePrefix(parts[2]);
    if (home) {
      _region_map->setHomeRegion(home);
      sprintf(reply, " home is now %s", home->name);
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n == 2 && strcmp(parts[1], "home") == 0) {
    auto home = _region_map->getHomeRegion();
    sprintf(reply, " home is %s", home ? home->name : "*");
  } else if (n >= 3 && strcmp(parts[1], "default") == 0) {
    if (strcmp(parts[2], "<null>") == 0) {
      _region_map->setDefaultRegion(NULL);
      _callbacks->onDefaultRegionChanged(NULL);
      strcpy(reply, _callbacks->saveRegions() ? " default scope is now <null>" : "Err - scope changed but not saved");
    } else {
      auto def = _region_map->findByNamePrefix(parts[2]);
      if (def == NULL) {
        def = _region_map->putRegion(parts[2], 0);  // auto-create the default region
      }
      if (def) {
        def->flags = 0;   // make sure allow flood enabled
        _region_map->setDefaultRegion(def);
        _callbacks->onDefaultRegionChanged(def);
        if (_callbacks->saveRegions()) sprintf(reply, " default scope is now %s", def->name);
        else strcpy(reply, "Err - scope changed but not saved");
      } else {
        strcpy(reply, "Err - region table full");
      }
    }
  } else if (n == 2 && strcmp(parts[1], "default") == 0) {
    auto def = _region_map->getDefaultRegion();
    sprintf(reply, " default scope is %s", def ? def->name : "<null>");
  } else if (n >= 3 && strcmp(parts[1], "put") == 0) {
    auto parent = n >= 4 ? _region_map->findByNamePrefix(parts[3]) : &(_region_map->getWildcard());
    if (parent == NULL) {
      strcpy(reply, "Err - unknown parent");
    } else {
      auto region = _region_map->putRegion(parts[2], parent->id);
      if (region == NULL) {
        strcpy(reply, "Err - unable to put");
      } else {
        region->flags = 0;   // New default: enable flood
        strcpy(reply, "OK - (flood allowed)");
      }
    }
  } else if (n >= 3 && strcmp(parts[1], "remove") == 0) {
    auto region = _region_map->findByName(parts[2]);
    if (region) {
      if (_region_map->removeRegion(*region)) {
        _callbacks->onDefaultRegionChanged(_region_map->getDefaultRegion());
        strcpy(reply, "OK");
      } else {
        strcpy(reply, "Err - not empty");
      }
    } else {
      strcpy(reply, "Err - not found");
    }
  } else if (n >= 3 && strcmp(parts[1], "list") == 0) {
    uint8_t mask = 0;
    bool invert = false;
    
    if (strcmp(parts[2], "allowed") == 0) {
      mask = REGION_DENY_FLOOD;
      invert = false;  // list regions that DON'T have DENY flag
    } else if (strcmp(parts[2], "denied") == 0) {
      mask = REGION_DENY_FLOOD;
      invert = true;   // list regions that DO have DENY flag
    } else {
      strcpy(reply, "Err - use 'allowed' or 'denied'");
      return;
    }
    
    int len = _region_map->exportNamesTo(reply, 160, mask, invert);
    if (len == 0) {
      strcpy(reply, "-none-");
    }
  } else {
    strcpy(reply, "Err - ??");
  }
}
