#include "CommonRadioPrefs.h"
#include "AirtimePrefs.h"
#include "LoRaProfile.h"
#include "SettingsValidation.h"
#include "TxtDataHelpers.h"
#include "Utils.h"
#include "target.h"

bool CommonRadioPrefs::handleCommand(const char* command, uint32_t sender_timestamp, char* reply) {
  if (strcmp(command, "get radio") == 0) {
    char freq[16], bw[16];
    strcpy(freq, StrHelper::ftoa(getFreq()));
    strcpy(bw, StrHelper::ftoa3(getBandwidth()));
    sprintf(reply, "> %s,%s,%d,%d", freq, bw, (uint32_t)getSpreadFactor(), (uint32_t)getCodingRate());
    return true;
  }
  if (strncmp(command, "set radio ", 10) == 0) {
    LoRaProfile profile{};
    if (profile.parse(command + 10)) {
      setSpreadFactor(profile.sf);
      setCodingRate(profile.cr);
      setFreq(profile.freq);
      setBandwidth(profile.bw);
      strcpy(reply, "OK - reboot to apply");
    } else {
      strcpy(reply, "Error, invalid radio params");
    }
    return true;
  }

  if (strcmp(command, "get freq") == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(getFreq()));
    return true;
  }

  if (strcmp(command, "get dutycycle") == 0) {
    airtime::formatDutyCycle(reply, "> ", getAirtimeFactor());
    return true;
  }
  if (strncmp(command, "set dutycycle ", 14) == 0) {
    float factor;
    if (!airtime::parseDutyCycle(command + 14, factor)) {
      strcpy(reply, "ERROR: dutycycle must be 0.1-100");
    } else {
      setAirtimeFactor(factor);
      airtime::formatDutyCycle(reply, "OK - ", getAirtimeFactor());
    }
    return true;
  }

  if (strcmp(command, "get int.thresh") == 0) {
    sprintf(reply, "> %d", (uint32_t) getIntThresh());
    return true;
  }
  if (strncmp(command, "set int.thresh ", 15) == 0) {
    long threshold;
    if (settings::parseUnsigned(command + 15, 255, threshold)) {
      setIntThresh(threshold);
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, must be 0-255");
    }
    return true;
  }

  if (strcmp(command, "get cad") == 0) {
    sprintf(reply, "> %s", isCadEnabled() ? "on" : "off");
    return true;
  }
  if (strncmp(command, "set cad ", 8) == 0) {
    if (strcmp(command + 8, "on") == 0 || strcmp(command + 8, "off") == 0) {
      setCadEnabled(strcmp(command + 8, "on") == 0);
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error: use on or off");
    }
    return true;
  }

  if (strcmp(command, "get radio.rxgain") == 0) {
    if (radio_driver.supportsRxBoostedGain()) {
      sprintf(reply, "> %s", radio_driver.getRxBoostedGainMode() ? "on" : "off");
    } else {
      strcpy(reply, "Error: unsupported");
    }
    return true;
  }
  if (strncmp(command, "set radio.rxgain ", 17) == 0) {
    const bool enabled = strcmp(command + 17, "on") == 0;
    if (!enabled && strcmp(command + 17, "off") != 0) {
      strcpy(reply, "Error: use on or off");
    } else if (!radio_driver.supportsRxBoostedGain()) {
      strcpy(reply, "Error: unsupported");
    } else if (radio_driver.setRxBoostedGainMode(enabled)) {
      setRxGain(enabled);
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error: radio gain failed");
    }
    return true;
  }

  if (strncmp(command, "get tx", 6) == 0 && (command[6] == 0 || command[6] == ' ')) {
    sprintf(reply, "> %d", (int32_t) getTxPower());
    return true;
  }
  if (strncmp(command, "set tx ", 7) == 0) {
    char* end;
    const long power = strtol(command + 7, &end, 10);
    if (*end || end == command + 7 || power < -17 || power > 22 || !LoRaProfile::validPower(power)) {
      strcpy(reply, "Error: invalid power");
      return true;
    }
    const bool wasGranted = radio_driver.txGranted();
    if (radio_driver.powerApplied(power) || radio_driver.setTxPower(power)) {
      setTxPower(power);
      strcpy(reply, radio_driver.powerApplyPending() ? "OK - pending" : "OK - applied");
    } else {
      if (wasGranted) markDirty(); // Save the revoked grant with the previous power.
      strcpy(reply, "Error: radio power rejected");
    }
    return true;
  }

  if (strcmp(command, "get rxdelay") == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(getRxDelay()));
    return true;
  }
  if (strncmp(command, "set rxdelay ", 12) == 0) {
    double db;
    if (settings::parseDecimal(command + 12, 0, settings::MaxRxDelay, db)) {
      setRxDelay(db);
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, must be 0-20");
    }
    return true;
  }

  if (strcmp(command, "get agc.reset.interval") == 0) {
    sprintf(reply, "> %d", (uint32_t) getAgcResetInt());
    return true;
  }
  if (strncmp(command, "set agc.reset.interval ", 23) == 0) {
    long secs;
    if (settings::parseUnsigned(command + 23, 255 * 4, secs)) {
      setAgcResetInt(static_cast<uint16_t>(secs));
      sprintf(reply, "OK - interval rounded to %d", (uint32_t) getAgcResetInt());
    } else {
      strcpy(reply, "Error, must be 0-1020");
    }
    return true;
  }

  if (strcmp(command, "get path.hash.mode") == 0) {
    sprintf(reply, "> %d", (uint32_t)getHashMode());
    return true;
  }
  if (strncmp(command, "set path.hash.mode ", 19) == 0) {
    long mode;
    if (settings::parseUnsigned(command + 19, 2, mode)) {
      setHashMode(static_cast<uint8_t>(mode));
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, must be 0,1, or 2");
    }
    return true;
  }

  if (strcmp(command, "get multi.acks") == 0) {
    sprintf(reply, "> %d", (uint32_t) getMultiAcks());
    return true;
  }
  if (strncmp(command, "set multi.acks ", 15) == 0) {
    long enabled;
    if (settings::parseUnsigned(command + 15, 1, enabled)) {
      setMultiAcks(enabled);
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, must be 0 or 1");
    }
    return true;
  }

  if (strcmp(command, "get txdelay") == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(getFloodTxDelay()));
    return true;
  }
  if (strncmp(command, "set txdelay ", 12) == 0) {
    double delay;
    if (settings::parseDecimal(command + 12, 0, 2.0, delay)) {
      setFloodTxDelay(static_cast<float>(delay));
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, must be 0-2");
    }
    return true;
  }

  if (strcmp(command, "get direct.txdelay") == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(getDirectTxDelay()));
    return true;
  }
  if (strncmp(command, "set direct.txdelay ", 19) == 0) {
    double delay;
    if (settings::parseDecimal(command + 19, 0, 2.0, delay)) {
      setDirectTxDelay(static_cast<float>(delay));
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, must be 0-2");
    }
    return true;
  }

  return false; // not handled
}
