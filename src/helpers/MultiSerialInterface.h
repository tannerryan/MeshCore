#pragma once

#include "BaseSerialInterface.h"

#ifndef MAX_INTERFACES
  // ble, usb, wifi, ethernet
  #define MAX_INTERFACES 4
#endif

enum class InterfaceType : uint8_t {
  NONE,
  Bluetooth,
  USB,
  WiFi,
  Ethernet,
  HardwareSerial
};

class MultiSerialInterface : public BaseSerialInterface {
private:

  struct RegisteredInterface {
    InterfaceType type = InterfaceType::NONE;
    BaseSerialInterface* instance = nullptr;
  };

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

  bool hasActiveSession() const {
    return _enabled && _active && _active->isEnabled() && _active->isConnected()
      && _active->connectionGeneration() == _activeGeneration;
  }

  void clearActiveSession() {
    if (!_active) return;
    _active = nullptr;
    _activeType = InterfaceType::NONE;
    ++_generation;
  }

public:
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

  void enableBluetooth() {
    for(auto iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        iface.instance->enable();
      }
    }
  }

  void disableBluetooth() {
    for(auto iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        iface.instance->disable();
      }
    }
  }

  bool isBluetoothEnabled() {
    for(auto iface : _interfaces){
      if(iface.instance && iface.type == InterfaceType::Bluetooth){
        return iface.instance->isEnabled();
      }
    }
    return false; 
  }

  bool networkEnabled() const { return allowNetwork; }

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

  void enable() override {
    _enabled = true;
    for(auto iface : _interfaces){
      if (iface.instance && (!network(iface.type) || allowNetwork)) {
        iface.instance->enable();
      }
    }
  }

  // disable all interfaces
  void disable() override {
    _enabled = false;
    clearActiveSession();
    for(auto iface : _interfaces){
      if(iface.instance){
        iface.instance->disable();
      }
    }
  }

  bool isEnabled() const override { 
    return _enabled; 
  }

  bool isConnected() const override { return hasActiveSession(); }
  uint32_t connectionGeneration() const override { return _generation; }
  InterfaceType activeType() const { return hasActiveSession() ? _activeType : InterfaceType::NONE; }

  // loop all interfaces
  void loop() override {
    for(auto iface : _interfaces){
      if(iface.instance){
        iface.instance->loop();
      }
    }
    if (!hasActiveSession()) clearActiveSession();
  }

  bool isWriteBusy() const override {
    return hasActiveSession() && _active->isWriteBusy();
  }

  size_t writeFrame(const uint8_t src[], size_t len) override {
    return hasActiveSession() && len > 0 ? _active->writeFrame(src, len) : 0;
  }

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
