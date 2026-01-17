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
unsigned long lastUpdate = 0;
unsigned long lastCycle = 0;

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
  M5.Display.setFont(&fonts::lgfxJapanGothic_40);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setCursor(50, 30);
  M5.Display.println("STCP Bus Times");
  
  M5.Display.setFont(&fonts::lgfxJapanGothic_32);
  M5.Display.setCursor(50, 80);
  M5.Display.printf("%s (%s)", stopName.c_str(), STOPS[currentStopIndex]);
  
  // Stop indicator (show which stop we're viewing)
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setCursor(750, 90);
  M5.Display.printf("Stop %d/%d", currentStopIndex + 1, NUM_STOPS);
  
  // Draw separator line
  M5.Display.drawLine(40, 130, 920, 130, TFT_BLACK);
}

void drawBusArrival(int index, int y) {
  if (index >= arrivalCount) return;
  
  BusArrival& bus = arrivals[index];
  
  // Route number (large, bold)
  M5.Display.setFont(&fonts::lgfxJapanGothic_40);
  M5.Display.setCursor(50, y);
  M5.Display.printf("%s", bus.route.c_str());
  
  // Destination
  M5.Display.setFont(&fonts::lgfxJapanGothic_24);
  M5.Display.setCursor(180, y + 8);
  M5.Display.printf("%s", bus.headsign.c_str());
  
  // Arrival time (right aligned)
  M5.Display.setFont(&fonts::lgfxJapanGothic_40);
  M5.Display.setCursor(700, y);
  if (bus.minutes == 0) {
    M5.Display.print("Agora");
  } else {
    M5.Display.printf("%d min", bus.minutes);
  }
  
  // Status indicator
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setCursor(50, y + 48);
  if (bus.status == "DELAYED") {
    M5.Display.print("Atrasado");
  } else if (bus.status == "ON_TIME") {
    M5.Display.print("No horario");
  }
  
  // Separator line
  if (index < arrivalCount - 1) {
    M5.Display.drawLine(40, y + 50, 920, y + 50, TFT_LIGHTGREY);
  }
}

void drawFooter() {
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setCursor(50, 505);
  M5.Display.printf("Atualizado: %s", lastUpdated.c_str());
  
  M5.Display.setCursor(650, 505);
  M5.Display.printf("WiFi: %d dBm", WiFi.RSSI());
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

void displayBusData() {
  M5.Display.fillScreen(TFT_WHITE);
  
  drawHeader();
  
  if (arrivalCount == 0) {
    M5.Display.setFont(&fonts::lgfxJapanGothic_32);
    M5.Display.setTextColor(TFT_BLACK);
    M5.Display.setCursor(150, 260);
    M5.Display.println("Nenhum autocarro");
    drawFooter();
    M5.Display.display();
    return;
  }
  
  // Display up to 5 buses
  int maxDisplay = min(arrivalCount, 5);
  int yPosition = 150;
  
  for (int i = 0; i < maxDisplay; i++) {
    drawBusArrival(i, yPosition);
    yPosition += 80;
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
    displayBusData();
  } else {
    displayStatus("Failed to fetch bus data", 300);
  }
  
  lastUpdate = millis();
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
    // Middle third: Refresh current stop
    else if (touchX < (screenWidth * 2) / 3) {
      Serial.printf("\n--- Touch: Refresh stop %d/%d ---\n", currentStopIndex + 1, NUM_STOPS);
      
      if (fetchBusData()) {
        displayBusData();
      }
      lastUpdate = now;  // Reset update timer
      lastCycle = now;   // Reset cycle timer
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
