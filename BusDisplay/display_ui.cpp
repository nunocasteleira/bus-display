#include "display_ui.h"

#include <M5Unified.h>
#include <algorithm>

#include "runtime_utils.h"
#include "text_utils.h"

namespace {

// Named layout constants for 960x540 landscape PaperS3 panel
constexpr int SCREEN_WIDTH = 960;
constexpr int SCREEN_HEIGHT = 540;
constexpr int COLUMN_SPLIT_X = SCREEN_WIDTH / 2;

constexpr int HEADER_TITLE_X = 350;
constexpr int HEADER_TITLE_Y = 20;
constexpr int HEADER_PAGE_X = 820;
constexpr int HEADER_PAGE_Y = 30;
constexpr int HEADER_LINE_Y = 60;
constexpr int HEADER_LINE_MARGIN_X = 40;

constexpr int STOP_HEADER_OFFSET_X = 20;
constexpr int STOP_HEADER_Y = 75;
constexpr int STOP_HEADER_LINE_Y = 102;
constexpr int STOP_HEADER_LINE_END_OFFSET_X = 420;

constexpr int ROW_START_Y = 120;
constexpr int ROW_STEP_Y = 38;
constexpr int ROUTE_BOX_OFFSET_X = 18;
constexpr int ROUTE_TEXT_OFFSET_X = 23;
constexpr int ROUTE_BOX_PAD_W = 10;
constexpr int ROUTE_BOX_H = 30;
constexpr int DEST_GAP_AFTER_ROUTE = 40;
constexpr int DEST_MAX_WIDTH_BUDGET = 250;
constexpr int TIME_OFFSET_X = 380;
constexpr int EMPTY_STATE_OFFSET_X = 100;
constexpr int EMPTY_STATE_Y = 260;

constexpr int FOOTER_Y = 515;
constexpr int FOOTER_UPDATED_X = 50;
constexpr int FOOTER_WIFI_X = 880;
constexpr int FOOTER_WIFI_LABEL_OFFSET_X = 30;
constexpr int FOOTER_WIFI_OFF_LABEL_OFFSET_X = 55;
constexpr int WIFI_BAR_COUNT = 4;
constexpr int WIFI_BAR_WIDTH = 3;
constexpr int WIFI_BAR_STEP_X = 5;
constexpr int WIFI_BAR_HEIGHT_STEP = 3;
constexpr int WIFI_BAR_BOTTOM_OFFSET_Y = 12;

constexpr int BOOT_TITLE_X = 50;
constexpr int BOOT_TITLE_Y = 50;
constexpr int BOOT_STATUS_X = 50;

}  // namespace

void DisplayUI::init() {
  M5.Display.setRotation(1);  // Landscape (960x540)
  M5.Display.setAutoDisplay(false);  // Commit whole frames atomically via display()
  M5.Display.setFont(&fonts::lgfxJapanGothic_24);
  M5.Display.setTextDatum(textdatum_t::top_left);
}

void DisplayUI::showBootScreen() {
  M5.Display.setEpdMode(epd_mode_t::epd_text);
  M5.Display.fillScreen(TFT_WHITE);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setFont(&fonts::lgfxJapanGothic_24);
  M5.Display.setCursor(BOOT_TITLE_X, BOOT_TITLE_Y);
  M5.Display.println("STCP Bus Display");
  M5.Display.display();
}

void DisplayUI::showBootStatus(const char* msg, int y) {
  M5.Display.setFont(&fonts::lgfxJapanGothic_12);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(BOOT_STATUS_X, y);
  M5.Display.println(msg);
  M5.Display.display();
}

void DisplayUI::resetFullRefreshTimer(uint32_t nowMs) {
  lastFullRefreshMs_ = nowMs;
}

void DisplayUI::drawHeader(int pageIndex, int numPages) {
  M5.Display.setFont(&fonts::lgfxJapanGothic_32);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(HEADER_TITLE_X, HEADER_TITLE_Y);
  M5.Display.print("STCP Bus Times");

  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setCursor(HEADER_PAGE_X, HEADER_PAGE_Y);
  M5.Display.printf("Page %d/%d", pageIndex + 1, numPages);

  M5.Display.drawLine(COLUMN_SPLIT_X, HEADER_LINE_Y, COLUMN_SPLIT_X, SCREEN_HEIGHT, TFT_BLACK);
  M5.Display.drawLine(HEADER_LINE_MARGIN_X, HEADER_LINE_Y,
                      SCREEN_WIDTH - HEADER_LINE_MARGIN_X, HEADER_LINE_Y, TFT_BLACK);
}

void DisplayUI::drawStopHeader(const char* stopId, const char* stopName, int xOffset) {
  M5.Display.setFont(&fonts::lgfxJapanGothic_20);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(xOffset + STOP_HEADER_OFFSET_X, STOP_HEADER_Y);
  M5.Display.printf("%s %s", stopId, stopName);
  M5.Display.drawLine(xOffset + STOP_HEADER_OFFSET_X, STOP_HEADER_LINE_Y,
                      xOffset + STOP_HEADER_LINE_END_OFFSET_X, STOP_HEADER_LINE_Y,
                      TFT_LIGHTGREY);
}

