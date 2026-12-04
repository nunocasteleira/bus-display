#ifndef STOP_CACHE_H
#define STOP_CACHE_H

#include <cstdint>

#include "runtime_utils.h"
#include "stcp_parser.h"

// Independent cached state per stop so failures on one stop never discard
// valid data or mix stops across pages.
struct StopSlot {
  StopSchedule schedule;
  bool hasData;
  bool lastFetchFailed;
  uint32_t lastFetchedMs;
};

struct PageData {
  StopSlot left;
  StopSlot right;
};

// Returns true if the stop has never been loaded or its cached data is older
// than `ttlMs`.
inline bool isStopStale(const StopSlot& slot, uint32_t nowMs, uint32_t ttlMs) {
  if (!slot.hasData) {
    return true;
  }
  return isIntervalElapsed(nowMs, slot.lastFetchedMs, ttlMs);
}

inline bool isPageStale(const PageData& page, uint32_t nowMs, uint32_t ttlMs) {
  return isStopStale(page.left, nowMs, ttlMs) || isStopStale(page.right, nowMs, ttlMs);
}

inline bool pageHasCachedData(const PageData& page) {
  return page.left.hasData || page.right.hasData;
}

inline void recordStopSuccess(StopSlot& slot, uint32_t nowMs) {
  slot.hasData = true;
  slot.lastFetchFailed = false;
  slot.lastFetchedMs = nowMs;
}

// Marks the most recent fetch attempt as failed while preserving any
// previously cached schedule and timestamp.
inline void recordStopFailure(StopSlot& slot) {
  slot.lastFetchFailed = true;
}

#endif  // STOP_CACHE_H
