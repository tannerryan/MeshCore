#pragma once

#include <helpers/ui/BaseUITask.h>
#include <helpers/CommonCLI.h>

/// Companion or server UI task for the selected role.
class UITask : public BaseUITask {
  unsigned long _next_read;
  int _prevBtnState;
  NodePrefs* _node_prefs;
  char _version_info[32];
  const char* _role_label;
  unsigned long _powering_off_at = 0;
  unsigned long _started_at = 0;
  bool _boot_screen_done = false;

protected:
  /// Render the selected screen and return milliseconds until its next refresh.
  long renderCurrScreen() override;

public:
  /// Bind the board and optional display before beginning this UI role.
  UITask(mesh::MainBoard* board, DisplayDriver* display) : BaseUITask(board, display) { _next_read = 0; }
  /// Initialize this UI task or peripheral before regular loop calls.
  void begin(NodePrefs* node_prefs, const char* build_date, const char* firmware_version, const char* role_lbl);

  /// Advance UI timers, input handling and scheduled display work.
  void loop() override;
};
