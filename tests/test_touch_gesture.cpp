#include <cassert>
#include <cstdio>

#include "touch_gesture.h"

namespace {

void testInstantSideAndToggleTaps() {
  ui::TouchGestureTracker tracker;

  // Left third fires immediately on press, stays silent while held and on release
  assert(tracker.update(true, 100, 300, 1000) == ui::GestureAction::PrevPage);
  assert(tracker.update(true, 100, 300, 1050) == ui::GestureAction::None);
  assert(tracker.update(false, 100, 300, 1100) == ui::GestureAction::None);

  // Right third after cooldown
  assert(tracker.update(true, 850, 300, 1400) == ui::GestureAction::NextPage);
  assert(tracker.update(false, 850, 300, 1450) == ui::GestureAction::None);

  // Top-rail toggle pill fires immediately on press
  assert(tracker.update(true, 600, 20, 1800) == ui::GestureAction::ToggleViewMode);
  assert(tracker.update(false, 600, 20, 1850) == ui::GestureAction::None);

  // Cooldown suppresses accidental double tap within 250ms
  assert(tracker.update(true, 850, 300, 1950) == ui::GestureAction::None);
  assert(tracker.update(false, 850, 300, 1980) == ui::GestureAction::None);
}

void testMiddleShortTapTriggersForceRefreshOnRelease() {
  ui::TouchGestureTracker tracker;

  // Press in middle third: does not fire yet
  assert(tracker.update(true, 480, 300, 1000) == ui::GestureAction::None);
  assert(tracker.isMiddleHoldActive());

  // Held for 2.9s: still waiting
  assert(tracker.update(true, 485, 310, 3900) == ui::GestureAction::None);
  assert(tracker.isMiddleHoldActive());

  // Released before 3s: triggers ForceRefresh
  assert(tracker.update(false, 485, 310, 3950) == ui::GestureAction::ForceRefresh);
  assert(!tracker.isMiddleHoldActive());
}

void testMiddleLongPressTriggersMaintenanceAndSuppressesRelease() {
  ui::TouchGestureTracker tracker;

  assert(tracker.update(true, 480, 300, 5000) == ui::GestureAction::None);
  assert(tracker.update(true, 480, 300, 7999) == ui::GestureAction::None);

  // At 3000ms elapsed: fires EnterMaintenance immediately while finger is still down
  assert(tracker.update(true, 480, 300, 8000) == ui::GestureAction::EnterMaintenance);
  assert(!tracker.isMiddleHoldActive());

  // Staying pressed or lifting afterward must NOT fire ForceRefresh or re-enter
  assert(tracker.update(true, 480, 300, 8500) == ui::GestureAction::None);
  assert(tracker.update(false, 480, 300, 9000) == ui::GestureAction::None);
}

void testSlidingOutOfMiddleCancelsHold() {
  ui::TouchGestureTracker tracker;

  assert(tracker.update(true, 480, 300, 1000) == ui::GestureAction::None);
  assert(tracker.isMiddleHoldActive());

  // Slide into left zone before 3s -> cancels both ForceRefresh and EnterMaintenance
  assert(tracker.update(true, 100, 300, 2000) == ui::GestureAction::None);
  assert(!tracker.isMiddleHoldActive());
  assert(tracker.update(true, 480, 300, 4500) == ui::GestureAction::None);
  assert(tracker.update(false, 480, 300, 4600) == ui::GestureAction::None);
}

void testResetAfterBusySuppressesHeldFinger() {
  ui::TouchGestureTracker tracker;

  assert(tracker.update(true, 480, 300, 1000) == ui::GestureAction::None);
  tracker.resetAfterBusy(true);
  assert(!tracker.isMiddleHoldActive());
  assert(tracker.update(true, 480, 300, 5000) == ui::GestureAction::None);
  assert(tracker.update(false, 480, 300, 5100) == ui::GestureAction::None);

  // Fresh press after lift works normally
  assert(tracker.update(true, 850, 300, 5500) == ui::GestureAction::NextPage);
}

void testWraparoundMillisLongPress() {
  ui::TouchGestureTracker tracker;
  uint32_t start = 0xFFFFF800u;  // 2048ms before 32-bit rollover
  assert(tracker.update(true, 480, 300, start) == ui::GestureAction::None);
  assert(tracker.update(true, 480, 300, start + 2999u) == ui::GestureAction::None);
  assert(tracker.update(true, 480, 300, start + 3000u) == ui::GestureAction::EnterMaintenance);
}

}  // namespace

int main() {
  testInstantSideAndToggleTaps();
  testMiddleShortTapTriggersForceRefreshOnRelease();
  testMiddleLongPressTriggersMaintenanceAndSuppressesRelease();
  testSlidingOutOfMiddleCancelsHold();
  testResetAfterBusySuppressesHeldFinger();
  testWraparoundMillisLongPress();
  std::printf("test_touch_gesture: all assertions passed\n");
  return 0;
}
