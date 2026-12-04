#ifndef DISPLAY_UI_H
#define DISPLAY_UI_H

#include <cstdint>

#include "config.h"
#include "stop_cache.h"

struct DisplayRenderState {
  int pageIndex;
  int numPages;
  const StopPair* stopPair;
  const PageData* pageData;
  bool wifiConnected;
  int wifiRssi;
};

// Encapsulates M5Stack PaperS3 e-ink rendering with named layout constants
// and atomic frame commits (auto-display disabled).
class DisplayUI {
 public:
  void init();
  void showBootScreen();
  void showBootStatus(const char* msg, int y);

  void renderPage(const DisplayRenderState& state, bool forceFullRefresh, uint32_t nowMs);
  void resetFullRefreshTimer(uint32_t nowMs);

 private:
  void drawHeader(int pageIndex, int numPages);
  void drawStopHeader(const char* stopId, const char* stopName, int xOffset);
  void drawBusArrival(const BusArrival& bus, int y, int xOffset);
  void drawStopColumn(const char* stopCode, const StopSlot& slot, int xOffset);
  void drawFooter(const DisplayRenderState& state);

  uint32_t lastFullRefreshMs_ = 0;
};

#endif  // DISPLAY_UI_H
