#pragma once

/// Host radio configuration stub.
struct HostRadioDriver {
  /// Reject RX gain changes in this inert host stub.
  bool setRxBoostedGainMode(bool) { return false; }
  /// Ignore transmit power changes in this inert host stub.
  void setTxPower(int) { }
};

inline HostRadioDriver radio_driver;
