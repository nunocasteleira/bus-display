#include "display_ui.h"

#include <M5Unified.h>
#include <algorithm>
#include <cstdio>

#include "runtime_utils.h"
#include "theme.h"
#include "ui_components.h"

namespace {

constexpr int BOOT_TITLE_X = 48;
constexpr int BOOT_TITLE_Y = 56;
constexpr int BOOT_STATUS_X = 48;

void drawBoldCentered(LovyanGFX& gfx, const char* text, int cx, int y) {
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.drawString(text, cx, y);
  gfx.drawString(text, cx + 1, y);
}

}  // namespace

void DisplayUI::init() {
  M5.Display.setRotation(1);         // Landscape (960x540)
  M5.Display.setAutoDisplay(false);  // Commit whole frames atomically via display()
  M5.Display.setTextDatum(textdatum_t::top_left);

  canvas_.setPsram(true);
  canvas_.setColorDepth(lgfx::grayscale_8bit);
  canvasReady_ = (canvas_.createSprite(theme::SCREEN_W, theme::SCREEN_H) != nullptr);
  if (canvasReady_) {
    Serial.println("Offscreen PSRAM M5Canvas initialized (960x540 grayscale_8bit)");
  } else {
    Serial.println("WARNING: PSRAM M5Canvas allocation failed, falling back to direct display");
  }
}

void DisplayUI::showBootScreen() {
  M5.Display.setEpdMode(epd_mode_t::epd_fastest);
  M5.Display.fillScreen(theme::COLOR_BG);
  M5.Display.setTextDatum(textdatum_t::top_left);
  M5.Display.setTextColor(theme::COLOR_INK);
  M5.Display.setFont(&fonts::FreeSansBold18pt7b);
  M5.Display.drawString("STCP Bus Display", BOOT_TITLE_X, BOOT_TITLE_Y);
  M5.Display.fillRect(BOOT_TITLE_X, BOOT_TITLE_Y + 42, 310, 3, theme::COLOR_INK);
  M5.Display.display();
}

void DisplayUI::showBootStatus(const char* msg, int y) {
  M5.Display.setTextDatum(textdatum_t::top_left);
  M5.Display.setFont(&fonts::lgfxJapanGothic_20);
  M5.Display.setTextColor(theme::COLOR_CHARCOAL);
  M5.Display.drawString(msg, BOOT_STATUS_X, y);
  M5.Display.display();
}

void DisplayUI::showNightStandbyScreen(int wakeHour, int wakeMinute, int batteryPercent) {
  LovyanGFX& gfx = canvasReady_ ? static_cast<LovyanGFX&>(canvas_) : static_cast<LovyanGFX&>(M5.Display);
  const int cx = theme::SCREEN_W / 2;

  gfx.fillScreen(theme::COLOR_BG);

  // Minimalist crescent moon icon
  gfx.fillCircle(cx, 152, 28, theme::COLOR_INK);
  gfx.fillCircle(cx + 12, 144, 24, theme::COLOR_BG);

  gfx.setFont(&fonts::lgfxJapanGothic_28);
  gfx.setTextColor(theme::COLOR_INK);
  drawBoldCentered(gfx, "Modo noturno", cx, 224);

  gfx.fillRect(cx - 140, 260, 280, 2, theme::COLOR_RULE);

  char wakeBuf[64];
  std::snprintf(wakeBuf, sizeof(wakeBuf), "Próxima atualização às %02d:%02d", wakeHour, wakeMinute);
  gfx.setFont(&fonts::lgfxJapanGothic_24);
  gfx.setTextColor(theme::COLOR_CHARCOAL);
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.drawString(wakeBuf, cx, 304);

  gfx.setFont(&fonts::lgfxJapanGothic_20);
  gfx.setTextColor(theme::COLOR_MUTED);
  gfx.drawString("Prima o botão lateral para consultar agora", cx, 356);

  if (batteryPercent >= 0) {
    char battBuf[32];
    std::snprintf(battBuf, sizeof(battBuf), "Bateria: %d%%", batteryPercent);
    gfx.setFont(&fonts::FreeSansBold12pt7b);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString(battBuf, cx, 444);
  }

  M5.Display.setEpdMode(epd_mode_t::epd_quality);
  if (canvasReady_) {
    canvas_.pushSprite(&M5.Display, 0, 0);
  }
  M5.Display.display();
  M5.Display.waitDisplay();
  hasRendered_ = false;
}

