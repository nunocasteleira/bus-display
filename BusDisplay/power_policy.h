#ifndef POWER_POLICY_H
#define POWER_POLICY_H

#include <algorithm>
#include <cstdint>

#include "runtime_utils.h"

namespace power {

enum class PowerSource {
  Usb,
  Battery
};

// Detects external USB power using PaperS3's GPIO5 (USB_DET) ADC millivolts
// combined with charger status (isCharging() alone turns false at 100% charge
// even while USB remains connected).
inline PowerSource classifyPowerSource(
    int usbDetMilliVolts, bool isCharging, int usbThresholdMilliVolts) {
  if (isCharging || usbDetMilliVolts >= usbThresholdMilliVolts) {
    return PowerSource::Usb;
  }
  return PowerSource::Battery;
}

inline bool isValidLocalTime(int year, int hour, int minute) {
  return year >= 2025 && hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

// Returns true when (hour:minute) falls inside [start, end), supporting both
// same-day windows (e.g. 01:00..06:00) and midnight-crossing windows (e.g. 23:30..06:00).
inline bool isQuietHours(
    int hour,
    int minute,
    int startHour,
    int startMinute,
    int endHour,
    int endMinute) {
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
      startHour < 0 || startHour > 23 || startMinute < 0 || startMinute > 59 ||
      endHour < 0 || endHour > 23 || endMinute < 0 || endMinute > 59) {
    return false;
  }

  int nowMin = hour * 60 + minute;
  int startMin = startHour * 60 + startMinute;
  int endMin = endHour * 60 + endMinute;

  if (startMin == endMin) {
    return false;
  }
  if (startMin < endMin) {
    return nowMin >= startMin && nowMin < endMin;
  }
  return nowMin >= startMin || nowMin < endMin;
}

// One-shot grace timer that latches off once elapsed so 32-bit millis()
// rollover after 49.7 days cannot re-activate a spent grace period.
struct ActivityGraceTimer {
  bool active = false;
  uint32_t startMs = 0;

  void restart(uint32_t nowMs) {
    active = true;
    startMs = nowMs;
  }

  void clear() {
    active = false;
  }

  bool isWithinGrace(uint32_t nowMs, uint32_t graceMs) {
    if (!active) {
      return false;
    }
    if (graceMs == 0 || isIntervalElapsed(nowMs, startMs, graceMs)) {
      active = false;
      return false;
    }
    return true;
  }
};

// Returns true when the device should display the night standby screen and
// power off with a BM8563 RTC alarm until quiet hours end.
inline bool shouldEnterOvernightSleep(
    PowerSource source,
    bool timeValid,
    int hour,
    int minute,
    bool wakeGraceActive,
    int startHour,
    int startMinute,
    int endHour,
    int endMinute) {
  if (source != PowerSource::Battery || !timeValid || wakeGraceActive) {
    return false;
  }
  return isQuietHours(hour, minute, startHour, startMinute, endHour, endMinute);
}

// Debounces low-battery ADC readings on battery power so brief Wi-Fi TX
// voltage dips do not trigger premature shutdown.
class LowBatteryMonitor {
 public:
  bool recordSample(PowerSource source, int batteryMilliVolts, int cutoffMilliVolts, int requiredSamples) {
    if (source == PowerSource::Usb) {
      consecutiveLow_ = 0;
      return false;
    }
    if (batteryMilliVolts <= 0) {
      return false;
    }
    if (batteryMilliVolts <= cutoffMilliVolts) {
      consecutiveLow_++;
      int needed = requiredSamples > 0 ? requiredSamples : 1;
      return consecutiveLow_ >= needed;
    }
    consecutiveLow_ = 0;
    return false;
  }

  int consecutiveLowCount() const { return consecutiveLow_; }
  void reset() { consecutiveLow_ = 0; }

 private:
  int consecutiveLow_ = 0;
};

inline uint32_t computeRemainingMs(uint32_t nowMs, uint32_t lastMs, uint32_t intervalMs) {
  uint32_t elapsed = static_cast<uint32_t>(nowMs - lastMs);
  return (elapsed >= intervalMs) ? 0 : (intervalMs - elapsed);
}

struct SleepScheduleInput {
  PowerSource source;
  bool touchAwakeGraceActive;
  bool touchContactActive;
  uint32_t nowMs;
  int numPages;
  uint32_t lastCycleMs;
  uint32_t cycleIntervalMs;
  uint32_t lastUpdateMs;
  uint32_t refreshIntervalMs;
  bool wifiRetryNeeded;
  uint32_t lastWifiReconnectMs;
  uint32_t wifiReconnectIntervalMs;
  uint32_t minSleepMs;
  uint32_t maxSleepMs;
};

// Computes how many milliseconds the ESP32-S3 can enter Light Sleep on battery
// before the next scheduled page cycle, data refresh, or Wi-Fi retry.
// Returns 0 when the device should stay awake in the polling loop.
inline uint32_t computeNextLightSleepMs(const SleepScheduleInput& in) {
  if (in.source != PowerSource::Battery || in.touchAwakeGraceActive || in.touchContactActive) {
    return 0;
  }

  uint32_t nextMs = in.maxSleepMs;
  if (in.numPages > 1) {
    nextMs = std::min(nextMs, computeRemainingMs(in.nowMs, in.lastCycleMs, in.cycleIntervalMs));
  }
  nextMs = std::min(nextMs, computeRemainingMs(in.nowMs, in.lastUpdateMs, in.refreshIntervalMs));
  if (in.wifiRetryNeeded) {
    nextMs = std::min(
        nextMs, computeRemainingMs(in.nowMs, in.lastWifiReconnectMs, in.wifiReconnectIntervalMs));
  }

  if (nextMs < in.minSleepMs) {
    return 0;
  }
  return nextMs;
}

inline bool shouldSuspendWifiForSleep(uint32_t sleepMs, uint32_t minWifiStopSleepMs) {
  return sleepMs >= minWifiStopSleepMs;
}

}  // namespace power

#endif  // POWER_POLICY_H
