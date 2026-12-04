#include "ui_components.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "text_utils.h"
#include "theme.h"

namespace ui {
namespace {

int measureGfxTextWidth(const char* text, void* ctx) {
  auto* gfx = static_cast<LovyanGFX*>(ctx);
  return static_cast<int>(gfx->textWidth(text));
}

void drawBoldString(LovyanGFX& gfx, const char* text, int x, int y) {
  gfx.drawString(text, x, y);
  gfx.drawString(text, x + 1, y);
}

void drawBatteryIndicator(LovyanGFX& gfx, int x, int centerY, int percent, bool charging) {
  // Optional crisp charging bolt just to the left of the battery body
  if (charging) {
    int bx = x - 13;
    int by = centerY - 7;
    gfx.fillTriangle(bx + 6, by, bx, by + 8, bx + 5, by + 8, theme::COLOR_INK);
    gfx.fillTriangle(bx + 2, by + 14, bx + 8, by + 6, bx + 3, by + 6, theme::COLOR_INK);
  }

  constexpr int bodyW = 26;
  constexpr int bodyH = 14;
  int bodyY = centerY - bodyH / 2;

  gfx.drawRect(x, bodyY, bodyW, bodyH, theme::COLOR_INK);
  gfx.drawRect(x + 1, bodyY + 1, bodyW - 2, bodyH - 2, theme::COLOR_INK);
  gfx.fillRect(x + bodyW, bodyY + 3, 3, 8, theme::COLOR_INK);

  int clamped = percent;
  if (clamped < 0) {
    clamped = 0;
  } else if (clamped > 100) {
    clamped = 100;
  }
  int innerMaxW = bodyW - 6;
  int fillW = (innerMaxW * clamped + 50) / 100;
  if (fillW > 0) {
    gfx.fillRect(x + 3, bodyY + 3, fillW, bodyH - 6, theme::COLOR_INK);
  }

  char pctBuf[8];
  if (percent < 0) {
    std::snprintf(pctBuf, sizeof(pctBuf), "--%%");
  } else {
    std::snprintf(pctBuf, sizeof(pctBuf), "%d%%", clamped);
  }
  gfx.setFont(&fonts::FreeSansBold9pt7b);
  gfx.setTextDatum(textdatum_t::middle_left);
  gfx.setTextColor(theme::COLOR_INK);
  gfx.drawString(pctBuf, x + bodyW + 8, centerY);
}

void drawWifiIndicator(LovyanGFX& gfx, int rightX, int centerY, int bars, bool connected) {
  constexpr int barCount = 4;
  constexpr int barWidth = 4;
  constexpr int barStep = 6;
  int barsStartX = rightX - (barCount * barStep - (barStep - barWidth));
  int baseY = centerY + 8;

  if (!connected) {
    gfx.setFont(&fonts::FreeSansBold9pt7b);
    gfx.setTextDatum(textdatum_t::middle_right);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString("WiFi Off", barsStartX - 6, centerY);
  }

  for (int i = 0; i < barCount; ++i) {
    int barH = 5 + i * 4;
    int barX = barsStartX + i * barStep;
    int barY = baseY - barH;
    if (connected && i < bars) {
      gfx.fillRect(barX, barY, barWidth, barH, theme::COLOR_INK);
    } else {
      gfx.drawRect(barX, barY, barWidth, barH, theme::COLOR_RULE);
    }
  }
}

void drawViewModeToggle(LovyanGFX& gfx, ViewMode mode) {
  constexpr int x = theme::TOGGLE_PILL_X;
  constexpr int y = theme::TOGGLE_PILL_Y;
  constexpr int w = theme::TOGGLE_PILL_W;
  constexpr int h = theme::TOGGLE_PILL_H;
  constexpr int leftW = theme::TOGGLE_LEFT_SEG_W;
  constexpr int rightW = theme::TOGGLE_RIGHT_SEG_W;
  constexpr int r = 5;

  gfx.fillRoundRect(x, y, w, h, r, theme::COLOR_BG);
  gfx.drawRoundRect(x, y, w, h, r, theme::COLOR_CHARCOAL);
  gfx.drawRoundRect(x + 1, y + 1, w - 2, h - 2, r - 1, theme::COLOR_CHARCOAL);

  bool grouped = (mode == ViewMode::Grouped);
  if (grouped) {
    gfx.fillRoundRect(x, y, leftW, h, r, theme::COLOR_INK);
    gfx.fillRect(x + leftW - r, y, r, h, theme::COLOR_INK);
  } else {
    gfx.fillRoundRect(x + leftW, y, rightW, h, r, theme::COLOR_INK);
    gfx.fillRect(x + leftW, y, r, h, theme::COLOR_INK);
  }

  gfx.setFont(&fonts::lgfxJapanGothic_20);
  gfx.setTextDatum(textdatum_t::middle_center);

  gfx.setTextColor(grouped ? theme::COLOR_BG : theme::COLOR_CHARCOAL);
  drawBoldString(gfx, "Por linha", x + leftW / 2, y + h / 2);

  gfx.setTextColor(grouped ? theme::COLOR_CHARCOAL : theme::COLOR_BG);
  drawBoldString(gfx, "Ordem", x + leftW + rightW / 2, y + h / 2);
}

// Draws primary arrival time right-aligned at (rightX, bottomY) using crisp
// FreeSansBold vector-derived fonts and returns total horizontal width consumed
// so destination text never overlaps it.
int drawPrimaryTime(
    LovyanGFX& gfx,
    int minutes,
    int rightX,
    int bottomY,
    const lgfx::IFont* numFont,
    const lgfx::IFont* unitFont,
    const lgfx::IFont* agoraFont) {
  gfx.setTextColor(theme::COLOR_INK);
  gfx.setTextDatum(textdatum_t::bottom_right);

  if (minutes == ARRIVAL_MINUTES_UNKNOWN) {
    gfx.setFont(numFont);
    gfx.drawString("--", rightX, bottomY);
    return static_cast<int>(gfx.textWidth("--"));
  }

  if (minutes <= 0) {
    gfx.setFont(agoraFont);
    gfx.drawString("Agora", rightX, bottomY - 2);
    return static_cast<int>(gfx.textWidth("Agora"));
  }

  char numBuf[12];
  std::snprintf(numBuf, sizeof(numBuf), "%d", minutes);

  gfx.setFont(unitFont);
  int unitW = static_cast<int>(gfx.textWidth("m"));
  gfx.drawString("m", rightX, bottomY - 4);

  gfx.setFont(numFont);
  int numW = static_cast<int>(gfx.textWidth(numBuf));
  gfx.drawString(numBuf, rightX - unitW - 3, bottomY);

  return numW + unitW + 4;
}

}  // namespace

void drawTopRail(LovyanGFX& gfx, Rect rect, const TopRailProps& props) {
  int cy = rect.centerY();

  // Left: live indicator dot + "STCP · HH:MM" (or "Horário")
  bool liveDot = props.wifiConnected && !props.isScheduledOnly;
  if (liveDot) {
    gfx.fillCircle(22, cy, 5, theme::COLOR_INK);
  } else {
    gfx.drawCircle(22, cy, 5, theme::COLOR_INK);
    gfx.drawCircle(22, cy, 4, theme::COLOR_INK);
  }

  const char* updated = (props.lastUpdated != nullptr && props.lastUpdated[0] != '\0')
                            ? props.lastUpdated
                            : "--:--";
  char statusBuf[48];
  if (!props.wifiConnected && std::strcmp(updated, "--:--") == 0) {
    std::snprintf(statusBuf, sizeof(statusBuf), "STCP · Offline");
  } else if (props.isScheduledOnly) {
    std::snprintf(statusBuf, sizeof(statusBuf), "STCP · %s · Horário", updated);
  } else {
    std::snprintf(statusBuf, sizeof(statusBuf), "STCP · %s", updated);
  }

  gfx.setFont(&fonts::lgfxJapanGothic_20);
  gfx.setTextDatum(textdatum_t::middle_left);
  gfx.setTextColor(theme::COLOR_INK);
  drawBoldString(gfx, statusBuf, 36, cy);

  // Center: minimalist page dots
  if (props.numPages > 1) {
    constexpr int dotSpacing = 20;
    int totalW = (props.numPages - 1) * dotSpacing;
    int startX = rect.centerX() - totalW / 2;
    for (int i = 0; i < props.numPages; ++i) {
      int dx = startX + i * dotSpacing;
      if (i == props.pageIndex) {
        gfx.fillCircle(dx, cy, 5, theme::COLOR_INK);
      } else {
        gfx.drawCircle(dx, cy, 5, theme::COLOR_CHARCOAL);
        gfx.drawCircle(dx, cy, 4, theme::COLOR_CHARCOAL);
      }
    }
  }

  // Right-of-center: Por linha / Ordem switch
  drawViewModeToggle(gfx, props.viewMode);

  // Far right: battery + WiFi signal bars
  drawBatteryIndicator(gfx, theme::BATTERY_SLOT_X, cy, props.batteryPercent, props.batteryCharging);
  drawWifiIndicator(gfx, theme::RAIL_RIGHT_X, cy, props.wifiBars, props.wifiConnected);

  // Subtle bottom rail hairline
  gfx.drawFastHLine(rect.x, rect.bottom() - 1, rect.w, theme::COLOR_RULE);
}

void drawStopHeader(LovyanGFX& gfx, Rect rect, const StopHeaderProps& props) {
  int baselineY = rect.bottom() - theme::STOP_HEADER_RULE_H - 6;

  // Monospace stop code right-aligned (bold 12pt)
  char codeBuf[24];
  const char* code = props.stopCode != nullptr ? props.stopCode : "";
  if (props.isStaleError) {
    std::snprintf(codeBuf, sizeof(codeBuf), "%s !", code);
  } else {
    std::snprintf(codeBuf, sizeof(codeBuf), "%s", code);
  }

  gfx.setFont(&fonts::FreeMonoBold12pt7b);
  gfx.setTextDatum(textdatum_t::bottom_right);
  gfx.setTextColor(props.isStaleError ? theme::COLOR_INK : theme::COLOR_MUTED);
  int codeW = static_cast<int>(gfx.textWidth(codeBuf));
  gfx.drawString(codeBuf, rect.right(), baselineY - 2);

  // Bold 28px stop name left-aligned, UTF-8 truncated so it never bleeds past divider
  const char* rawName =
      (props.stopName != nullptr && props.stopName[0] != '\0') ? props.stopName : code;
  char nameBuf[64];
  gfx.setFont(&fonts::lgfxJapanGothic_28);
  int maxNameW = rect.w - codeW - 14;
  if (maxNameW < 40) {
    maxNameW = 40;
  }
  truncateUtf8ToWidth(rawName, nameBuf, sizeof(nameBuf), maxNameW, measureGfxTextWidth, &gfx);

  gfx.setTextDatum(textdatum_t::bottom_left);
  gfx.setTextColor(theme::COLOR_INK);
  drawBoldString(gfx, nameBuf, rect.x, baselineY);

  // Crisp 4px anchor rule beneath the stop header
  gfx.fillRect(
      rect.x, rect.bottom() - theme::STOP_HEADER_RULE_H, rect.w, theme::STOP_HEADER_RULE_H,
      theme::COLOR_INK);
}

void drawRouteBadge(LovyanGFX& gfx, Rect rect, const char* route, RouteBadgeStyle style) {
  const char* label = (route != nullptr && route[0] != '\0') ? route : "?";
  constexpr int r = theme::BADGE_RADIUS;

  uint16_t textColor = theme::COLOR_INK;
  int textOffsetX = 0;

  switch (style) {
    case RouteBadgeStyle::SolidBlack:
      gfx.fillRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_INK);
      textColor = theme::COLOR_BG;
      break;

    case RouteBadgeStyle::BoldOutline:
      gfx.fillRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_BG);
      gfx.drawRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_INK);
      gfx.drawRoundRect(rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2, r > 0 ? r - 1 : 0,
                        theme::COLOR_INK);
      gfx.drawRoundRect(rect.x + 2, rect.y + 2, rect.w - 4, rect.h - 4, r > 1 ? r - 2 : 0,
                        theme::COLOR_INK);
      textColor = theme::COLOR_INK;
      break;

    case RouteBadgeStyle::LeftStripe:
      gfx.fillRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_TINT_BG);
      gfx.fillRect(rect.x + 1, rect.y + 2, 8, rect.h - 4, theme::COLOR_INK);
      gfx.drawRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_INK);
      textColor = theme::COLOR_INK;
      textOffsetX = 4;
      break;

    case RouteBadgeStyle::CharcoalFill:
      gfx.fillRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_CHARCOAL);
      textColor = theme::COLOR_BG;
      break;

    case RouteBadgeStyle::TintedOutline:
      gfx.fillRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_TINT_BG);
      gfx.drawRoundRect(rect.x, rect.y, rect.w, rect.h, r, theme::COLOR_CHARCOAL);
      gfx.drawRoundRect(rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2, r > 0 ? r - 1 : 0,
                        theme::COLOR_CHARCOAL);
      textColor = theme::COLOR_INK;
      break;
  }

  int maxTextW = rect.w - 10 - textOffsetX;
  gfx.setFont(&fonts::FreeSansBold18pt7b);
  if (static_cast<int>(gfx.textWidth(label)) > maxTextW) {
    gfx.setFont(&fonts::FreeSansBold12pt7b);
  }
  if (static_cast<int>(gfx.textWidth(label)) > maxTextW) {
    gfx.setFont(&fonts::FreeSansBold9pt7b);
  }

  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.setTextColor(textColor);
  gfx.drawString(label, rect.centerX() + textOffsetX, rect.centerY() + 1);
}

