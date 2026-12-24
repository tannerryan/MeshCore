#pragma once

/// Host radio configuration stub.
struct HostRadioDriver {
  /// Report that this inert host stub has no gain control.
  bool supportsRxBoostedGain() const { return false; }
  /// Return the inactive gain mode of this inert host stub.
  bool getRxBoostedGainMode() const { return false; }
  /// Reject RX gain changes in this inert host stub.
  bool setRxBoostedGainMode(bool) { return false; }
  /// Ignore transmit power changes in this inert host stub.
  void setTxPower(int) { }
};

inline HostRadioDriver radio_driver;
