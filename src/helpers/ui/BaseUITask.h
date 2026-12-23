#pragma once

#include <MeshCore.h>
#include <helpers/ui/DisplayDriver.h>
// #include <helpers/ui/UIScreen.h>

/// Timed display task for server-role screens.
class BaseUITask {
protected:
  mesh::MainBoard* _board;
  DisplayDriver* _display;
  unsigned long _next_refresh, _auto_off;

  /// Bind a board and display and start with no scheduled refresh.
  BaseUITask(mesh::MainBoard* board, DisplayDriver* display) : _board(board), _display(display) { _next_refresh = 0; }

  /// Render the selected screen and return milliseconds until its next refresh.
  virtual long renderCurrScreen() = 0;

public:
  /// Advance UI timers, input handling and scheduled display work.
  virtual void loop();
};
