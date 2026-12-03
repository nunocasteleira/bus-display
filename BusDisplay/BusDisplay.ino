#include <M5Unified.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "credentials.h"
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
const int NUM_PAGES = 2;
int currentPageIndex = 0;

// Update interval (milliseconds)
const unsigned long UPDATE_INTERVAL = 30000;  // 30 seconds
const unsigned long CYCLE_INTERVAL = 15000;   // 15 seconds per page
const unsigned long FULL_REFRESH_INTERVAL = 300000;  // 5 minutes - full refresh to clear ghosting
unsigned long lastUpdate = 0;
unsigned long lastCycle = 0;
unsigned long lastFullRefresh = 0;
int updateCount = 0;

// Data for left and right stops
StopSchedule leftStop = {};
StopSchedule rightStop = {};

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
  M5.Display.setFont(&fonts::lgfxJapanGothic_12);
  M5.Display.setCursor(50, 515);
  const char* updated = leftStop.lastUpdated[0] != '\0' ? leftStop.lastUpdated : "--:--";
  M5.Display.printf("Atualizado: %s", updated);
  
  // WiFi signal strength bars
  int rssi = WiFi.RSSI();
  int bars = 0;
  if (rssi > -55) bars = 4;
  else if (rssi > -65) bars = 3;
  else if (rssi > -75) bars = 2;
  else if (rssi > -85) bars = 1;
  
  // Draw WiFi icon with bars
  int wifiX = 880;
  int wifiY = 515;
  M5.Display.setCursor(wifiX - 30, wifiY);
  M5.Display.print("WiFi");
  
  // Draw signal bars (smaller for split view)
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

bool fetchBusData() {
  bool leftSuccess = fetchBusDataForStop(STOP_PAIRS[currentPageIndex].leftStop, leftStop);
  bool rightSuccess = fetchBusDataForStop(STOP_PAIRS[currentPageIndex].rightStop, rightStop);
  
  return leftSuccess && rightSuccess;
}

void displayBusData(bool forceFullRefresh = false) {
  // Use full refresh every 5 minutes to prevent ghosting
  bool doFullRefresh = forceFullRefresh || (millis() - lastFullRefresh >= FULL_REFRESH_INTERVAL);
  
  if (doFullRefresh) {
    M5.Display.setEpdMode(epd_mode_t::epd_quality);  // High quality full refresh
    lastFullRefresh = millis();
    Serial.println("Full refresh (epd_quality)");
  } else {
    M5.Display.setEpdMode(epd_mode_t::epd_text);  // Text optimized partial refresh
    Serial.println("Partial refresh (epd_text)");
  }
  
  M5.Display.fillScreen(TFT_WHITE);
  drawHeader();
  
  // Left column
  drawStopHeader(STOP_PAIRS[currentPageIndex].leftStop, leftStop.stopName, 0);
  if (leftStop.arrivalCount == 0) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_20);
    M5.Display.setTextColor(TFT_BLACK);
    M5.Display.setCursor(100, 260);
    M5.Display.println("Sem autocarros");
  } else {
    int maxDisplay = min(leftStop.arrivalCount, static_cast<int>(MAX_ARRIVALS));
    int yPosition = 120;
    for (int i = 0; i < maxDisplay; i++) {
      drawBusArrival(leftStop.arrivals[i], yPosition, 0);
      yPosition += 38;
    }
  }
  
  // Right column
  drawStopHeader(STOP_PAIRS[currentPageIndex].rightStop, rightStop.stopName, 480);
  if (rightStop.arrivalCount == 0) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_20);
    M5.Display.setTextColor(TFT_BLACK);
    M5.Display.setCursor(580, 260);
    M5.Display.println("Sem autocarros");
  } else {
    int maxDisplay = min(rightStop.arrivalCount, static_cast<int>(MAX_ARRIVALS));
    int yPosition = 120;
    for (int i = 0; i < maxDisplay; i++) {
      drawBusArrival(rightStop.arrivals[i], yPosition, 480);
      yPosition += 38;
    }
  }
  
  drawFooter();
  M5.Display.display();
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
  
  // Connect to WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {
    delay(500);
    attempts++;
  }
  
  if (WiFi.status() != WL_CONNECTED) {
    displayStatus("WiFi connection failed!", 200);
    return;
  }
  
  Serial.println("WiFi connected!");
  displayStatus("WiFi connected!", 200);
  delay(1000);
  
  // Initial fetch
  displayStatus("Fetching bus data...", 250);
  if (fetchBusData()) {
    Serial.println("Initial data loaded!");
    displayBusData(true);  // Force full refresh on startup
  } else {
    displayStatus("Failed to fetch bus data", 300);
  }
  
  lastUpdate = millis();
  lastFullRefresh = millis();
}

void loop() {
  M5.update();
  
  unsigned long now = millis();
  
  // Touch screen control - divide screen into 3 zones
  auto touch = M5.Touch.getDetail();
  if (touch.wasPressed()) {
    int touchX = touch.x;
    int screenWidth = M5.Display.width();
    
    // Left third: Previous page
    if (touchX < screenWidth / 3) {
      currentPageIndex = (currentPageIndex - 1 + NUM_PAGES) % NUM_PAGES;
      Serial.printf("\n--- Touch: Previous page -> %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      
      if (fetchBusData()) {
        displayBusData();
      }
      lastCycle = now;  // Reset auto-cycle timer
    }
    // Middle third: Force full refresh
    else if (touchX < (screenWidth * 2) / 3) {
      Serial.printf("\n--- Touch: Full refresh page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      
      if (fetchBusData()) {
        displayBusData(true);  // Force full refresh
      }
      lastUpdate = now;  // Reset update timer
      lastCycle = now;   // Reset cycle timer
      lastFullRefresh = now;  // Reset full refresh timer
    }
    // Right third: Next page
    else {
      currentPageIndex = (currentPageIndex + 1) % NUM_PAGES;
      Serial.printf("\n--- Touch: Next page -> %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      
      if (fetchBusData()) {
        displayBusData();
      }
      lastCycle = now;  // Reset auto-cycle timer
    }
  }
  
  // Auto-cycle through pages every 15 seconds
  if (now - lastCycle >= CYCLE_INTERVAL) {
    currentPageIndex = (currentPageIndex + 1) % NUM_PAGES;
    Serial.printf("\n--- Auto-cycle to page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
    
    if (fetchBusData()) {
      displayBusData();
    }
    lastCycle = now;
  }
  
  // Full update of all data every 30 seconds
  if (now - lastUpdate >= UPDATE_INTERVAL) {
    Serial.println("\n--- Full data refresh ---");
    
    if (fetchBusData()) {
      displayBusData();
      lastUpdate = now;
    } else {
      Serial.println("Update failed, will retry next interval");
    }
  }
  
  delay(100);  // Reduced delay for more responsive touch
}
