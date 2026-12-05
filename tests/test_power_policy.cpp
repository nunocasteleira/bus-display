#include <cassert>
#include <cstdint>
#include <iostream>

#include "power_policy.h"

namespace {

void testClassifyPowerSource() {
  using power::PowerSource;
  using power::classifyPowerSource;

  // Measured PaperS3 plugged-in GPIO5 ADC ~310mV, both while charging and at 100% done.
  assert(classifyPowerSource(310, true, 150) == PowerSource::Usb);
  assert(classifyPowerSource(310, false, 150) == PowerSource::Usb);
  assert(classifyPowerSource(150, false, 150) == PowerSource::Usb);

  // Charging flag alone still forces USB even if ADC dips.
  assert(classifyPowerSource(0, true, 150) == PowerSource::Usb);

  // Unplugged battery power: GPIO5 below threshold and not charging.
  assert(classifyPowerSource(149, false, 150) == PowerSource::Battery);
  assert(classifyPowerSource(0, false, 150) == PowerSource::Battery);
  assert(classifyPowerSource(-1, false, 150) == PowerSource::Battery);
}

void testValidLocalTimeAndQuietHours() {
  using power::isQuietHours;
  using power::isValidLocalTime;

  assert(!isValidLocalTime(-1, -1, -1));
  assert(!isValidLocalTime(2000, 12, 0));
  assert(!isValidLocalTime(2026, 24, 0));
  assert(!isValidLocalTime(2026, 12, 60));
  assert(isValidLocalTime(2026, 0, 0));
  assert(isValidLocalTime(2026, 23, 59));

  // Same-day quiet window: 01:00..06:00
  assert(!isQuietHours(0, 59, 1, 0, 6, 0));
  assert(isQuietHours(1, 0, 1, 0, 6, 0));
  assert(isQuietHours(3, 30, 1, 0, 6, 0));
  assert(isQuietHours(5, 59, 1, 0, 6, 0));
  assert(!isQuietHours(6, 0, 1, 0, 6, 0));
  assert(!isQuietHours(18, 0, 1, 0, 6, 0));

  // Midnight-crossing quiet window: 23:30..06:00
  assert(!isQuietHours(23, 29, 23, 30, 6, 0));
  assert(isQuietHours(23, 30, 23, 30, 6, 0));
  assert(isQuietHours(0, 0, 23, 30, 6, 0));
  assert(isQuietHours(5, 59, 23, 30, 6, 0));
  assert(!isQuietHours(6, 0, 23, 30, 6, 0));

  // Empty or invalid window
  assert(!isQuietHours(2, 0, 6, 0, 6, 0));
  assert(!isQuietHours(-1, 0, 1, 0, 6, 0));
}

void testActivityGraceTimer() {
  power::ActivityGraceTimer timer;
  assert(!timer.isWithinGrace(1000, 5000));

  timer.restart(1000);
  assert(timer.isWithinGrace(1000, 5000));
  assert(timer.isWithinGrace(5999, 5000));
  assert(!timer.isWithinGrace(6000, 5000));

  // Once expired, stays inactive even if uint32_t millis() wraps all the way around.
  assert(!timer.isWithinGrace(1500, 5000));

  // Wrap-around across UINT32_MAX while active.
  timer.restart(0xFFFFFF00u);
  assert(timer.isWithinGrace(0xFFFFFF80u, 500));
  assert(timer.isWithinGrace(0x00000050u, 500));
  assert(!timer.isWithinGrace(0x00000200u, 500));
}

void testShouldEnterOvernightSleep() {
  using power::PowerSource;
  using power::shouldEnterOvernightSleep;

  // Never sleep on USB
  assert(!shouldEnterOvernightSleep(PowerSource::Usb, true, 2, 0, false, 1, 0, 6, 0));
  // Never sleep if time has not been synced / RTC is invalid
  assert(!shouldEnterOvernightSleep(PowerSource::Battery, false, 2, 0, false, 1, 0, 6, 0));
  // Never sleep while manual wake grace window is active (e.g. checking night bus at 02:30)
  assert(!shouldEnterOvernightSleep(PowerSource::Battery, true, 2, 30, true, 1, 0, 6, 0));
  // Sleep on battery once grace expires inside 01:00..06:00
  assert(shouldEnterOvernightSleep(PowerSource::Battery, true, 2, 30, false, 1, 0, 6, 0));
  // Stay awake at 06:00 wake boundary
  assert(!shouldEnterOvernightSleep(PowerSource::Battery, true, 6, 0, false, 1, 0, 6, 0));
}

void testLowBatteryMonitor() {
  using power::LowBatteryMonitor;
  using power::PowerSource;

  LowBatteryMonitor mon;

  // Single dip does not trigger cutoff
  assert(!mon.recordSample(PowerSource::Battery, 3380, 3400, 3));
  assert(mon.consecutiveLowCount() == 1);
  // Recovery resets counter
  assert(!mon.recordSample(PowerSource::Battery, 3450, 3400, 3));
  assert(mon.consecutiveLowCount() == 0);

  // Invalid ADC reading (<= 0) is ignored without incrementing
  assert(!mon.recordSample(PowerSource::Battery, 0, 3400, 3));
  assert(!mon.recordSample(PowerSource::Battery, -1, 3400, 3));
  assert(mon.consecutiveLowCount() == 0);

  // 3 consecutive low samples on battery triggers cutoff
  assert(!mon.recordSample(PowerSource::Battery, 3400, 3400, 3));
  assert(!mon.recordSample(PowerSource::Battery, 3390, 3400, 3));
  assert(mon.recordSample(PowerSource::Battery, 3380, 3400, 3));
  assert(mon.consecutiveLowCount() == 3);

  // Plugging in USB clears counter immediately
  assert(!mon.recordSample(PowerSource::Usb, 3350, 3400, 3));
  assert(mon.consecutiveLowCount() == 0);
}

void testComputeNextLightSleepMs() {
  using power::PowerSource;
  using power::SleepScheduleInput;
  using power::computeNextLightSleepMs;

  SleepScheduleInput base = {
      PowerSource::Battery,
      false,   // touchAwakeGraceActive
      false,   // touchContactActive
      false,   // fetchBusy
      100000,  // nowMs
      2,       // numPages
      100000,  // lastCycleMs
      30000,   // cycleIntervalMs
      100000,  // lastUpdateMs
      60000,   // refreshIntervalMs
      false,   // wifiRetryNeeded
      100000,  // lastWifiReconnectMs
      15000,   // wifiReconnectIntervalMs
      3000,    // minSleepMs
      60000    // maxSleepMs
  };

  // Fresh cycle & update -> sleep 30s until next auto-cycle
  assert(computeNextLightSleepMs(base) == 30000);

  // USB mode never enters light sleep
  auto usb = base;
  usb.source = PowerSource::Usb;
  assert(computeNextLightSleepMs(usb) == 0);

  // Touch awake grace, active contact, or in-flight Core-0 fetch keeps loop awake
  auto grace = base;
  grace.touchAwakeGraceActive = true;
  assert(computeNextLightSleepMs(grace) == 0);

  auto contact = base;
  contact.touchContactActive = true;
  assert(computeNextLightSleepMs(contact) == 0);

  auto fetching = base;
  fetching.fetchBusy = true;
  assert(computeNextLightSleepMs(fetching) == 0);

  // Single-page setup ignores cycle interval and sleeps until refresh (60s)
  auto singlePage = base;
  singlePage.numPages = 1;
  assert(computeNextLightSleepMs(singlePage) == 60000);

  // Wi-Fi retry pending wakes earlier (15s)
  auto wifiRetry = base;
  wifiRetry.wifiRetryNeeded = true;
  assert(computeNextLightSleepMs(wifiRetry) == 15000);

  // Refresh due sooner than cycle -> wakes for refresh (10s left)
  auto refreshSoon = base;
  refreshSoon.lastUpdateMs = 50000;
  assert(computeNextLightSleepMs(refreshSoon) == 10000);

  // Below minSleepMs (e.g. 2999ms left) -> stay awake instead of stopping Wi-Fi for a tiny sleep
  auto tinyLeft = base;
  tinyLeft.lastCycleMs = 72999;  // 2999ms left
  assert(computeNextLightSleepMs(tinyLeft) == 0);

  // Exact minSleepMs boundary -> eligible for Light Sleep
  auto exactMin = base;
  exactMin.lastCycleMs = 73000;  // 3000ms left
  assert(computeNextLightSleepMs(exactMin) == 3000);

  // Already overdue -> 0
  auto overdue = base;
  overdue.lastCycleMs = 60000;
  assert(computeNextLightSleepMs(overdue) == 0);
}

}  // namespace

int main() {
  testClassifyPowerSource();
  testValidLocalTimeAndQuietHours();
  testActivityGraceTimer();
  testShouldEnterOvernightSleep();
  testLowBatteryMonitor();
  testComputeNextLightSleepMs();
  std::cout << "test_power_policy: all assertions passed\n";
  return 0;
}