void drawGroupedRow(
    LovyanGFX& gfx,
    Rect rect,
    const GroupedRouteRow& row,
    RouteBadgeStyle badgeStyle,
    bool isHero,
    bool drawDivider) {
  if (isHero) {
    gfx.fillRoundRect(
        rect.x - 6, rect.y + 3, rect.w + 12, rect.h - 6, theme::HERO_RADIUS, theme::COLOR_HERO_BG);
  }

  // Left: collision-free monochrome route badge
  Rect badgeRect = {
      rect.x,
      rect.y + (rect.h - theme::GROUPED_BADGE_H) / 2,
      theme::GROUPED_BADGE_W,
      theme::GROUPED_BADGE_H};
  drawRouteBadge(gfx, badgeRect, row.route, badgeStyle);

  // Right: giant primary ETA + staggered follow-up times underneath
  int rightX = rect.right();
  bool hasFollowUps = (row.followUpCount > 0);
  int primaryBottomY =
      hasFollowUps ? (rect.y + (isHero ? 52 : 49)) : (rect.centerY() + (isHero ? 19 : 15));

  int primaryW = drawPrimaryTime(
      gfx,
      row.primaryMinutes,
      rightX,
      primaryBottomY,
      isHero ? static_cast<const lgfx::IFont*>(&fonts::FreeSansBold24pt7b)
             : static_cast<const lgfx::IFont*>(&fonts::FreeSansBold18pt7b),
      &fonts::FreeSansBold12pt7b,
      isHero ? static_cast<const lgfx::IFont*>(&fonts::FreeSansBold18pt7b)
             : static_cast<const lgfx::IFont*>(&fonts::FreeSansBold12pt7b));

  int followW = 0;
  if (hasFollowUps) {
    char followBuf[32];
    formatFollowUpTimes(row, followBuf, sizeof(followBuf));
    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextDatum(textdatum_t::top_right);
    gfx.setTextColor(theme::COLOR_MUTED);
    followW = static_cast<int>(gfx.textWidth(followBuf));
    gfx.drawString(followBuf, rightX, rect.y + (isHero ? 57 : 55));
  }

  int timeColW = std::max(primaryW, followW);

  // Middle: large bold destination + quiet muted delay subtext when delay >= 3m
  int destX = badgeRect.right() + 12;
  int maxDestW = rightX - destX - timeColW - 10;
  if (maxDestW < 80) {
    maxDestW = 80;
  }

  char destBuf[sizeof(row.headsign)];
  const lgfx::IFont* destFont =
      isHero ? static_cast<const lgfx::IFont*>(&fonts::lgfxJapanGothic_28)
             : static_cast<const lgfx::IFont*>(&fonts::lgfxJapanGothic_24);
  gfx.setFont(destFont);
  truncateUtf8ToWidth(row.headsign, destBuf, sizeof(destBuf), maxDestW, measureGfxTextWidth, &gfx);

  gfx.setTextColor(theme::COLOR_INK);
  if (row.delayMinutesRounded > 0) {
    gfx.setTextDatum(textdatum_t::top_left);
    drawBoldString(gfx, destBuf, destX, rect.y + (isHero ? 14 : 16));

    char delayBuf[24];
    std::snprintf(delayBuf, sizeof(delayBuf), "+%dm atraso", row.delayMinutesRounded);
    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextDatum(textdatum_t::top_left);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString(delayBuf, destX, rect.y + (isHero ? 48 : 46));
  } else {
    gfx.setTextDatum(textdatum_t::middle_left);
    drawBoldString(gfx, destBuf, destX, rect.centerY());
  }

  if (drawDivider) {
    gfx.drawFastHLine(rect.x, rect.bottom() - 1, rect.w, theme::COLOR_RULE);
  }
}