void DisplayUI::showLowBatteryScreen(int batteryPercent, int batteryMilliVolts) {
  LovyanGFX& gfx = canvasReady_ ? static_cast<LovyanGFX&>(canvas_) : static_cast<LovyanGFX&>(M5.Display);
  const int cx = theme::SCREEN_W / 2;

  gfx.fillScreen(theme::COLOR_BG);

  // Minimalist low-battery glyph
  constexpr int bw = 76;
  constexpr int bh = 40;
  const int bx = cx - bw / 2;
  const int by = 132;
  gfx.drawRect(bx, by, bw, bh, theme::COLOR_INK);
  gfx.drawRect(bx + 1, by + 1, bw - 2, bh - 2, theme::COLOR_INK);
  gfx.drawRect(bx + 2, by + 2, bw - 4, bh - 4, theme::COLOR_INK);
  gfx.fillRect(bx + bw, by + 11, 7, 18, theme::COLOR_INK);
  gfx.fillRect(bx + 6, by + 6, 8, bh - 12, theme::COLOR_INK);

  gfx.setFont(&fonts::lgfxJapanGothic_28);
  gfx.setTextColor(theme::COLOR_INK);
  drawBoldCentered(gfx, "Bateria fraca", cx, 224);

  gfx.fillRect(cx - 140, 260, 280, 2, theme::COLOR_RULE);

  gfx.setFont(&fonts::lgfxJapanGothic_24);
  gfx.setTextColor(theme::COLOR_CHARCOAL);
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.drawString("Ligue o carregador USB-C", cx, 308);

  char detailBuf[48];
  if (batteryPercent >= 0 && batteryMilliVolts > 0) {
    std::snprintf(
        detailBuf, sizeof(detailBuf), "%d.%02d V  (%d%%)",
        batteryMilliVolts / 1000, (batteryMilliVolts % 1000) / 10, batteryPercent);
  } else if (batteryMilliVolts > 0) {
    std::snprintf(
        detailBuf, sizeof(detailBuf), "%d.%02d V",
        batteryMilliVolts / 1000, (batteryMilliVolts % 1000) / 10);
  } else {
    detailBuf[0] = '\0';
  }
  if (detailBuf[0] != '\0') {
    gfx.setFont(&fonts::FreeSansBold12pt7b);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString(detailBuf, cx, 372);
  }

  M5.Display.setEpdMode(epd_mode_t::epd_quality);
  if (canvasReady_) {
    canvas_.pushSprite(&M5.Display, 0, 0);
  }
  M5.Display.display();
  M5.Display.waitDisplay();
  hasRendered_ = false;
}

