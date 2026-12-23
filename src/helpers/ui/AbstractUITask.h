#pragma once

#include <MeshCore.h>
#include <helpers/ui/DisplayDriver.h>
#include <helpers/ui/UIScreen.h>
#include <helpers/SensorManager.h>
#include <helpers/MultiSerialInterface.h>
#include <helpers/MeshEventListener.h>
#include <helpers/CompanionNodePrefs.h>
#include <Arduino.h>

#ifdef PIN_BUZZER
  #include <helpers/ui/buzzer.h>
#endif

/// Types of UI notifications raised by mesh events.
enum class UIEventType {
    none,
    contactMessage,
    channelMessage,
    roomMessage,
    newContactMessage,
    ack
};

/// UI lifecycle and mesh event interface shared by companion screens.
class AbstractUITask : public MeshEventListener {
protected:
  mesh::MainBoard* _board;
  MultiSerialInterface* _interfaceManager;

  /// Retain the board and optional companion transport manager for UI callbacks.
  AbstractUITask(mesh::MainBoard* board, MultiSerialInterface* interfaceManager = NULL) : _board(board), _interfaceManager(interfaceManager) {
  }

public:
  /// Return whether a companion transport currently owns a session.
  bool hasConnection() const { return _interfaceManager->isConnected(); }
  /// Read battery voltage in millivolts from the board.
  uint16_t getBattMilliVolts() const { return _board->getBattMilliVolts(); }
  /// Return the current Bluetooth interface state.
  bool isBluetoothEnabled() const { return _interfaceManager->isBluetoothEnabled(); }
  /// Enable the companion Bluetooth interface.
  void enableBluetooth() { _interfaceManager->enableBluetooth(); }
  /// Disable the companion Bluetooth interface.
  void disableBluetooth() { _interfaceManager->disableBluetooth(); }

  /// Schedule a UI update for the given mesh event.
  virtual void notify(UIEventType t = UIEventType::none) = 0;
  /// Advance UI timers, input handling and scheduled display work.
  virtual void loop() = 0;
};
