#ifndef TOUCH_GESTURE_H
#define TOUCH_GESTURE_H

#include <cstdint>

#include "runtime_utils.h"
#include "theme.h"
#include "ui_layout.h"

namespace ui {

enum class GestureAction : uint8_t {
  None = 0,
  ToggleViewMode,
  PrevPage,
  ForceRefresh,
  NextPage,
  EnterMaintenance
};

// Pure, host-testable touch gesture tracker that preserves instant press-edge
// response for page navigation and view toggling while supporting a 3-second
// long-press on the middle zone to enter Maintenance Mode (short tap still
// triggers ForceRefresh on release).
class TouchGestureTracker {
 public:
  GestureAction update(
      bool contactActive,
      int x,
      int y,
      uint32_t nowMs,
      int screenWidth = theme::SCREEN_W,
      uint32_t longPressMs = 3000,
      uint32_t cooldownMs = 250) {
    if (!contactActive) {
      bool wasPressed = wasPressed_;
      bool middlePending = middleHoldActive_ && !suppressed_;
      wasPressed_ = false;
      middleHoldActive_ = false;
      suppressed_ = false;

      if (wasPressed && middlePending) {
        hasFired_ = true;
        lastFireMs_ = nowMs;
        return GestureAction::ForceRefresh;
      }
      return GestureAction::None;
    }

    if (!wasPressed_) {
      wasPressed_ = true;
      middleHoldActive_ = false;
      suppressed_ = false;

      if (hasFired_ && !isIntervalElapsed(nowMs, lastFireMs_, cooldownMs)) {
        suppressed_ = true;
        return GestureAction::None;
      }

      TouchAction raw = classifyTouchAction(x, y, screenWidth);
      switch (raw) {
        case TouchAction::ToggleViewMode:
          suppressed_ = true;
          hasFired_ = true;
          lastFireMs_ = nowMs;
          return GestureAction::ToggleViewMode;
        case TouchAction::PrevPage:
          suppressed_ = true;
          hasFired_ = true;
          lastFireMs_ = nowMs;
          return GestureAction::PrevPage;
        case TouchAction::NextPage:
          suppressed_ = true;
          hasFired_ = true;
          lastFireMs_ = nowMs;
          return GestureAction::NextPage;
        case TouchAction::ForceRefresh:
          middleHoldActive_ = true;
          holdStartMs_ = nowMs;
          return GestureAction::None;
        case TouchAction::None:
          suppressed_ = true;
          return GestureAction::None;
      }
    }

    // Ongoing press: check for middle-zone long-press threshold.
    if (!suppressed_ && middleHoldActive_) {
      if (classifyTouchAction(x, y, screenWidth) != TouchAction::ForceRefresh) {
        middleHoldActive_ = false;
        suppressed_ = true;
        return GestureAction::None;
      }
      if (isIntervalElapsed(nowMs, holdStartMs_, longPressMs)) {
        middleHoldActive_ = false;
        suppressed_ = true;
        hasFired_ = true;
        lastFireMs_ = nowMs;
        return GestureAction::EnterMaintenance;
      }
    }

    return GestureAction::None;
  }

  // Call after a blocking screen transition (e.g. EPD refresh or entering/exiting
  // Maintenance Mode) so a still-held finger does not immediately re-trigger.
  void resetAfterBusy(bool stillPressed) {
    wasPressed_ = stillPressed;
    middleHoldActive_ = false;
    suppressed_ = stillPressed;
  }

  bool isMiddleHoldActive() const { return middleHoldActive_ && !suppressed_; }

 private:
  bool wasPressed_ = false;
  bool middleHoldActive_ = false;
  bool suppressed_ = false;
  bool hasFired_ = false;
  uint32_t holdStartMs_ = 0;
  uint32_t lastFireMs_ = 0;
};

}  // namespace ui

#endif  // TOUCH_GESTURE_H