void DisplayUI::showMaintenanceScreen(
    const MaintenanceStatus& status, int batteryPercent, bool externalPower) {
  LovyanGFX& gfx =
      canvasReady_ ? static_cast<LovyanGFX&>(canvas_) : static_cast<LovyanGFX&>(M5.Display);

  gfx.fillScreen(theme::COLOR_BG);

  // Header band
  gfx.setTextDatum(textdatum_t::middle_left);
  gfx.setFont(&fonts::lgfxJapanGothic_28);
  gfx.setTextColor(theme::COLOR_INK);
  gfx.drawString("Modo de Manutenção", 36, 34);
  gfx.drawString("Modo de Manutenção", 37, 34);

  char metaBuf[96];
  if (batteryPercent >= 0) {
    std::snprintf(
        metaBuf, sizeof(metaBuf), "Partição %s  ·  %s %d%%",
        status.runningPartition[0] != '\0' ? status.runningPartition : "?",
        externalPower ? "USB" : "Bat",
        batteryPercent);
  } else {
    std::snprintf(
        metaBuf, sizeof(metaBuf), "Partição %s  ·  %s",
        status.runningPartition[0] != '\0' ? status.runningPartition : "?",
        externalPower ? "USB" : "Bateria");
  }
  gfx.setTextDatum(textdatum_t::middle_right);
  gfx.setFont(&fonts::lgfxJapanGothic_20);
  gfx.setTextColor(theme::COLOR_MUTED);
  gfx.drawString(metaBuf, theme::SCREEN_W - 36, 34);

  gfx.drawFastHLine(24, 62, theme::SCREEN_W - 48, theme::COLOR_INK);
  gfx.drawFastHLine(24, 63, theme::SCREEN_W - 48, theme::COLOR_INK);

  // Left info column
  constexpr int infoX = 40;
  gfx.setTextDatum(textdatum_t::top_left);

  if (status.isSoftAp) {
    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString("1. Ligue-se à rede Wi-Fi local (AP):", infoX, 88);

    gfx.setFont(&fonts::FreeSansBold18pt7b);
    gfx.setTextColor(theme::COLOR_INK);
    gfx.drawString(status.ssid, infoX, 118);

    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString("Palavra-passe Wi-Fi:", infoX, 174);

    gfx.setFont(&fonts::FreeSansBold18pt7b);
    gfx.setTextColor(theme::COLOR_INK);
    gfx.drawString(status.apPassword, infoX, 204);

    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString("2. Abra no browser:", infoX, 260);

    gfx.setFont(&fonts::FreeSansBold12pt7b);
    gfx.setTextColor(theme::COLOR_INK);
    gfx.drawString(status.url, infoX, 290);
  } else {
    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString("Rede Wi-Fi ligada:", infoX, 92);

    gfx.setFont(&fonts::lgfxJapanGothic_24);
    gfx.setTextColor(theme::COLOR_CHARCOAL);
    gfx.drawString(status.ssid, infoX, 122);

    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString("Abra no telemóvel ou computador:", infoX, 176);

    gfx.setFont(&fonts::FreeSansBold18pt7b);
    gfx.setTextColor(theme::COLOR_INK);
    gfx.drawString(status.url, infoX, 208);

    if (status.mdnsUrl[0] != '\0') {
      gfx.setFont(&fonts::FreeSansBold12pt7b);
      gfx.setTextColor(theme::COLOR_CHARCOAL);
      gfx.drawString(status.mdnsUrl, infoX, 256);
    }
  }

  gfx.drawFastHLine(infoX, 344, 520, theme::COLOR_RULE);

  gfx.setFont(&fonts::lgfxJapanGothic_20);
  gfx.setTextColor(theme::COLOR_CHARCOAL);
  gfx.drawString("• Editar paragens STCP, intervalos e Wi-Fi", infoX, 364);
  gfx.drawString("• Atualizar firmware sem cabo USB (.bin OTA)", infoX, 398);

  // Right column: QR code with 4-module quiet zone for instant phone scan
  constexpr int qrSize = 296;
  constexpr int qrX = 612;
  constexpr int qrY = 92;
  gfx.drawRect(qrX - 3, qrY - 3, qrSize + 6, qrSize + 6, theme::COLOR_INK);
  if (status.qrPayload[0] != '\0') {
    gfx.qrcode(status.qrPayload, qrX, qrY, qrSize, 1, true);
  }

  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.setFont(&fonts::lgfxJapanGothic_20);
  gfx.setTextColor(theme::COLOR_CHARCOAL);
  gfx.drawString(
      status.isSoftAp ? "Ler QR para ligar ao Wi-Fi" : "Ler QR para abrir portal",
      qrX + qrSize / 2,
      qrY + qrSize + 28);

  // Footer
  gfx.drawFastHLine(24, 474, theme::SCREEN_W - 48, theme::COLOR_RULE);
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.setFont(&fonts::lgfxJapanGothic_20);
  gfx.setTextColor(theme::COLOR_MUTED);
  gfx.drawString(
      "Toque no ecrã para sair  ·  Saída automática após 5 min de inatividade",
      theme::SCREEN_W / 2,
      506);

  M5.Display.setEpdMode(epd_mode_t::epd_quality);
  if (canvasReady_) {
    canvas_.pushSprite(&M5.Display, 0, 0);
  }
  M5.Display.display();
  M5.Display.waitDisplay();
  hasRendered_ = false;
}

