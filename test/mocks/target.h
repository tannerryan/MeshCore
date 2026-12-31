#pragma once

/// Host radio configuration stub.
struct HostRadioDriver {
  /// Report that this inert host stub has no gain control.
  bool supportsRxBoostedGain() const { return false; }
  /// Return the inactive gain mode of this inert host stub.
  bool getRxBoostedGainMode() const { return false; }
  /// Reject RX gain changes in this inert host stub.
  bool setRxBoostedGainMode(bool) { return false; }
  /// Accept transmit power changes immediately in this inert host stub.
  bool setTxPower(int) { return true; }
  bool txGranted() const { return false; }
  bool powerApplyPending() const { return false; }
  bool powerApplied(int) const { return false; }
};

inline HostRadioDriver radio_driver;
