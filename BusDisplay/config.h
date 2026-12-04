#ifndef CONFIG_H
#define CONFIG_H

#include <cstdint>

// STCP API configuration
constexpr const char* API_BASE = "https://stcp.pt/api/stops/";
constexpr uint16_t HTTP_TIMEOUT_MS = 10000;

// Stop pairs displayed side by side (left column, right column)
struct StopPair {
  const char* leftStop;
  const char* rightStop;
};

constexpr StopPair STOP_PAIRS[] = {
  {"PPR2", "PPR1"},
  {"STLZ1", "STLZ2"}
};
constexpr int NUM_PAGES = static_cast<int>(sizeof(STOP_PAIRS) / sizeof(STOP_PAIRS[0]));

// Timing intervals (milliseconds)
constexpr uint32_t UPDATE_INTERVAL_MS = 60000;          // 60s per-stop cache TTL & refresh
constexpr uint32_t MAX_RETRY_INTERVAL_MS = 300000;      // 5m max retry backoff on failures
constexpr uint32_t CYCLE_INTERVAL_MS = 30000;           // 30s auto-cycle per page
constexpr uint32_t FULL_REFRESH_INTERVAL_MS = 900000;   // 15m full e-ink refresh to clear ghosting
constexpr int FULL_REFRESH_EVERY_N_PARTIALS = 20;       // Clear ghosting every N partial refreshes
constexpr uint32_t WIFI_RECONNECT_INTERVAL_MS = 15000;  // 15s between non-blocking reconnects
constexpr uint32_t LOOP_POLL_DELAY_MS = 20;             // 20ms (50Hz) keeps GT911 well below 128ms flush threshold

#endif  // CONFIG_H
