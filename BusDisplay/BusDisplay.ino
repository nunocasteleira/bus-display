#include <M5Unified.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "credentials.h"
#include "runtime_utils.h"
#include "stcp_parser.h"
#include "text_utils.h"

// STCP API configuration
const char* API_BASE = "https://stcp.pt/api/stops/";

// Stop pairs to display (left and right)
struct StopPair {
  const char* leftStop;
  const char* rightStop;
};

const StopPair STOP_PAIRS[] = {
  {"PPR2", "PPR1"},
  {"STLZ1", "STLZ2"}
};
constexpr int NUM_PAGES = sizeof(STOP_PAIRS) / sizeof(STOP_PAIRS[0]);
int currentPageIndex = 0;

// Update intervals (milliseconds)
const unsigned long UPDATE_INTERVAL = 30000;          // 30 seconds
const unsigned long MAX_RETRY_INTERVAL = 300000;      // 5 minutes max retry backoff
const unsigned long CYCLE_INTERVAL = 15000;           // 15 seconds per page
const unsigned long FULL_REFRESH_INTERVAL = 300000;   // 5 minutes - full refresh to clear ghosting
const unsigned long WIFI_RECONNECT_INTERVAL = 15000;  // 15 seconds between reconnect attempts

unsigned long lastUpdate = 0;
unsigned long lastCycle = 0;
unsigned long lastFullRefresh = 0;
unsigned long lastWifiReconnectAttempt = 0;
unsigned int consecutiveFetchFailures = 0;
bool wifiWasConnected = false;

// Independent state per stop so failures on one stop never overwrite or mix pages
struct StopSlot {
  StopSchedule schedule;
  bool hasData;
  bool lastFetchFailed;
};

struct PageData {
  StopSlot left;
  StopSlot right;
};

PageData pages[NUM_PAGES] = {};

void displayStatus(const char* msg, int y = 250) {
  M5.Display.setFont(&fonts::lgfxJapanGothic_12);
  M5.Display.setCursor(50, y);
  M5.Display.println(msg);
  M5.Display.display();
}

void drawHeader() {
  // Title centered at top
  M5.Display.setFont(&fonts::lgfxJapanGothic_32);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(350, 20);
  M5.Display.print("STCP Bus Times");
  
  // Page indicator
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setCursor(820, 30);
  M5.Display.printf("Page %d/%d", currentPageIndex + 1, NUM_PAGES);
  
  // Draw vertical divider line
  M5.Display.drawLine(480, 60, 480, 540, TFT_BLACK);
  
  // Draw horizontal line below header
  M5.Display.drawLine(40, 60, 920, 60, TFT_BLACK);
}

void drawStopHeader(const char* stopId, const char* stopName, int xOffset) {
  M5.Display.setFont(&fonts::lgfxJapanGothic_20);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(xOffset + 20, 75);
  M5.Display.printf("%s %s", stopId, stopName);
  M5.Display.drawLine(xOffset + 20, 102, xOffset + 420, 102, TFT_LIGHTGREY);
}

void drawBusArrival(const BusArrival& bus, int y, int xOffset) {
  // Route number with black background
  M5.Display.setFont(&fonts::lgfxJapanGothic_24);
  int routeWidth = M5.Display.textWidth(bus.route);
  M5.Display.fillRect(xOffset + 18, y - 2, routeWidth + 10, 30, TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setCursor(xOffset + 23, y);
  M5.Display.printf("%s", bus.route);
  M5.Display.setTextColor(TFT_BLACK);  // Reset to black
  
  // Destination - larger font, truncated on valid UTF-8 boundaries
  M5.Display.setFont(&fonts::lgfxJapanGothic_20);
  int destX = xOffset + routeWidth + 40;
  M5.Display.setCursor(destX, y + 2);
  
  char dest[sizeof(bus.headsign)];
  int maxWidth = 250 - routeWidth;
  truncateUtf8ToWidth(
    bus.headsign,
    dest,
    sizeof(dest),
    maxWidth,
    [](const char* text, void*) -> int { return static_cast<int>(M5.Display.textWidth(text)); },
    nullptr
  );
  M5.Display.print(dest);
  
  // Arrival time (better positioned to use available space)
  M5.Display.setFont(&fonts::lgfxJapanGothic_32);
  M5.Display.setCursor(xOffset + 380, y - 5);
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

void drawFooter() {
  const PageData& page = pages[currentPageIndex];
  const char* updated = "--:--";
  if (page.left.schedule.lastUpdated[0] != '\0') {
    updated = page.left.schedule.lastUpdated;
  } else if (page.right.schedule.lastUpdated[0] != '\0') {
    updated = page.right.schedule.lastUpdated;
  }

  M5.Display.setFont(&fonts::lgfxJapanGothic_12);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(50, 515);
  M5.Display.printf("Atualizado: %s", updated);
  
  // WiFi connection status and signal strength bars
  bool wifiConnected = (WiFi.status() == WL_CONNECTED);
  int bars = rssiToWifiBars(wifiConnected, wifiConnected ? WiFi.RSSI() : 0);
  
  int wifiX = 880;
  int wifiY = 515;
  if (wifiConnected) {
    M5.Display.setCursor(wifiX - 30, wifiY);
    M5.Display.print("WiFi");
  } else {
    M5.Display.setCursor(wifiX - 55, wifiY);
    M5.Display.print("WiFi Off");
  }
  
  // Draw signal bars (empty outlines when disconnected)
  for (int i = 0; i < 4; i++) {
    int barHeight = (i + 1) * 3;
    int barX = wifiX + (i * 5);
    if (i < bars) {
      M5.Display.fillRect(barX, wifiY + 12 - barHeight, 3, barHeight, TFT_BLACK);
    } else {
      M5.Display.drawRect(barX, wifiY + 12 - barHeight, 3, barHeight, TFT_BLACK);
    }
  }
}

bool fetchBusDataForStop(const char* stopCode, StopSchedule& schedule) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected!");
    return false;
  }
  
  HTTPClient http;
  String url = String(API_BASE) + stopCode + "/realtime";
  
  Serial.printf("Fetching: %s\n", url.c_str());
  
  http.begin(url);
  http.setTimeout(10000);  // 10 second timeout
  
  int httpCode = http.GET();
  
  if (httpCode != 200) {
    Serial.printf("HTTP Error: %d\n", httpCode);
    http.end();
    return false;
  }
  
  String payload = http.getString();
  http.end();
  
  Serial.println("Parsing JSON...");
  
  if (!parseStopRealtimeJson(payload.c_str(), payload.length(), schedule)) {
    Serial.println("JSON parse error");
    return false;
  }
  
  Serial.printf("Found %d arrivals for %s\n", schedule.arrivalCount, schedule.stopName);
  
  for (int i = 0; i < schedule.arrivalCount; i++) {
    const BusArrival& bus = schedule.arrivals[i];
    Serial.printf("  %s -> %s in %d min (%s)\n", 
      bus.route,
      bus.headsign,
      bus.minutes,
      bus.status
    );
  }
  
  return true;
}