void DisplayUI::showMaintenanceStatusScreen(const char* title, const char* detail, bool isError) {
  LovyanGFX& gfx =
      canvasReady_ ? static_cast<LovyanGFX&>(canvas_) : static_cast<LovyanGFX&>(M5.Display);
  const int cx = theme::SCREEN_W / 2;

  gfx.fillScreen(theme::COLOR_BG);

  // Subtle status badge frame
  if (isError) {
    gfx.drawRoundRect(cx - 320, 148, 640, 224, 10, theme::COLOR_INK);
    gfx.drawRoundRect(cx - 319, 149, 638, 222, 10, theme::COLOR_INK);
  } else {
    gfx.drawRoundRect(cx - 320, 148, 640, 224, 10, theme::COLOR_RULE);
  }

  gfx.setFont(&fonts::lgfxJapanGothic_28);
  gfx.setTextColor(theme::COLOR_INK);
  drawBoldCentered(gfx, title != nullptr ? title : "Modo de Manutenção", cx, 218);

  gfx.fillRect(cx - 160, 256, 320, 2, theme::COLOR_RULE);

  if (detail != nullptr && detail[0] != '\0') {
    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextColor(theme::COLOR_CHARCOAL);
    gfx.setTextDatum(textdatum_t::middle_center);
    gfx.drawString(detail, cx, 304);
  }

  if (isError) {
    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.setTextDatum(textdatum_t::middle_center);
    gfx.drawString("Pode tentar novamente no browser ou tocar para sair", cx, 428);
  }

  // Use epd_fastest (async scan) so OTA TCP upload is never stalled by a 2.7s wait.
  M5.Display.setEpdMode(epd_mode_t::epd_fastest);
  if (canvasReady_) {
    canvas_.pushSprite(&M5.Display, 0, 0);
  }
  M5.Display.display();
  hasRendered_ = false;
}

void DisplayUI::resetFullRefreshTimer(uint32_t nowMs) {
  lastFullRefreshMs_ = nowMs;
}

void DisplayUI::drawStopColumn(
    LovyanGFX& gfx,
    ui::Rect colRect,
    const char* stopCode,
    const StopSlot& slot,
    ui::ViewMode viewMode,
    const ui::RouteBadgeMap& badges) {
  ui::Rect body = colRect;
  ui::Rect headerRect = ui::takeTop(body, theme::STOP_HEADER_H, theme::ROWS_TOP_GAP);

  ui::StopHeaderProps headerProps = {
      stopCode,
      slot.hasData ? slot.schedule.stopName : "",
      slot.hasData && slot.lastFetchFailed};
  ui::drawStopHeader(gfx, headerRect, headerProps);

  if (!slot.hasData) {
    ui::drawEmptyStopState(
        gfx, body, slot.lastFetchFailed ? "Erro ao carregar" : "A aguardar dados...");
    return;
  }

  if (slot.schedule.arrivalCount <= 0) {
    ui::drawEmptyStopState(gfx, body, "Sem autocarros");
    return;
  }

  if (viewMode == ui::ViewMode::Grouped) {
    ui::GroupedRouteRow rows[theme::MAX_GROUPED_ROWS];
    int count = ui::buildGroupedRows(slot.schedule, rows, theme::MAX_GROUPED_ROWS);
    if (count <= 0) {
      ui::drawEmptyStopState(gfx, body, "Sem autocarros");
      return;
    }
    for (int i = 0; i < count; ++i) {
      ui::Rect rowRect = ui::sliceRow(body, i, theme::MAX_GROUPED_ROWS);
      bool isHero = (i == 0);
      bool drawDivider = (i > 0 && i < count - 1);
      ui::drawGroupedRow(
          gfx, rowRect, rows[i], badges.styleFor(rows[i].route), isHero, drawDivider);
    }
  } else {
    int count = std::min(slot.schedule.arrivalCount, theme::MAX_CHRONO_ROWS);
    for (int i = 0; i < count; ++i) {
      ui::Rect rowRect = ui::sliceRow(body, i, theme::MAX_CHRONO_ROWS);
      const BusArrival& arrival = slot.schedule.arrivals[i];
      bool isHero = (i == 0);
      bool drawDivider = (i > 0 && i < count - 1);
      ui::drawChronoRow(
          gfx, rowRect, arrival, badges.styleFor(arrival.route), isHero, drawDivider);
    }
  }
}

