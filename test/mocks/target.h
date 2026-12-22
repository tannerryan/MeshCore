#pragma once

struct HostRadioDriver {
  bool setRxBoostedGainMode(bool) { return false; }
  void setTxPower(int) { }
};

inline HostRadioDriver radio_driver;
