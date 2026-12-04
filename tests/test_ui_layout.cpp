#include <cassert>
#include <cstdio>
#include <cstring>

#include "ui_layout.h"

namespace {

BusArrival makeArrival(
    const char* route,
    const char* headsign,
    int minutes,
    float delayMinutes = 0.0f,
    bool hasDelay = false) {
  BusArrival b = {};
  copyUtf8Safe(b.route, sizeof(b.route), route);
  copyUtf8Safe(b.headsign, sizeof(b.headsign), headsign);
  b.minutes = minutes;
  b.delayMinutes = delayMinutes;
  b.hasDelay = hasDelay;
  copyUtf8Safe(b.status, sizeof(b.status), "ON_TIME");
  return b;
}

void testGeometryPrimitives() {
  ui::Rect screen = {0, 0, theme::SCREEN_W, theme::SCREEN_H};
  ui::Rect rail = ui::takeTop(screen, theme::RAIL_H);
  assert(rail.x == 0 && rail.y == 0 && rail.w == 960 && rail.h == theme::RAIL_H);
  assert(screen.y == theme::RAIL_H && screen.h == theme::SCREEN_H - theme::RAIL_H);

  ui::Rect content = ui::inset(
      screen, {theme::CONTENT_TOP - theme::RAIL_H, theme::MARGIN_X, theme::CONTENT_BOTTOM_PAD,
               theme::MARGIN_X});
  ui::Rect left = {};
  ui::Rect right = {};
  ui::splitColumns(content, theme::COLUMN_GUTTER, left, right);

  assert(left.w == right.w);
  assert(left.right() < theme::SPLIT_X);
  assert(right.x > theme::SPLIT_X);
  assert(right.right() <= theme::SCREEN_W - theme::MARGIN_X);

  ui::Rect colBody = left;
  ui::Rect header = ui::takeTop(colBody, theme::STOP_HEADER_H, theme::ROWS_TOP_GAP);
  assert(header.h == theme::STOP_HEADER_H);

  ui::Rect r0 = ui::sliceRow(colBody, 0, theme::MAX_GROUPED_ROWS);
  ui::Rect r4 = ui::sliceRow(colBody, 4, theme::MAX_GROUPED_ROWS);
  assert(r0.h >= 80);
  assert(r4.bottom() <= colBody.bottom());
}

void testTouchClassification() {
  // Inside top-rail toggle hit target (y < TOUCH_RAIL_H)
  assert(ui::classifyTouchAction(600, 18) == ui::TouchAction::ToggleViewMode);
  assert(ui::classifyTouchAction(720, 68) == ui::TouchAction::ToggleViewMode);

  // Top rail outside toggle hit target -> ignored (prevents accidental page flips)
  assert(ui::classifyTouchAction(100, 20) == ui::TouchAction::None);
  assert(ui::classifyTouchAction(880, 50) == ui::TouchAction::None);

  // Body (y >= TOUCH_RAIL_H) 3-zone navigation
  assert(ui::classifyTouchAction(100, theme::TOUCH_RAIL_H) == ui::TouchAction::PrevPage);
  assert(ui::classifyTouchAction(480, 250) == ui::TouchAction::ForceRefresh);
  assert(ui::classifyTouchAction(800, 400) == ui::TouchAction::NextPage);
}

void testRouteBadgeMapCollisionFreeAndConsistent() {
  StopSlot left = {};
  left.hasData = true;
  left.schedule.arrivalCount = 3;
  left.schedule.arrivals[0] = makeArrival("602", "Cordoaria", 2);
  left.schedule.arrivals[1] = makeArrival("508", "Boavista", 8);
  left.schedule.arrivals[2] = makeArrival("301", "Praça", 15);

  StopSlot right = {};
  right.hasData = true;
  right.schedule.arrivalCount = 4;
  right.schedule.arrivals[0] = makeArrival("508", "Cabo do Mundo", 5);
  right.schedule.arrivals[1] = makeArrival("300", "Aliados", 10);
  right.schedule.arrivals[2] = makeArrival("604", "Aeroporto", 18);
  right.schedule.arrivals[3] = makeArrival("701", "Código", 25);

  ui::RouteBadgeMap map = ui::buildRouteBadgeMap(left, right);
  assert(map.count == 6);

  // Sorted order: 300(0), 301(1), 508(2), 602(3), 604(4), 701(0)
  assert(map.styleFor("300") == ui::RouteBadgeStyle::SolidBlack);
  assert(map.styleFor("301") == ui::RouteBadgeStyle::BoldOutline);
  assert(map.styleFor("508") == ui::RouteBadgeStyle::LeftStripe);
  assert(map.styleFor("602") == ui::RouteBadgeStyle::CharcoalFill);
  assert(map.styleFor("604") == ui::RouteBadgeStyle::TintedOutline);
  assert(map.styleFor("701") == ui::RouteBadgeStyle::SolidBlack);

  // Same route gets identical style regardless of which column queries it
  assert(map.styleFor(left.schedule.arrivals[1].route) ==
         map.styleFor(right.schedule.arrivals[0].route));
}

void testGroupedRowsAndBranches() {
  StopSchedule s = {};
  s.arrivalCount = 8;
  s.arrivals[0] = makeArrival("508", "Cabo do Mundo", 21, 4.7f, true);
  s.arrivals[1] = makeArrival("300", "Aliados - H.S.João", 25, 2.4f, true);
  s.arrivals[2] = makeArrival("602", "Aeroporto", 28);
  s.arrivals[3] = makeArrival("508", "Esposade", 35);
  s.arrivals[4] = makeArrival("300", "Aliados - H.S.João", 43);
  s.arrivals[5] = makeArrival("508", "Cabo do Mundo", 54);
  s.arrivals[6] = makeArrival("300", "Aliados - H.S.João", 57);
  s.arrivals[7] = makeArrival("300", "Aliados - H.S.João", 75);  // 3rd follow-up capped at 2

  ui::GroupedRouteRow rows[theme::MAX_GROUPED_ROWS];
  int count = ui::buildGroupedRows(s, rows, theme::MAX_GROUPED_ROWS);
  assert(count == 4);

  // Row 0: 508 -> Cabo do Mundo (21m, follow-up 54m, delay 4.7 -> +5m)
  assert(std::strcmp(rows[0].route, "508") == 0);
  assert(std::strcmp(rows[0].headsign, "Cabo do Mundo") == 0);
  assert(rows[0].primaryMinutes == 21);
  assert(rows[0].delayMinutesRounded == 5);
  assert(rows[0].followUpCount == 1);
  assert(rows[0].followUpMinutes[0] == 54);

  // Row 1: 300 -> Aliados (25m, follow-ups 43m · 57m, delay 2.4 < 3 -> hidden)
  assert(std::strcmp(rows[1].route, "300") == 0);
  assert(rows[1].primaryMinutes == 25);
  assert(rows[1].delayMinutesRounded == 0);
  assert(rows[1].followUpCount == 2);
  assert(rows[1].followUpMinutes[0] == 43);
  assert(rows[1].followUpMinutes[1] == 57);

  char followBuf[32];
  ui::formatFollowUpTimes(rows[1], followBuf, sizeof(followBuf));
  assert(std::strcmp(followBuf, "43m · 57m") == 0);

  // Row 3: 508 -> Esposade kept separate from 508 -> Cabo do Mundo
  assert(std::strcmp(rows[3].route, "508") == 0);
  assert(std::strcmp(rows[3].headsign, "Esposade") == 0);
  assert(rows[3].primaryMinutes == 35);
  assert(rows[3].followUpCount == 0);
}

void testGroupedRowsSortsUnsortedAndUnknownLast() {
  StopSchedule s = {};
  s.arrivalCount = 3;
  s.arrivals[0] = makeArrival("602", "Cordoaria", ARRIVAL_MINUTES_UNKNOWN);
  s.arrivals[1] = makeArrival("508", "Boavista", 12);
  s.arrivals[2] = makeArrival("301", "Praça", 0);

  ui::GroupedRouteRow rows[theme::MAX_GROUPED_ROWS];
  int count = ui::buildGroupedRows(s, rows, theme::MAX_GROUPED_ROWS);
  assert(count == 3);
  assert(rows[0].primaryMinutes == 0);
  assert(rows[1].primaryMinutes == 12);
  assert(rows[2].primaryMinutes == ARRIVAL_MINUTES_UNKNOWN);
}

void testTopRailStatusHelpers() {
  PageData page = {};
  assert(!ui::isPageScheduledOnly(page));
  assert(std::strcmp(ui::resolvePageLastUpdated(page), "--:--") == 0);

  page.left.hasData = true;
  copyUtf8Safe(page.left.schedule.lastUpdated, sizeof(page.left.schedule.lastUpdated), "20:05");
  copyUtf8Safe(page.left.schedule.dataSource, sizeof(page.left.schedule.dataSource), "realtime");
  assert(!ui::isPageScheduledOnly(page));
  assert(std::strcmp(ui::resolvePageLastUpdated(page), "20:05") == 0);

  page.right.hasData = true;
  copyUtf8Safe(page.right.schedule.dataSource, sizeof(page.right.schedule.dataSource), "scheduled");
  assert(ui::isPageScheduledOnly(page));
}

void testDirtyCheckDigestAndRefreshPolicy() {
  PageData page = {};
  page.left.hasData = true;
  copyUtf8Safe(page.left.schedule.stopName, sizeof(page.left.schedule.stopName), "PARQUE DA PRELADA");
  copyUtf8Safe(page.left.schedule.lastUpdated, sizeof(page.left.schedule.lastUpdated), "20:05");
  copyUtf8Safe(page.left.schedule.dataSource, sizeof(page.left.schedule.dataSource), "realtime");
  page.left.schedule.arrivalCount = 1;
  page.left.schedule.arrivals[0] = makeArrival("602", "Cordoaria", 5, 1.0f, true);

  ui::DisplayStateSnapshot base = {
      0, 2, ui::ViewMode::Grouped, "PPR2", "PPR1", &page, true, -58, 85, true};
  uint64_t d0 = ui::computeDisplayDigest(base);

  // RSSI jitter inside the same 3-bar bucket (-58 vs -62) -> identical digest
  ui::DisplayStateSnapshot rssiJitter = base;
  rssiJitter.wifiRssi = -62;
  assert(ui::computeDisplayDigest(rssiJitter) == d0);

  // Sub-threshold delay jitter (1.0m vs 2.5m, both hidden) -> identical digest
  PageData pageDelayHidden = page;
  pageDelayHidden.left.schedule.arrivals[0].delayMinutes = 2.5f;
  ui::DisplayStateSnapshot delayJitter = base;
  delayJitter.pageData = &pageDelayHidden;
  assert(ui::computeDisplayDigest(delayJitter) == d0);

  // RSSI crossing bar boundary (-58 -> -70) -> different digest
  ui::DisplayStateSnapshot rssiDrop = base;
  rssiDrop.wifiRssi = -70;
  assert(ui::computeDisplayDigest(rssiDrop) != d0);

  // View mode toggle -> different digest
  ui::DisplayStateSnapshot toggled = base;
  toggled.viewMode = ui::ViewMode::Chronological;
  assert(ui::computeDisplayDigest(toggled) != d0);

  // Battery change -> different digest
  ui::DisplayStateSnapshot battChange = base;
  battChange.batteryPercent = 84;
  assert(ui::computeDisplayDigest(battChange) != d0);

  // Stale error flag change -> different digest
  PageData pageFailed = page;
  pageFailed.left.lastFetchFailed = true;
  ui::DisplayStateSnapshot staleErr = base;
  staleErr.pageData = &pageFailed;
  assert(ui::computeDisplayDigest(staleErr) != d0);

  // Refresh policy decisions
  assert(ui::decideEpdRefresh(false, 0, d0, false, 0, 10, 1000, 0, 300000) ==
         ui::RefreshAction::Full);
  assert(ui::decideEpdRefresh(true, d0, d0, false, 1, 10, 15000, 0, 300000) ==
         ui::RefreshAction::Skip);
  assert(ui::decideEpdRefresh(true, d0, d0, true, 1, 10, 15000, 0, 300000) ==
         ui::RefreshAction::Full);
  assert(ui::decideEpdRefresh(true, d0, d0 + 1, false, 3, 10, 45000, 0, 300000) ==
         ui::RefreshAction::Partial);
  assert(ui::decideEpdRefresh(true, d0, d0 + 1, false, 10, 10, 45000, 0, 300000) ==
         ui::RefreshAction::Full);
  assert(ui::decideEpdRefresh(true, d0, d0 + 1, false, 2, 10, 300000, 0, 300000) ==
         ui::RefreshAction::Full);
}

}  // namespace

int main() {
  testGeometryPrimitives();
  testTouchClassification();
  testRouteBadgeMapCollisionFreeAndConsistent();
  testGroupedRowsAndBranches();
  testGroupedRowsSortsUnsortedAndUnknownLast();
  testTopRailStatusHelpers();
  testDirtyCheckDigestAndRefreshPolicy();
  std::puts("All ui_layout tests passed.");
  return 0;
}
