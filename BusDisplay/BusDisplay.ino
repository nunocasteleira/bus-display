#include <M5Unified.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "credentials.h"

// STCP API configuration
const char* API_BASE = "https://stcp.pt/api/stops/";

// Multiple stops to monitor
const char* STOPS[] = {"STLZ1", "PPR2", "AAL2", "TRD1"};
const int NUM_STOPS = 4;
int currentStopIndex = 0;

// Update interval (milliseconds)
const unsigned long UPDATE_INTERVAL = 30000;  // 30 seconds
const unsigned long CYCLE_INTERVAL = 15000;   // 15 seconds per stop
const unsigned long FULL_REFRESH_INTERVAL = 300000;  // 5 minutes - full refresh to clear ghosting
unsigned long lastUpdate = 0;
unsigned long lastCycle = 0;
unsigned long lastFullRefresh = 0;
int updateCount = 0;

struct BusArrival {
  String route;
  String headsign;
  int minutes;
  String status;
  String color;
};

BusArrival arrivals[10];
int arrivalCount = 0;
String stopName = "";
String lastUpdated = "";

void displayStatus(const char* msg, int y = 250) {
  M5.Display.setFont(&fonts::lgfxJapanGothic_12);
  M5.Display.setCursor(50, y);
  M5.Display.println(msg);
  M5.Display.display();
}

void drawHeader() {
  // Title with stop name on same line
  M5.Display.setFont(&fonts::lgfxJapanGothic_32);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(50, 30);
  M5.Display.printf("STCP - %s", stopName.c_str());
  
  // Stop indicator (show which stop we're viewing)
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setCursor(750, 40);
  M5.Display.printf("Stop %d/%d", currentStopIndex + 1, NUM_STOPS);
  
  // Draw separator line
  M5.Display.drawLine(40, 75, 920, 75, TFT_BLACK);
}

void drawBusArrival(int index, int y) {
  if (index >= arrivalCount) return;
  
  BusArrival& bus = arrivals[index];
  
  // Route number with black background
  M5.Display.setFont(&fonts::lgfxJapanGothic_32);
  int routeWidth = M5.Display.textWidth(bus.route.c_str());
  M5.Display.fillRect(45, y - 2, routeWidth + 10, 38, TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setCursor(50, y);
  M5.Display.printf("%s", bus.route.c_str());
  M5.Display.setTextColor(TFT_BLACK);  // Reset to black
  
  // Destination
  M5.Display.setFont(&fonts::lgfxJapanGothic_24);
  M5.Display.setCursor(routeWidth + 70, y + 5);
  M5.Display.printf("%s", bus.headsign.c_str());
  
  // Arrival time (right aligned) - smaller "min" text
  M5.Display.setFont(&fonts::lgfxJapanGothic_40);
  M5.Display.setCursor(700, y);
  if (bus.minutes == 0) {
    M5.Display.print("Agora");
  } else {
    M5.Display.printf("%d", bus.minutes);
    M5.Display.setFont(&fonts::lgfxJapanGothic_16);
    M5.Display.print(" min");
  }
  
  // Separator line
  if (index < arrivalCount - 1) {
    M5.Display.drawLine(40, y + 45, 920, y + 45, TFT_LIGHTGREY);
  }
}

void drawFooter() {
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setCursor(50, 505);
  M5.Display.printf("Atualizado: %s", lastUpdated.c_str());
  
  // WiFi signal strength bars
  int rssi = WiFi.RSSI();
  int bars = 0;
  if (rssi > -55) bars = 4;
  else if (rssi > -65) bars = 3;
  else if (rssi > -75) bars = 2;
  else if (rssi > -85) bars = 1;
  
  // Draw WiFi icon with bars
  int wifiX = 850;
  int wifiY = 505;
  M5.Display.setCursor(wifiX - 40, wifiY);
  M5.Display.print("WiFi:");
  
  // Draw signal bars
  for (int i = 0; i < 4; i++) {
    int barHeight = (i + 1) * 4;
    int barX = wifiX + (i * 7);
    if (i < bars) {
      M5.Display.fillRect(barX, wifiY + 16 - barHeight, 5, barHeight, TFT_BLACK);
    } else {
      M5.Display.drawRect(barX, wifiY + 16 - barHeight, 5, barHeight, TFT_BLACK);
    }
  }
}

bool fetchBusData() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected!");
    return false;
  }
  
  HTTPClient http;
  String url = String(API_BASE) + STOPS[currentStopIndex] + "/realtime";
  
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
  
  // Parse JSON
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, payload);
  
  if (error) {
    Serial.printf("JSON parse error: %s\n", error.c_str());
    return false;
  }
  
  // Extract data
  stopName = doc["stop_name"].as<String>();
  lastUpdated = doc["last_updated"].as<String>();
  
  // Extract time portion (HH:MM)
  if (lastUpdated.length() > 10) {
    int timeStart = lastUpdated.indexOf('T') + 1;
    lastUpdated = lastUpdated.substring(timeStart, timeStart + 5);
  }
  
  JsonArray arrivalsArray = doc["arrivals"].as<JsonArray>();
  arrivalCount = min((int)arrivalsArray.size(), 10);
  
  Serial.printf("Found %d arrivals for %s\n", arrivalCount, stopName.c_str());
  
  int i = 0;
  for (JsonObject arrival : arrivalsArray) {
    if (i >= 10) break;
    
    arrivals[i].route = arrival["route_short_name"].as<String>();
    arrivals[i].headsign = arrival["trip_headsign"].as<String>();
    arrivals[i].minutes = arrival["arrival_minutes"].as<int>();
    arrivals[i].status = arrival["status"].as<String>();
    arrivals[i].color = arrival["route_color"].as<String>();
    
    Serial.printf("  %s -> %s in %d min (%s)\n", 
      arrivals[i].route.c_str(),
      arrivals[i].headsign.c_str(),
      arrivals[i].minutes,
      arrivals[i].status.c_str()
    );
    
    i++;
  }
  
  return true;
}

