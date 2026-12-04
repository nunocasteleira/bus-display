#ifndef UI_LAYOUT_H
#define UI_LAYOUT_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "runtime_utils.h"
#include "stcp_parser.h"
#include "stop_cache.h"
#include "text_utils.h"
#include "theme.h"

namespace ui {

// ---------------------------------------------------------------------------
// Declarative geometry primitives (pure C++, host-testable)
// ---------------------------------------------------------------------------

struct Rect {
  int x;
  int y;
  int w;
  int h;

  constexpr int right() const { return x + w; }
  constexpr int bottom() const { return y + h; }
  constexpr int centerX() const { return x + w / 2; }
  constexpr int centerY() const { return y + h / 2; }

  constexpr bool contains(int px, int py) const {
    return px >= x && px < right() && py >= y && py < bottom();
  }
};

struct EdgeInsets {
  int top;
  int right;
  int bottom;
  int left;

  static constexpr EdgeInsets all(int v) { return {v, v, v, v}; }
  static constexpr EdgeInsets symmetric(int vertical, int horizontal) {
    return {vertical, horizontal, vertical, horizontal};
  }
};

constexpr Rect inset(Rect r, EdgeInsets pad) {
  int nw = r.w - pad.left - pad.right;
  int nh = r.h - pad.top - pad.bottom;
  return {r.x + pad.left, r.y + pad.top, nw > 0 ? nw : 0, nh > 0 ? nh : 0};
}

inline Rect takeTop(Rect& r, int height, int gap = 0) {
  int actual = height < r.h ? height : r.h;
  Rect out = {r.x, r.y, r.w, actual};
  int advance = actual + gap;
  if (advance > r.h) {
    advance = r.h;
  }
  r.y += advance;
  r.h -= advance;
  return out;
}

inline void splitColumns(Rect r, int gutter, Rect& leftOut, Rect& rightOut) {
  int colW = (r.w - gutter) / 2;
  if (colW < 0) {
    colW = 0;
  }
  leftOut = {r.x, r.y, colW, r.h};
  rightOut = {r.x + colW + gutter, r.y, colW, r.h};
}

constexpr Rect sliceRow(Rect container, int index, int totalRows) {
  if (totalRows <= 0) {
    return {container.x, container.y, container.w, 0};
  }
  int rowH = container.h / totalRows;
  return {container.x, container.y + index * rowH, container.w, rowH};
}

// ---------------------------------------------------------------------------
// View mode & touch classification
// ---------------------------------------------------------------------------

enum class ViewMode : uint8_t {
  Grouped = 0,        // "Por linha" (default)
  Chronological = 1   // "Ordem"
};

inline ViewMode toggleViewMode(ViewMode mode) {
  return mode == ViewMode::Grouped ? ViewMode::Chronological : ViewMode::Grouped;
}

enum class TouchAction : uint8_t {
  None = 0,
  ToggleViewMode,
  PrevPage,
  ForceRefresh,
  NextPage
};

constexpr Rect defaultToggleHitRect() {
  return {theme::TOGGLE_HIT_X, theme::TOGGLE_HIT_Y, theme::TOGGLE_HIT_W, theme::TOGGLE_HIT_H};
}

inline TouchAction classifyTouchAction(
    int x,
    int y,
    int screenWidth = theme::SCREEN_W,
    Rect toggleHitRect = defaultToggleHitRect()) {
  if (toggleHitRect.contains(x, y)) {
    return TouchAction::ToggleViewMode;
  }
  if (y < theme::TOUCH_RAIL_H || screenWidth <= 0) {
    return TouchAction::None;
  }
  if (x < screenWidth / 3) {
    return TouchAction::PrevPage;
  }
  if (x < (screenWidth * 2) / 3) {
    return TouchAction::ForceRefresh;
  }
  return TouchAction::NextPage;
}

// ---------------------------------------------------------------------------
// Dynamic collision-free monochrome route badge assignment
// ---------------------------------------------------------------------------

enum class RouteBadgeStyle : uint8_t {
  SolidBlack = 0,     // Black fill, white text
  BoldOutline = 1,    // White fill, thick black border, black text
  LeftStripe = 2,     // Light tint fill, thin border, thick left black bar, black text
  CharcoalFill = 3,   // Dark charcoal fill, white text
  TintedOutline = 4   // Light tint fill, 2px dark border, black text
};

constexpr int NUM_BADGE_STYLES = 5;
constexpr size_t MAX_PAGE_ROUTES = MAX_ARRIVALS * 2;

struct RouteBadgeEntry {
  char route[16];
  RouteBadgeStyle style;
};

struct RouteBadgeMap {
  RouteBadgeEntry entries[MAX_PAGE_ROUTES];
  size_t count;

