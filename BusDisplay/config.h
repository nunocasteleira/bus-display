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

// Core-0 FreeRTOS background fetch worker configuration
constexpr int FETCH_WORKER_CORE = 0;                    // Run HTTPS/TLS on Core 0 alongside Wi-Fi/LwIP
constexpr uint32_t FETCH_WORKER_STACK_BYTES = 10240;    // 10 KB stack for mbedTLS + filtered ArduinoJson
constexpr uint32_t FETCH_WORKER_PRIORITY = 1;           // Same priority as loop(), below Wi-Fi/LwIP tasks
constexpr uint32_t FETCH_WORKER_PARK_TIMEOUT_MS = 22000; // Covers worst-case 2x HTTP_TIMEOUT_MS retry before sleep/shutdown

// Power management & sleep configuration (M5Stack PaperS3)
constexpr uint32_t CPU_FREQ_MHZ = 80;                   // 80 MHz cuts active power draw while keeping WiFi/EPD fast
constexpr int USB_DET_PIN = 5;                          // GPIO5 USB_DET (~310 mV on USB, <150 mV on battery)
constexpr int USB_DET_THRESHOLD_MV = 150;               // ADC threshold (mV) to detect external USB power
constexpr int TOUCH_INT_PIN = 48;                       // GPIO48 GT911 active-low touch interrupt (Light Sleep wake)

constexpr int LOW_BATTERY_CUTOFF_MV = 3400;             // ~5% LiPo cutoff before graceful power-off
constexpr int LOW_BATTERY_CONSECUTIVE_SAMPLES = 3;      // Debounce transient ADC / WiFi TX dips
constexpr uint32_t BATTERY_CHECK_INTERVAL_MS = 10000;   // 10s battery/USB telemetry polling interval

constexpr uint32_t BATTERY_TOUCH_AWAKE_GRACE_MS = 5000; // Stay awake 5s after a touch for instant multi-tap UX
constexpr uint32_t MIN_LIGHT_SLEEP_MS = 3000;           // Stay awake for <3s remainders; every manual Light Sleep stops WiFi
constexpr uint32_t MAX_LIGHT_SLEEP_MS = 60000;          // Cap single light sleep so telemetry stays fresh
constexpr uint32_t WIFI_WAKE_CONNECT_TIMEOUT_MS = 6000; // Timeout when resuming WiFi after light sleep

// Local time & overnight quiet hours (Porto / Europe/Lisbon)
constexpr const char* TIMEZONE_POSIX = "WET0WEST,M3.5.0/1,M10.5.0";
constexpr const char* NTP_SERVER_1 = "pool.ntp.org";
constexpr const char* NTP_SERVER_2 = "time.nist.gov";
constexpr uint32_t NTP_SYNC_INTERVAL_MS = 21600000;     // Re-sync BM8563 RTC every 6 hours

constexpr int QUIET_HOURS_START_HOUR = 1;               // 01:00 overnight power-off on battery
constexpr int QUIET_HOURS_START_MINUTE = 0;
constexpr int QUIET_HOURS_END_HOUR = 6;                 // 06:00 BM8563 RTC alarm wakeup
constexpr int QUIET_HOURS_END_MINUTE = 0;
constexpr uint32_t QUIET_HOURS_WAKE_GRACE_MS = 300000;  // 5m active window if manually woken during quiet hours

// Runtime configuration, microSD import, and On-Demand Maintenance / OTA mode
constexpr int SD_CS_PIN = 47;
constexpr int SD_SCK_PIN = 39;
constexpr int SD_MOSI_PIN = 38;
constexpr int SD_MISO_PIN = 40;
constexpr const char* SD_CONFIG_PATH = "/config.json";

constexpr uint32_t MAINTENANCE_LONG_PRESS_MS = 3000;    // 3s hold on middle zone enters Maintenance Mode
constexpr uint32_t MAINTENANCE_TIMEOUT_MS = 300000;     // 5m inactivity auto-exits Maintenance Mode
constexpr const char* MAINTENANCE_AP_SSID = "BusDisplay-Setup";
constexpr const char* MAINTENANCE_MDNS_HOST = "busdisplay";

#endif  // CONFIG_H