void drawChronoRow(
    LovyanGFX& gfx,
    Rect rect,
    const BusArrival& arrival,
    RouteBadgeStyle badgeStyle,
    bool isHero,
    bool drawDivider) {
  if (isHero) {
    gfx.fillRoundRect(
        rect.x - 6, rect.y + 2, rect.w + 12, rect.h - 4, theme::HERO_RADIUS, theme::COLOR_HERO_BG);
  }

  Rect badgeRect = {
      rect.x,
      rect.y + (rect.h - theme::CHRONO_BADGE_H) / 2,
      theme::CHRONO_BADGE_W,
      theme::CHRONO_BADGE_H};
  drawRouteBadge(gfx, badgeRect, arrival.route, badgeStyle);

  int rightX = rect.right();
  int timeW = drawPrimaryTime(
      gfx,
      arrival.minutes,
      rightX,
      rect.centerY() + (isHero ? 18 : 14),
      isHero ? static_cast<const lgfx::IFont*>(&fonts::FreeSansBold24pt7b)
             : static_cast<const lgfx::IFont*>(&fonts::FreeSansBold18pt7b),
      &fonts::FreeSansBold12pt7b,
      isHero ? static_cast<const lgfx::IFont*>(&fonts::FreeSansBold18pt7b)
             : static_cast<const lgfx::IFont*>(&fonts::FreeSansBold12pt7b));

  int destX = badgeRect.right() + 12;
  int maxDestW = rightX - destX - timeW - 10;
  if (maxDestW < 80) {
    maxDestW = 80;
  }

  char destBuf[sizeof(arrival.headsign)];
  gfx.setFont(&fonts::lgfxJapanGothic_24);
  truncateUtf8ToWidth(
      arrival.headsign, destBuf, sizeof(destBuf), maxDestW, measureGfxTextWidth, &gfx);

  int delayMin = computeDisplayedDelayMinutes(arrival);
  gfx.setTextColor(theme::COLOR_INK);
  if (delayMin > 0) {
    gfx.setTextDatum(textdatum_t::top_left);
    drawBoldString(gfx, destBuf, destX, rect.y + 10);

    char delayBuf[24];
    std::snprintf(delayBuf, sizeof(delayBuf), "+%dm atraso", delayMin);
    gfx.setFont(&fonts::lgfxJapanGothic_20);
    gfx.setTextDatum(textdatum_t::top_left);
    gfx.setTextColor(theme::COLOR_MUTED);
    gfx.drawString(delayBuf, destX, rect.y + 40);
  } else {
    gfx.setTextDatum(textdatum_t::middle_left);
    drawBoldString(gfx, destBuf, destX, rect.centerY());
  }

  if (drawDivider) {
    gfx.drawFastHLine(rect.x, rect.bottom() - 1, rect.w, theme::COLOR_RULE);
  }
}

void drawEmptyStopState(LovyanGFX& gfx, Rect rect, const char* message) {
  gfx.setFont(&fonts::lgfxJapanGothic_24);
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.setTextColor(theme::COLOR_MUTED);
  drawBoldString(gfx, message, rect.centerX(), rect.centerY());
}

}  // namespace ui