bool fetchStopSlot(const char* stopCode, StopSlot& slot) {
  if (fetchBusDataForStop(stopCode, slot.schedule)) {
    slot.hasData = true;
    slot.lastFetchFailed = false;
    return true;
  }
  slot.lastFetchFailed = true;
  return false;
}

bool fetchPageData(int pageIndex) {
  PageData& page = pages[pageIndex];
  bool leftSuccess = fetchStopSlot(STOP_PAIRS[pageIndex].leftStop, page.left);
  bool rightSuccess = fetchStopSlot(STOP_PAIRS[pageIndex].rightStop, page.right);

  if (leftSuccess || rightSuccess) {
    consecutiveFetchFailures = 0;
    return true;
  }

  consecutiveFetchFailures++;
  return false;
}

void drawStopColumn(const char* stopCode, const StopSlot& slot, int xOffset) {
  drawStopHeader(stopCode, slot.schedule.stopName, xOffset);
  if (!slot.hasData) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_20);
    M5.Display.setTextColor(TFT_BLACK);
    M5.Display.setCursor(xOffset + 100, 260);
    M5.Display.println(slot.lastFetchFailed ? "Erro ao carregar" : "A aguardar dados...");
  } else if (slot.schedule.arrivalCount == 0) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_20);
    M5.Display.setTextColor(TFT_BLACK);
    M5.Display.setCursor(xOffset + 100, 260);
    M5.Display.println("Sem autocarros");
  } else {
    int maxDisplay = min(slot.schedule.arrivalCount, static_cast<int>(MAX_ARRIVALS));
    int yPosition = 120;
    for (int i = 0; i < maxDisplay; i++) {
      drawBusArrival(slot.schedule.arrivals[i], yPosition, xOffset);
      yPosition += 38;
    }
  }
}

void displayBusData(bool forceFullRefresh = false) {
  // Use full refresh every 5 minutes to prevent ghosting
  unsigned long now = millis();
  bool doFullRefresh = forceFullRefresh ||
                       isIntervalElapsed(now, lastFullRefresh, FULL_REFRESH_INTERVAL);
  
  if (doFullRefresh) {
    M5.Display.setEpdMode(epd_mode_t::epd_quality);  // High quality full refresh
    lastFullRefresh = now;
    Serial.println("Full refresh (epd_quality)");
  } else {
    M5.Display.setEpdMode(epd_mode_t::epd_text);  // Text optimized partial refresh
    Serial.println("Partial refresh (epd_text)");
  }
  
  M5.Display.fillScreen(TFT_WHITE);
  drawHeader();
  
  const PageData& page = pages[currentPageIndex];
  drawStopColumn(STOP_PAIRS[currentPageIndex].leftStop, page.left, 0);
  drawStopColumn(STOP_PAIRS[currentPageIndex].rightStop, page.right, 480);
  
  drawFooter();
  M5.Display.display();
}

