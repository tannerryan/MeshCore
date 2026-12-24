#pragma once

#include <stdint.h>

/// Return whether a deadline within half the counter range has arrived.
inline bool uiDeadlineReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

/// Return whether the current tick has passed a nearby deadline.
inline bool uiDeadlinePassed(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) > 0;
}

/// Keep a nonzero nearby deadline pending until it is reached.
inline bool uiDeadlinePending(uint32_t now, uint32_t deadline) {
  return deadline != 0 && !uiDeadlineReached(now, deadline);
}