void DisplayUI::drawBusArrival(const BusArrival& bus, int y, int xOffset) {
  M5.Display.setFont(&fonts::lgfxJapanGothic_24);
  int routeWidth = static_cast<int>(M5.Display.textWidth(bus.route));
  M5.Display.fillRect(xOffset + ROUTE_BOX_OFFSET_X, y - 2,
                      routeWidth + ROUTE_BOX_PAD_W, ROUTE_BOX_H, TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setCursor(xOffset + ROUTE_TEXT_OFFSET_X, y);
  M5.Display.printf("%s", bus.route);
  M5.Display.setTextColor(TFT_BLACK);

  M5.Display.setFont(&fonts::lgfxJapanGothic_20);
  int destX = xOffset + routeWidth + DEST_GAP_AFTER_ROUTE;
  M5.Display.setCursor(destX, y + 2);

  char dest[sizeof(bus.headsign)];
  int maxWidth = DEST_MAX_WIDTH_BUDGET - routeWidth;
  truncateUtf8ToWidth(
    bus.headsign,
    dest,
    sizeof(dest),
    maxWidth,
    [](const char* text, void*) -> int { return static_cast<int>(M5.Display.textWidth(text)); },
    nullptr
  );
  M5.Display.print(dest);

  M5.Display.setFont(&fonts::lgfxJapanGothic_32);
  M5.Display.setCursor(xOffset + TIME_OFFSET_X, y - 5);
  if (bus.minutes == ARRIVAL_MINUTES_UNKNOWN) {
    M5.Display.print("--");
  } else if (bus.minutes <= 0) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_24);
    M5.Display.print("Agora");
  } else {
    M5.Display.printf("%d", bus.minutes);
    M5.Display.setFont(&fonts::lgfxJapanGothic_12);
    M5.Display.print("m");
  }
}

void DisplayUI::drawStopColumn(const char* stopCode, const StopSlot& slot, int xOffset) {
  drawStopHeader(stopCode, slot.schedule.stopName, xOffset);
  if (!slot.hasData) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_20);
    M5.Display.setTextColor(TFT_BLACK);
    M5.Display.setCursor(xOffset + EMPTY_STATE_OFFSET_X, EMPTY_STATE_Y);
    M5.Display.println(slot.lastFetchFailed ? "Erro ao carregar" : "A aguardar dados...");
  } else if (slot.schedule.arrivalCount == 0) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_20);
    M5.Display.setTextColor(TFT_BLACK);
    M5.Display.setCursor(xOffset + EMPTY_STATE_OFFSET_X, EMPTY_STATE_Y);
    M5.Display.println("Sem autocarros");
  } else {
    int maxDisplay = std::min(slot.schedule.arrivalCount, static_cast<int>(MAX_ARRIVALS));
    int yPosition = ROW_START_Y;
    for (int i = 0; i < maxDisplay; ++i) {
      drawBusArrival(slot.schedule.arrivals[i], yPosition, xOffset);
      yPosition += ROW_STEP_Y;
    }
  }
}

void DisplayUI::drawFooter(const DisplayRenderState& state) {
  const PageData& page = *state.pageData;
  const char* updated = "--:--";
  if (page.left.schedule.lastUpdated[0] != '\0') {
    updated = page.left.schedule.lastUpdated;
  } else if (page.right.schedule.lastUpdated[0] != '\0') {
    updated = page.right.schedule.lastUpdated;
  }

  M5.Display.setFont(&fonts::lgfxJapanGothic_12);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(FOOTER_UPDATED_X, FOOTER_Y);
  M5.Display.printf("Atualizado: %s", updated);

  int bars = rssiToWifiBars(state.wifiConnected, state.wifiConnected ? state.wifiRssi : 0);
  if (state.wifiConnected) {
    M5.Display.setCursor(FOOTER_WIFI_X - FOOTER_WIFI_LABEL_OFFSET_X, FOOTER_Y);
    M5.Display.print("WiFi");
  } else {
    M5.Display.setCursor(FOOTER_WIFI_X - FOOTER_WIFI_OFF_LABEL_OFFSET_X, FOOTER_Y);
    M5.Display.print("WiFi Off");
  }

  for (int i = 0; i < WIFI_BAR_COUNT; ++i) {
    int barHeight = (i + 1) * WIFI_BAR_HEIGHT_STEP;
    int barX = FOOTER_WIFI_X + (i * WIFI_BAR_STEP_X);
    int barY = FOOTER_Y + WIFI_BAR_BOTTOM_OFFSET_Y - barHeight;
    if (i < bars) {
      M5.Display.fillRect(barX, barY, WIFI_BAR_WIDTH, barHeight, TFT_BLACK);
    } else {
      M5.Display.drawRect(barX, barY, WIFI_BAR_WIDTH, barHeight, TFT_BLACK);
    }
  }
}

void DisplayUI::renderPage(const DisplayRenderState& state, bool forceFullRefresh, uint32_t nowMs) {
  bool doFullRefresh =
    forceFullRefresh || isIntervalElapsed(nowMs, lastFullRefreshMs_, FULL_REFRESH_INTERVAL_MS);

  if (doFullRefresh) {
    M5.Display.setEpdMode(epd_mode_t::epd_quality);
    lastFullRefreshMs_ = nowMs;
    Serial.println("Full refresh (epd_quality)");
  } else {
    M5.Display.setEpdMode(epd_mode_t::epd_text);
    Serial.println("Partial refresh (epd_text)");
  }

  M5.Display.fillScreen(TFT_WHITE);
  drawHeader(state.pageIndex, state.numPages);
  drawStopColumn(state.stopPair->leftStop, state.pageData->left, 0);
  drawStopColumn(state.stopPair->rightStop, state.pageData->right, COLUMN_SPLIT_X);
  drawFooter(state);
  M5.Display.display();
}