void refreshCurrentPage(bool forceFullRefresh, bool alwaysRedraw) {
  bool fetched = false;
  if (WiFi.status() == WL_CONNECTED) {
    fetched = fetchPageData(currentPageIndex);
    if (!fetched) {
      uint32_t nextRetry = computeRetryIntervalMs(
        UPDATE_INTERVAL, consecutiveFetchFailures, MAX_RETRY_INTERVAL
      );
      Serial.printf("Update failed (%u consecutive), next retry in %lu s\n",
                    consecutiveFetchFailures, static_cast<unsigned long>(nextRetry / 1000));
    }
  }
  lastUpdate = millis();

  if (fetched || alwaysRedraw) {
    displayBusData(forceFullRefresh);
  }
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  
  Serial.begin(115200);
  delay(100);
  
  // Set display to landscape orientation (960x540)
  M5.Display.setRotation(1);  // 1 = landscape
  
  // Set font to support Portuguese characters (UTF-8)
  M5.Display.setFont(&fonts::lgfxJapanGothic_24);
  M5.Display.setTextDatum(textdatum_t::top_left);
  
  M5.Display.fillScreen(TFT_WHITE);
  M5.Display.setTextColor(TFT_BLACK);
  
  // Show connecting screen
  M5.Display.setCursor(50, 50);
  M5.Display.println("STCP Bus Display");
  
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  displayStatus("Connecting to WiFi...", 150);
  
  // Connect to WiFi with automatic reconnection enabled
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {
    delay(500);
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    wifiWasConnected = true;
    Serial.println("WiFi connected!");
    displayStatus("WiFi connected!", 200);
    delay(1000);
    
    // Initial fetch (always render layout even if one or both stops fail)
    displayStatus("Fetching bus data...", 250);
    fetchPageData(currentPageIndex);
    displayBusData(true);
  } else {
    wifiWasConnected = false;
    Serial.println("WiFi connection failed at startup, will retry in background");
    displayStatus("WiFi offline - retrying...", 200);
    delay(1000);
    displayBusData(true);
  }
  
  unsigned long now = millis();
  lastUpdate = now;
  lastCycle = now;
  lastFullRefresh = now;
  lastWifiReconnectAttempt = now;
}

void loop() {
  M5.update();
  
  unsigned long now = millis();
  
  // Monitor WiFi state and trigger non-blocking periodic reconnects when offline
  bool wifiConnected = (WiFi.status() == WL_CONNECTED);
  if (!wifiConnected) {
    if (wifiWasConnected) {
      Serial.println("WiFi disconnected!");
      wifiWasConnected = false;
      lastWifiReconnectAttempt = now;
      displayBusData(false);  // Reflect offline state in footer
    }
    if (isIntervalElapsed(now, lastWifiReconnectAttempt, WIFI_RECONNECT_INTERVAL)) {
      Serial.println("Retrying WiFi connection...");
      WiFi.reconnect();
      lastWifiReconnectAttempt = now;
    }
  } else if (!wifiWasConnected) {
    Serial.println("WiFi reconnected!");
    wifiWasConnected = true;
    consecutiveFetchFailures = 0;
    refreshCurrentPage(false, true);
    lastCycle = millis();
    delay(100);
    return;
  }

  uint32_t retryInterval = computeRetryIntervalMs(
    UPDATE_INTERVAL, consecutiveFetchFailures, MAX_RETRY_INTERVAL
  );
  
  // Touch screen control - divide screen into 3 zones
  auto touch = M5.Touch.getDetail();
  if (touch.wasPressed()) {
    int touchX = touch.x;
    int screenWidth = M5.Display.width();
    
    if (touchX < screenWidth / 3) {
      // Left third: Previous page
      currentPageIndex = prevPageIndex(currentPageIndex, NUM_PAGES);
      Serial.printf("\n--- Touch: Previous page -> %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      refreshCurrentPage(false, true);
      lastCycle = millis();
    } else if (touchX < (screenWidth * 2) / 3) {
      // Middle third: Force full refresh and reset retry backoff
      Serial.printf("\n--- Touch: Full refresh page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      consecutiveFetchFailures = 0;
      refreshCurrentPage(true, true);
      lastCycle = millis();
    } else {
      // Right third: Next page
      currentPageIndex = nextPageIndex(currentPageIndex, NUM_PAGES);
      Serial.printf("\n--- Touch: Next page -> %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      refreshCurrentPage(false, true);
      lastCycle = millis();
    }
  } else if (NUM_PAGES > 1 && isIntervalElapsed(now, lastCycle, CYCLE_INTERVAL)) {
    // Auto-cycle through pages every 15 seconds (respects retry backoff when API is failing)
    currentPageIndex = nextPageIndex(currentPageIndex, NUM_PAGES);
    Serial.printf("\n--- Auto-cycle to page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
    
    bool allowFetch = wifiConnected &&
                      (consecutiveFetchFailures == 0 ||
                       isIntervalElapsed(now, lastUpdate, retryInterval));
    if (allowFetch) {
      refreshCurrentPage(false, true);
    } else {
      displayBusData(false);
    }
    lastCycle = millis();
  } else if (wifiConnected && isIntervalElapsed(now, lastUpdate, retryInterval)) {
    // Periodic data refresh (single-page mode or retry after backoff)
    Serial.println("\n--- Periodic data refresh ---");
    refreshCurrentPage(false, false);
  }
  
  delay(100);  // Reduced delay for more responsive touch
}
