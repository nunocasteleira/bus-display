#ifndef DISPLAY_UI_H
#define DISPLAY_UI_H

#include <M5GFX.h>
#include <cstdint>

#include "config.h"
#include "maintenance_portal.h"
#include "stop_cache.h"
#include "ui_layout.h"

struct DisplayRenderState {
  int pageIndex;
  int numPages;
  ui::ViewMode viewMode;
  const StopPair* stopPair;
  const PageData* pageData;
  bool wifiConnected;
  int wifiRssi;
  int batteryPercent;
  bool batteryCharging;
};

// Encapsulates M5Stack PaperS3 e-ink rendering using declarative components
// onto an offscreen PSRAM M5Canvas, with dirty-checking and count/time-based
// epd_quality full refreshes.
class DisplayUI {
 public:
  void init();
  void showBootScreen();
  void showBootStatus(const char* msg, int y);
  void showNightStandbyScreen(int wakeHour, int wakeMinute, int batteryPercent);
  void showLowBatteryScreen(int batteryPercent, int batteryMilliVolts);
  void showMaintenanceScreen(
      const MaintenanceStatus& status, int batteryPercent, bool externalPower);
  void showMaintenanceStatusScreen(const char* title, const char* detail, bool isError);

  // Returns true if the e-ink panel was updated, false if skipped by dirty-check.
  bool renderPage(const DisplayRenderState& state, bool forceFullRefresh, uint32_t nowMs);
  void resetFullRefreshTimer(uint32_t nowMs);

 private:
  void composeFrame(LovyanGFX& gfx, const DisplayRenderState& state);
  void drawStopColumn(
      LovyanGFX& gfx,
      ui::Rect colRect,
      const char* stopCode,
      const StopSlot& slot,
      ui::ViewMode viewMode,
      const ui::RouteBadgeMap& badges);

  M5Canvas canvas_;
  bool canvasReady_ = false;
  bool hasRendered_ = false;
  uint64_t lastDigest_ = 0;
  int partialRefreshCount_ = 0;
  uint32_t lastFullRefreshMs_ = 0;
};

#endif  // DISPLAY_UI_H
