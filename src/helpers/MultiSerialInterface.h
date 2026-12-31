#pragma once

#include "BaseSerialInterface.h"

#ifndef MAX_INTERFACES
  // ble, usb, wifi, ethernet
  #define MAX_INTERFACES 4
#endif

/// Type of a registered companion transport.
enum class InterfaceType : uint8_t {
  NONE,
  Bluetooth,
  USB,
  WiFi,
  Ethernet,
  HardwareSerial
};

/// Multiplex local transports while assigning one active command session.
class MultiSerialInterface : public BaseSerialInterface {
private:

  /// Borrowed transport pointer and its connection type.
  struct RegisteredInterface {
    InterfaceType type = InterfaceType::NONE;
    BaseSerialInterface* instance = nullptr;
  };

  /// Return whether a type requires explicit network opt-in.
  static bool network(InterfaceType type) {
    return type == InterfaceType::WiFi || type == InterfaceType::Ethernet;
  }
  bool allowNetwork = false;
  bool _enabled = false;
  RegisteredInterface _interfaces[MAX_INTERFACES] = {};
  BaseSerialInterface* _active = nullptr;
  InterfaceType _activeType = InterfaceType::NONE;
  uint32_t _activeGeneration = 0;
  uint32_t _generation = 0;

  /// Check that the active transport still owns the same live session.
  bool hasActiveSession() const {
    return _enabled && _active && _active->isEnabled() && _active->isConnected()
      && _active->connectionGeneration() == _activeGeneration;
  }

  /// Forget active ownership and advance the public generation.
  void clearActiveSession() {
    if (!_active) return;
    _active = nullptr;
    _activeType = InterfaceType::NONE;
    ++_generation;
  }

public:
  /// Register a borrowed interface in a free slot. Returns false when null or full.
  bool addInterface(InterfaceType type, BaseSerialInterface* iface) {
    // make sure an interface was provided
    if(iface == nullptr){
      return false;
    }

    // put it in the first free slot
    for(int i = 0; i < MAX_INTERFACES; i++){
      if(_interfaces[i].instance == nullptr){
        _interfaces[i].instance = iface;
        _interfaces[i].type = type;
        return true;
      }
    }

    // no free slots available
    return false;
  }

  /// Remove a registered interface and end its active session, if any.
  bool removeInterface(BaseSerialInterface* iface) {
    // make sure an interface was provided
    if(iface == nullptr){
      return false;
    }

    // find and remove interface
    for(int i = 0; i < MAX_INTERFACES; i++){
      if(_interfaces[i].instance == iface){
        if (_active == iface) clearActiveSession();
        _interfaces[i] = {};
        return true;
      }
    }

    // interface not found
    return false;
  }

  /// Enable registered Bluetooth transports.
  void enableBluetooth() {
    for(auto iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        iface.instance->enable();
      }
    }
  }

  /// Disable registered Bluetooth transports.
  void disableBluetooth() {
    for(auto iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        iface.instance->disable();
      }
    }
  }

  /// Return whether the first registered Bluetooth transport is enabled.
  bool isBluetoothEnabled() {
    for(auto iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        return iface.instance->isEnabled();
      }
    }
    return false; 
  }

  /// Return the network opt-in state.
  bool networkEnabled() const { return allowNetwork; }

  /// Apply network opt-in to registered Wi-Fi and Ethernet transports.
  void setNetworkEnabled(bool on) {
    allowNetwork = on;
    for (auto iface : _interfaces) {
      if (!iface.instance || !network(iface.type)) continue;
      if (on && _enabled) iface.instance->enable();
      else {
        if (_active == iface.instance) clearActiveSession();
        iface.instance->disable();
      }
    }
  }

  /// Enable local transports and network transports when opted in.
  void enable() override {
    _enabled = true;
    for(auto iface : _interfaces){
      if (iface.instance && (!network(iface.type) || allowNetwork)) {
        iface.instance->enable();
      }
    }
  }

  /// Disable all transports and discard active session ownership.
  void disable() override {
    _enabled = false;
    clearActiveSession();
    for(auto iface : _interfaces){
      if(iface.instance){
        iface.instance->disable();
      }
    }
  }

  /// Return the multiplexer enable state.
  bool isEnabled() const override { 
    return _enabled; 
  }

  /// Return whether the active peer session remains connected.
  bool isConnected() const override { return hasActiveSession(); }
  /// Return the generation of active-session ownership.
  uint32_t connectionGeneration() const override { return _generation; }
  /// Return active transport type, or NONE without a live session.
  InterfaceType activeType() const { return hasActiveSession() ? _activeType : InterfaceType::NONE; }

  /// Service each transport and retire a disconnected active session.
  void loop() override {
    for(auto iface : _interfaces){
      if(iface.instance){
        iface.instance->loop();
      }
    }
    if (!hasActiveSession()) clearActiveSession();
  }

  /// Return whether the active transport refuses another outgoing frame.
  bool isWriteBusy() const override {
    return hasActiveSession() && _active->isWriteBusy();
  }

  /// Write only through the current live session.
  size_t writeFrame(const uint8_t src[], size_t len) override {
    return hasActiveSession() && len > 0 ? _active->writeFrame(src, len) : 0;
  }

  /// Finish a final USB reply without dispatching another command. Once the
  /// header starts the transport owns the suffix, so never resend the frame.
  bool writeFinalUsbFrame(const uint8_t src[], size_t len) {
    bool accepted = false;
    const uint32_t start = millis();
    while (activeType() == InterfaceType::USB && millis() - start < 250) {
      if (!accepted) accepted = writeFrame(src, len) == len;
      else _active->loop();
      if (accepted && !isWriteBusy()) return true;
      delay(1);
    }
    return false;
  }

  /// Submit a room frame through the current session only.
  RoomFrameWrite writeRoomFrame(const uint8_t src[], size_t len) override {
    return hasActiveSession() ? _active->writeRoomFrame(src, len) : RoomFrameWrite::Refused;
  }

  /// Accept room completion from the transport that still owns the session.
  bool roomFrameWritten() const override {
    return hasActiveSession() && _active->roomFrameWritten();
  }

  /// Poll candidate transports and deliver a frame from the active session.
  size_t checkRecvFrame(uint8_t dest[]) override {
    if (!_enabled) return 0;
    if (!hasActiveSession()) clearActiveSession();

    for (const auto& iface : _interfaces) {
      if (!iface.instance || !iface.instance->isEnabled() || iface.instance == _active) continue;
      const uint32_t generation = iface.instance->connectionGeneration();
      const size_t len = iface.instance->checkRecvFrame(dest);
      if (!_active && len > 0 && iface.instance->isConnected()
          && iface.instance->connectionGeneration() == generation) {
        _active = iface.instance;
        _activeType = iface.type;
        _activeGeneration = generation;
        ++_generation;
        return len;
      }
    }

    if (!hasActiveSession()) return 0;
    const size_t len = _active->checkRecvFrame(dest);
    return hasActiveSession() ? len : 0;
  }

};