void DisplayUI::composeFrame(LovyanGFX& gfx, const DisplayRenderState& state) {
  gfx.fillScreen(theme::COLOR_BG);

  const PageData& page = *state.pageData;

  ui::Rect screen = {0, 0, theme::SCREEN_W, theme::SCREEN_H};
  ui::Rect railRect = ui::takeTop(screen, theme::RAIL_H);

  ui::TopRailProps railProps = {
      state.pageIndex,
      state.numPages,
      state.viewMode,
      ui::resolvePageLastUpdated(page),
      ui::isPageScheduledOnly(page),
      state.wifiConnected,
      rssiToWifiBars(state.wifiConnected, state.wifiConnected ? state.wifiRssi : 0),
      state.batteryPercent,
      state.batteryCharging};
  ui::drawTopRail(gfx, railRect, railProps);

  // Clean vertical hairline divider stopping cleanly inside the content area
  gfx.drawFastVLine(
      theme::SPLIT_X, theme::DIVIDER_TOP, theme::DIVIDER_BOTTOM - theme::DIVIDER_TOP,
      theme::COLOR_RULE);

  ui::Rect content = ui::inset(
      screen, {theme::CONTENT_TOP - theme::RAIL_H, theme::MARGIN_X, theme::CONTENT_BOTTOM_PAD,
               theme::MARGIN_X});
  ui::Rect leftCol = {};
  ui::Rect rightCol = {};
  ui::splitColumns(content, theme::COLUMN_GUTTER, leftCol, rightCol);

  ui::RouteBadgeMap badges = ui::buildRouteBadgeMap(page.left, page.right);
  drawStopColumn(gfx, leftCol, state.stopPair->leftStop, page.left, state.viewMode, badges);
  drawStopColumn(gfx, rightCol, state.stopPair->rightStop, page.right, state.viewMode, badges);
}

bool DisplayUI::renderPage(const DisplayRenderState& state, bool forceFullRefresh, uint32_t nowMs) {
  ui::DisplayStateSnapshot snapshot = {
      state.pageIndex,
      state.numPages,
      state.viewMode,
      state.stopPair->leftStop,
      state.stopPair->rightStop,
      state.pageData,
      state.wifiConnected,
      state.wifiRssi,
      state.batteryPercent,
      state.batteryCharging};
  uint64_t nextDigest = ui::computeDisplayDigest(snapshot);

  ui::RefreshAction action = ui::decideEpdRefresh(
      hasRendered_,
      lastDigest_,
      nextDigest,
      forceFullRefresh,
      partialRefreshCount_,
      FULL_REFRESH_EVERY_N_PARTIALS,
      nowMs,
      lastFullRefreshMs_,
      FULL_REFRESH_INTERVAL_MS);

  if (action == ui::RefreshAction::Skip) {
    Serial.println("Display unchanged (dirty-check skip)");
    return false;
  }

  if (action == ui::RefreshAction::Full) {
    M5.Display.setEpdMode(epd_mode_t::epd_quality);
    lastFullRefreshMs_ = nowMs;
    partialRefreshCount_ = 0;
    Serial.println("Full refresh (epd_quality)");
  } else {
    M5.Display.setEpdMode(epd_mode_t::epd_fastest);
    partialRefreshCount_++;
    Serial.printf("Fast partial refresh (epd_fastest, %d/%d)\n",
                  partialRefreshCount_, FULL_REFRESH_EVERY_N_PARTIALS);
  }

  if (canvasReady_) {
    composeFrame(canvas_, state);
    canvas_.pushSprite(&M5.Display, 0, 0);
  } else {
    composeFrame(M5.Display, state);
  }
  M5.Display.display();

  lastDigest_ = nextDigest;
  hasRendered_ = true;
  return true;
}