  RouteBadgeStyle styleFor(const char* route) const {
    if (route == nullptr || route[0] == '\0') {
      return RouteBadgeStyle::SolidBlack;
    }
    for (size_t i = 0; i < count; ++i) {
      if (std::strcmp(entries[i].route, route) == 0) {
        return entries[i].style;
      }
    }
    return RouteBadgeStyle::SolidBlack;
  }
};

inline void collectUniqueRoutes(const StopSlot& slot, RouteBadgeMap& map) {
  if (!slot.hasData) {
    return;
  }
  int count = slot.schedule.arrivalCount;
  if (count > static_cast<int>(MAX_ARRIVALS)) {
    count = static_cast<int>(MAX_ARRIVALS);
  }
  for (int i = 0; i < count; ++i) {
    const char* route = slot.schedule.arrivals[i].route;
    if (route[0] == '\0') {
      continue;
    }
    bool exists = false;
    for (size_t j = 0; j < map.count; ++j) {
      if (std::strcmp(map.entries[j].route, route) == 0) {
        exists = true;
        break;
      }
    }
    if (!exists && map.count < MAX_PAGE_ROUTES) {
      copyUtf8Safe(map.entries[map.count].route, sizeof(map.entries[map.count].route), route);
      map.entries[map.count].style = RouteBadgeStyle::SolidBlack;
      map.count++;
    }
  }
}

inline RouteBadgeMap buildRouteBadgeMap(const StopSlot& left, const StopSlot& right) {
  RouteBadgeMap map = {};
  collectUniqueRoutes(left, map);
  collectUniqueRoutes(right, map);

  // Lexicographic sort guarantees identical, deterministic badge assignment
  // across both columns regardless of arrival order changes.
  std::sort(
      map.entries,
      map.entries + map.count,
      [](const RouteBadgeEntry& a, const RouteBadgeEntry& b) {
        return std::strcmp(a.route, b.route) < 0;
      });

  for (size_t i = 0; i < map.count; ++i) {
    map.entries[i].style = static_cast<RouteBadgeStyle>(i % NUM_BADGE_STYLES);
  }
  return map;
}

// ---------------------------------------------------------------------------
// Grouped-by-Line view model (up to 5 lines per stop, sorted by soonest ETA)
// ---------------------------------------------------------------------------

struct GroupedRouteRow {
  char route[16];
  char headsign[64];
  int primaryMinutes;
  int delayMinutesRounded;  // >= 3 when displayed, 0 otherwise
  int followUpMinutes[theme::MAX_FOLLOW_UPS];
  int followUpCount;
};

inline int computeDisplayedDelayMinutes(const BusArrival& arrival) {
  if (!arrival.hasDelay || arrival.delayMinutes < theme::DELAY_DISPLAY_THRESHOLD_MIN) {
    return 0;
  }
  return static_cast<int>(std::lround(arrival.delayMinutes));
}

inline int sortableMinutes(int minutes) {
  return minutes == ARRIVAL_MINUTES_UNKNOWN ? 999999 : minutes;
}

// Groups arrivals by (route, headsign) so routes serving different branches from
// the same stop (e.g. 508 -> Cabo do Mundo vs 508 -> Esposade) stay distinct,
// while repeated departures for the same route+destination collapse into
// primary + up to 2 follow-up times.
inline int buildGroupedRows(
    const StopSchedule& schedule,
    GroupedRouteRow* outRows,
    int maxRows = theme::MAX_GROUPED_ROWS) {
  if (outRows == nullptr || maxRows <= 0 || schedule.arrivalCount <= 0) {
    return 0;
  }

  int arrivalCount = schedule.arrivalCount;
  if (arrivalCount > static_cast<int>(MAX_ARRIVALS)) {
    arrivalCount = static_cast<int>(MAX_ARRIVALS);
  }

  // Sort arrival indices ascending by minutes (stable for equal ETAs)
  int order[MAX_ARRIVALS];
  for (int i = 0; i < arrivalCount; ++i) {
    order[i] = i;
  }
  std::stable_sort(order, order + arrivalCount, [&](int a, int b) {
    return sortableMinutes(schedule.arrivals[a].minutes) <
           sortableMinutes(schedule.arrivals[b].minutes);
  });

  int groupCount = 0;
  for (int idx = 0; idx < arrivalCount; ++idx) {
    const BusArrival& bus = schedule.arrivals[order[idx]];

    int existing = -1;
    for (int g = 0; g < groupCount; ++g) {
      if (std::strcmp(outRows[g].route, bus.route) == 0 &&
          std::strcmp(outRows[g].headsign, bus.headsign) == 0) {
        existing = g;
        break;
      }
    }

    if (existing >= 0) {
      GroupedRouteRow& row = outRows[existing];
      if (row.followUpCount < theme::MAX_FOLLOW_UPS && bus.minutes != ARRIVAL_MINUTES_UNKNOWN) {
        row.followUpMinutes[row.followUpCount++] = bus.minutes;
      }
    } else if (groupCount < maxRows) {
      GroupedRouteRow& row = outRows[groupCount++];
      row = {};
      copyUtf8Safe(row.route, sizeof(row.route), bus.route);
      copyUtf8Safe(row.headsign, sizeof(row.headsign), bus.headsign);
      row.primaryMinutes = bus.minutes;
      row.delayMinutesRounded = computeDisplayedDelayMinutes(bus);
      row.followUpCount = 0;
    }
  }

  return groupCount;
}

inline void formatFollowUpTimes(const GroupedRouteRow& row, char* out, size_t outSize) {
  if (out == nullptr || outSize == 0) {
    return;
  }
  out[0] = '\0';
  if (row.followUpCount <= 0) {
    return;
  }

  size_t pos = 0;
  for (int i = 0; i < row.followUpCount; ++i) {
    if (i > 0) {
      int sep = std::snprintf(out + pos, outSize - pos, " · ");
      if (sep < 0 || static_cast<size_t>(sep) >= outSize - pos) {
        break;
      }
      pos += static_cast<size_t>(sep);
    }
    int n = 0;
    if (row.followUpMinutes[i] <= 0) {
      n = std::snprintf(out + pos, outSize - pos, "Agora");
    } else {
      n = std::snprintf(out + pos, outSize - pos, "%dm", row.followUpMinutes[i]);
    }
    if (n < 0 || static_cast<size_t>(n) >= outSize - pos) {
      break;
    }
    pos += static_cast<size_t>(n);
  }
}

// ---------------------------------------------------------------------------
// Top-rail status helpers
// ---------------------------------------------------------------------------

inline bool isDataSourceScheduled(const StopSlot& slot) {
  return slot.hasData && slot.schedule.dataSource[0] != '\0' &&
         std::strcmp(slot.schedule.dataSource, "realtime") != 0;
}

inline bool isPageScheduledOnly(const PageData& page) {
  bool leftHas = page.left.hasData;
  bool rightHas = page.right.hasData;
  if (!leftHas && !rightHas) {
    return false;
  }
  bool leftSched = isDataSourceScheduled(page.left);
  bool rightSched = isDataSourceScheduled(page.right);
  return (leftHas && leftSched) || (rightHas && rightSched);
}

inline const char* resolvePageLastUpdated(const PageData& page) {
  if (page.left.hasData && page.left.schedule.lastUpdated[0] != '\0') {
    return page.left.schedule.lastUpdated;
  }
  if (page.right.hasData && page.right.schedule.lastUpdated[0] != '\0') {
    return page.right.schedule.lastUpdated;
  }
  return "--:--";
}

// ---------------------------------------------------------------------------
// Dirty-checking digest & EPD refresh policy
// ---------------------------------------------------------------------------

struct DisplayStateSnapshot {
  int pageIndex;
  int numPages;
  ViewMode viewMode;
  const char* leftStopCode;
  const char* rightStopCode;
  const PageData* pageData;
  bool wifiConnected;
  int wifiRssi;
  int batteryPercent;     // 0..100, or -1 if unavailable
  bool batteryCharging;
};

namespace detail {

constexpr uint64_t FNV_OFFSET_BASIS = 14695981039346656037ULL;
constexpr uint64_t FNV_PRIME = 1099511628211ULL;

inline void hashByte(uint64_t& h, uint8_t b) {
  h ^= b;
  h *= FNV_PRIME;
}

inline void hashInt(uint64_t& h, int32_t v) {
  hashByte(h, static_cast<uint8_t>(v & 0xFF));
  hashByte(h, static_cast<uint8_t>((v >> 8) & 0xFF));
  hashByte(h, static_cast<uint8_t>((v >> 16) & 0xFF));
  hashByte(h, static_cast<uint8_t>((v >> 24) & 0xFF));
}

inline void hashStr(uint64_t& h, const char* s) {
  if (s != nullptr) {
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p != '\0'; ++p) {
      hashByte(h, *p);
    }
  }
  hashByte(h, 0xFF);
}

inline void hashStopSlot(uint64_t& h, const char* stopCode, const StopSlot& slot) {
  hashStr(h, stopCode);
  hashByte(h, slot.hasData ? 1 : 0);
  hashByte(h, slot.lastFetchFailed ? 1 : 0);
  if (!slot.hasData) {
    return;
  }
  hashStr(h, slot.schedule.stopName);
  hashStr(h, slot.schedule.lastUpdated);
  hashStr(h, slot.schedule.dataSource);
  int count = slot.schedule.arrivalCount;
  if (count > static_cast<int>(MAX_ARRIVALS)) {
    count = static_cast<int>(MAX_ARRIVALS);
  }
  hashInt(h, count);
  for (int i = 0; i < count; ++i) {
    const BusArrival& b = slot.schedule.arrivals[i];
    hashStr(h, b.route);
    hashStr(h, b.headsign);
    hashInt(h, b.minutes);
    hashInt(h, computeDisplayedDelayMinutes(b));
  }
}

}  // namespace detail

