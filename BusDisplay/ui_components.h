#ifndef UI_COMPONENTS_H
#define UI_COMPONENTS_H

#include <M5GFX.h>

#include "stcp_parser.h"
#include "ui_layout.h"

namespace ui {

struct TopRailProps {
  int pageIndex;
  int numPages;
  ViewMode viewMode;
  const char* lastUpdated;
  bool isScheduledOnly;
  bool wifiConnected;
  int wifiBars;
  int batteryPercent;   // 0..100, or -1 if unavailable
  bool batteryCharging;
};

struct StopHeaderProps {
  const char* stopCode;
  const char* stopName;
  bool isStaleError;
};

// Stateless declarative component renderers drawing onto any LovyanGFX target
// (PSRAM M5Canvas or M5.Display fallback).
void drawTopRail(LovyanGFX& gfx, Rect rect, const TopRailProps& props);
void drawStopHeader(LovyanGFX& gfx, Rect rect, const StopHeaderProps& props);
void drawRouteBadge(LovyanGFX& gfx, Rect rect, const char* route, RouteBadgeStyle style);
void drawGroupedRow(
    LovyanGFX& gfx,
    Rect rect,
    const GroupedRouteRow& row,
    RouteBadgeStyle badgeStyle,
    bool isHero,
    bool drawDivider);
void drawChronoRow(
    LovyanGFX& gfx,
    Rect rect,
    const BusArrival& arrival,
    RouteBadgeStyle badgeStyle,
    bool isHero,
    bool drawDivider);
void drawEmptyStopState(LovyanGFX& gfx, Rect rect, const char* message);

}  // namespace ui

#endif  // UI_COMPONENTS_H
