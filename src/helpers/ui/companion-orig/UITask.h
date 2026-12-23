#pragma once

#include <MeshCore.h>
#include <helpers/ui/DisplayDriver.h>
#include <helpers/SensorManager.h>
#include <helpers/BaseChatMesh.h>
#include <stddef.h>

#ifdef PIN_BUZZER
  #include <helpers/ui/buzzer.h>
#endif

#include <helpers/ui/AbstractUITask.h>
#include <helpers/CompanionNodePrefs.h>

#include "Button.h"

#ifdef HAS_DRV2605
  #include <helpers/ui/DRV2605Vibration.h>
#endif

/// Companion or server UI task for the selected role.
class UITask : public AbstractUITask {
  DisplayDriver* _display;
  SensorManager* _sensors;
  BaseChatMesh* the_mesh;
  uint32_t _ble_pin;
#ifdef PIN_BUZZER
  genericBuzzer buzzer;
#endif
#ifdef HAS_DRV2605
  DRV2605Vibration vibration;
#endif
  unsigned long _next_refresh, _auto_off;
  NodePrefs* _node_prefs;
  char _version_info[32];
  char _origin[62];
  char _msg[80];
  char _alert[80];
  int _msgcount;
  bool _need_refresh = true;
  bool _displayWasOn = false;  // Track display state before button press
  unsigned long ui_started_at;

  // Button handlers
#ifdef PIN_USER_BTN
  Button* _userButton = nullptr;
#endif
#ifdef PIN_USER_BTN_ANA
  Button* _userButtonAnalog = nullptr;
#endif

  /// Render the selected screen and return milliseconds until its next refresh.
  void renderCurrScreen();
  /// Advance status LED patterns without blocking the UI loop.
  void userLedHandler();
  /// Draw a battery indicator from millivolt readings.
  void renderBatteryIndicator(uint16_t batteryMilliVolts);
  
  // Button action handlers
  /// Wake the UI on any button press.
  void handleButtonAnyPress();
  /// Apply the short-press action to the current screen.
  void handleButtonShortPress();
  /// Apply the double-press action to the current screen.
  void handleButtonDoublePress();
  /// Apply the triple-press action to the current screen.
  void handleButtonTriplePress();
  /// Apply the quadruple-press action to the current screen.
  void handleButtonQuadruplePress();
  /// Apply the long-press action to the current screen.
  void handleButtonLongPress();
 
public:

  /// Bind the board and optional display before beginning this UI role.
  UITask(mesh::MainBoard* board, DisplayDriver* display = NULL) : AbstractUITask(board), _display(display), _sensors(NULL) {
      _next_refresh = 0;
      ui_started_at = 0;
  }
  /// Initialize this UI task or peripheral before regular loop calls.
  void begin(DisplayDriver* display, SensorManager* sensors, NodePrefs* node_prefs, MultiSerialInterface* serial,
             BaseChatMesh* mesh, uint32_t ble_pin, const char* ver, const char* build_date);

  /// Return whether a physical display driver is attached.
  bool hasDisplay() const { return _display != NULL; }
  /// Clear the current message preview.
  void clearMsgPreview();

  // MeshEventListener
  /// Refresh the UI for a direct message and its sender.
  void onMessageRecv(mesh::Packet *pkt, const ContactInfo &from, uint8_t txt_type, uint32_t sender_timestamp, const char* text) override;
  /// Refresh the UI for a channel message.
  void onChannelMessageRecv(mesh::Packet *pkt, ChannelDetails& channel_details, const char* text) override;
  /// Update the displayed offline message count.
  void onQueueSizeChanged(int offline_queue_size) override;
  /// Update displayed contact details after discovery.
  void onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) override;

  // from AbstractUITask
  /// Schedule a UI update for the given mesh event.
  void notify(UIEventType t = UIEventType::none) override;
  /// Advance UI timers, input handling and scheduled display work.
  void loop() override;

  /// Stop UI feedback and optionally restart the device.
  void shutdown(bool restart = false);
};