// Computes a deterministic 64-bit digest over every piece of state that affects
// rendered pixels. Uses quantized WiFi bars (0..4) instead of raw RSSI dBm so
// minor signal jitter never causes unnecessary e-ink refreshes.
inline uint64_t computeDisplayDigest(const DisplayStateSnapshot& s) {
  uint64_t h = detail::FNV_OFFSET_BASIS;
  detail::hashInt(h, s.pageIndex);
  detail::hashInt(h, s.numPages);
  detail::hashByte(h, static_cast<uint8_t>(s.viewMode));
  detail::hashByte(h, s.wifiConnected ? 1 : 0);
  detail::hashInt(h, rssiToWifiBars(s.wifiConnected, s.wifiConnected ? s.wifiRssi : 0));
  detail::hashInt(h, s.batteryPercent);
  detail::hashByte(h, s.batteryCharging ? 1 : 0);
  if (s.pageData != nullptr) {
    detail::hashStopSlot(h, s.leftStopCode, s.pageData->left);
    detail::hashStopSlot(h, s.rightStopCode, s.pageData->right);
  }
  return h;
}

enum class RefreshAction : uint8_t {
  Skip = 0,
  Partial,
  Full
};

inline RefreshAction decideEpdRefresh(
    bool hasRenderedOnce,
    uint64_t previousDigest,
    uint64_t nextDigest,
    bool forceFullRefresh,
    int partialRefreshCount,
    int maxPartialsBeforeFull,
    uint32_t nowMs,
    uint32_t lastFullRefreshMs,
    uint32_t fullRefreshIntervalMs) {
  if (forceFullRefresh || !hasRenderedOnce) {
    return RefreshAction::Full;
  }
  if (previousDigest == nextDigest) {
    return RefreshAction::Skip;
  }
  bool countExceeded = maxPartialsBeforeFull > 0 && partialRefreshCount >= maxPartialsBeforeFull;
  bool timeExceeded = isIntervalElapsed(nowMs, lastFullRefreshMs, fullRefreshIntervalMs);
  if (countExceeded || timeExceeded) {
    return RefreshAction::Full;
  }
  return RefreshAction::Partial;
}

}  // namespace ui

#endif  // UI_LAYOUT_H