void displayBusData(bool forceFullRefresh = false) {
  // Use full refresh every 5 minutes to prevent ghosting
  bool doFullRefresh = forceFullRefresh || (millis() - lastFullRefresh >= FULL_REFRESH_INTERVAL);
  
  if (doFullRefresh) {
    M5.Display.setEpdMode(epd_mode_t::epd_quality);  // High quality full refresh
    M5.Display.fillScreen(TFT_WHITE);
    drawHeader();
    
    if (arrivalCount == 0) {
      M5.Display.setFont(&fonts::lgfxJapanGothic_32);
      M5.Display.setTextColor(TFT_BLACK);
      M5.Display.setCursor(150, 260);
      M5.Display.println("Nenhum autocarro");
      drawFooter();
      M5.Display.display();
      lastFullRefresh = millis();
      Serial.println("Full refresh (epd_quality)");
      return;
    }
    
    // Display up to 5 buses
    int maxDisplay = min(arrivalCount, 5);
    int yPosition = 95;
    
    for (int i = 0; i < maxDisplay; i++) {
      drawBusArrival(i, yPosition);
      yPosition += 70;
    }
    
    drawFooter();
    M5.Display.display();
    lastFullRefresh = millis();
    Serial.println("Full refresh (epd_quality)");
  } else {
    // Use text mode for fast, clear text refresh
    M5.Display.setEpdMode(epd_mode_t::epd_text);  // Text optimized partial refresh
    M5.Display.fillScreen(TFT_WHITE);
    
    drawHeader();
    
    if (arrivalCount == 0) {
      M5.Display.setFont(&fonts::lgfxJapanGothic_32);
      M5.Display.setTextColor(TFT_BLACK);
      M5.Display.setCursor(150, 260);
      M5.Display.println("Nenhum autocarro");
      drawFooter();
      M5.Display.display();
      Serial.println("Partial refresh (epd_text)");
      return;
    }
    
    // Display up to 5 buses
    int maxDisplay = min(arrivalCount, 5);
    int yPosition = 95;
    
    for (int i = 0; i < maxDisplay; i++) {
      drawBusArrival(i, yPosition);
      yPosition += 70;
    }
    
    drawFooter();
    M5.Display.display();
    Serial.println("Partial refresh (epd_text)");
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
    
    // Left third: Previous stop
    if (touchX < screenWidth / 3) {
      currentStopIndex = (currentStopIndex - 1 + NUM_STOPS) % NUM_STOPS;
      Serial.printf("\n--- Touch: Previous stop -> %d/%d ---\n", currentStopIndex + 1, NUM_STOPS);
      
      if (fetchBusData()) {
        displayBusData();
      }
      lastCycle = now;  // Reset auto-cycle timer
    }
    // Middle third: Force full refresh
    else if (touchX < (screenWidth * 2) / 3) {
      Serial.printf("\n--- Touch: Full refresh stop %d/%d ---\n", currentStopIndex + 1, NUM_STOPS);
      
      if (fetchBusData()) {
        displayBusData(true);  // Force full refresh
      }
      lastUpdate = now;  // Reset update timer
      lastCycle = now;   // Reset cycle timer
      lastFullRefresh = now;  // Reset full refresh timer
    }
    // Right third: Next stop
    else {
      currentStopIndex = (currentStopIndex + 1) % NUM_STOPS;
      Serial.printf("\n--- Touch: Next stop -> %d/%d ---\n", currentStopIndex + 1, NUM_STOPS);
      
      if (fetchBusData()) {
        displayBusData();
      }
      lastCycle = now;  // Reset auto-cycle timer
    }
  }
  
  // Auto-cycle through stops every 15 seconds
  if (now - lastCycle >= CYCLE_INTERVAL) {
    currentStopIndex = (currentStopIndex + 1) % NUM_STOPS;
    Serial.printf("\n--- Auto-cycle to stop %d/%d ---\n", currentStopIndex + 1, NUM_STOPS);
    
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
