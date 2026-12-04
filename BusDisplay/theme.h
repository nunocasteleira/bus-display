#ifndef THEME_H
#define THEME_H

#include <cstdint>

namespace theme {

// Compile-time RGB888 -> RGB565 converter so theme tokens work identically
// on ESP32 (M5GFX grayscale/RGB565) and host unit tests without M5GFX headers.
constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// 960x540 landscape M5Stack PaperS3 (4.7" 235 PPI, 16-level grayscale EPD)
constexpr int SCREEN_W = 960;
constexpr int SCREEN_H = 540;
constexpr int SPLIT_X = SCREEN_W / 2;

// Swiss-transit 16-level grayscale palette
constexpr uint16_t COLOR_BG = rgb565(255, 255, 255);        // Pure white paper
constexpr uint16_t COLOR_INK = rgb565(0, 0, 0);             // Deep ink black
constexpr uint16_t COLOR_CHARCOAL = rgb565(64, 64, 64);     // Charcoal badge / active border
constexpr uint16_t COLOR_MUTED = rgb565(56, 56, 56);        // Crisp dark-gray stop codes, follow-ups, delay subtext
constexpr uint16_t COLOR_RULE = rgb565(184, 184, 184);      // Subtle hairlines & dividers
constexpr uint16_t COLOR_HERO_BG = rgb565(238, 238, 238);   // Row 0 tonal highlight surface
constexpr uint16_t COLOR_TINT_BG = rgb565(220, 220, 220);   // Tinted badge surface

// Spacing & structural metrics
constexpr int RAIL_H = 44;
constexpr int TOUCH_RAIL_H = 78;  // Generous vertical hit target for top-rail toggle
constexpr int MARGIN_X = 16;
constexpr int COLUMN_GUTTER = 28;  // 14px each side of center hairline
constexpr int CONTENT_TOP = RAIL_H + 10;
constexpr int CONTENT_BOTTOM_PAD = 8;
constexpr int DIVIDER_TOP = RAIL_H + 12;
constexpr int DIVIDER_BOTTOM = SCREEN_H - 12;

constexpr int STOP_HEADER_H = 44;
constexpr int STOP_HEADER_RULE_H = 4;
constexpr int ROWS_TOP_GAP = 6;

// Top rail toggle pill (visual + generous touch hit rect)
constexpr int TOGGLE_PILL_X = 520;
constexpr int TOGGLE_PILL_Y = 6;
constexpr int TOGGLE_PILL_W = 216;
constexpr int TOGGLE_PILL_H = 32;
constexpr int TOGGLE_LEFT_SEG_W = 126;  // "Por linha"
constexpr int TOGGLE_RIGHT_SEG_W = 90;  // "Ordem"

constexpr int TOGGLE_HIT_X = 504;
constexpr int TOGGLE_HIT_Y = 0;
constexpr int TOGGLE_HIT_W = 252;
constexpr int TOGGLE_HIT_H = TOUCH_RAIL_H;

// Top rail fixed right-hand slots (prevents horizontal jitter)
constexpr int BATTERY_SLOT_X = 766;
constexpr int RAIL_RIGHT_X = SCREEN_W - 16;

// Route rows
constexpr int MAX_GROUPED_ROWS = 5;
constexpr int MAX_CHRONO_ROWS = 6;
constexpr int MAX_FOLLOW_UPS = 2;
constexpr float DELAY_DISPLAY_THRESHOLD_MIN = 3.0f;

// Route badge geometry
constexpr int GROUPED_BADGE_W = 82;
constexpr int GROUPED_BADGE_H = 44;
constexpr int CHRONO_BADGE_W = 76;
constexpr int CHRONO_BADGE_H = 38;
constexpr int BADGE_RADIUS = 6;
constexpr int HERO_RADIUS = 6;

}  // namespace theme

#endif  // THEME_H
