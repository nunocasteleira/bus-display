#include <M5Unified.h>
#include <WiFi.h>
#include "credentials.h"

// WiFi credentials come from credentials.h (not tracked in git)
// Copy credentials.h.example to credentials.h and edit

void displayMessage(const char* msg, int y = 50) {
  M5.Display.setCursor(50, y);
  M5.Display.println(msg);
  M5.Display.display();
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  
  // Start serial for debugging
  Serial.begin(115200);
  delay(100);
  Serial.println("\n\nBus Display WiFi Setup");
  Serial.printf("SSID: %s\n", WIFI_SSID);

  // Clear screen
  M5.Display.fillScreen(TFT_WHITE);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setTextSize(2);
  
  // Title
  M5.Display.setTextSize(3);
  displayMessage("Bus Display WiFi", 30);
  
  M5.Display.setTextSize(2);
  displayMessage("Connecting to WiFi...", 100);
  
  M5.Display.setTextSize(1);
  M5.Display.setCursor(50, 140);
  M5.Display.printf("Network: %s", WIFI_SSID);
  M5.Display.display();

  // Disconnect if already connected
  WiFi.disconnect(true);
  delay(1000);
  
  // Connect to WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  
  Serial.println("Connecting to WiFi...");
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {  // Increased to 40 attempts (20 seconds)
    delay(500);
    Serial.print(".");
    
    // Update progress on screen every 2 seconds
    if (attempts % 4 == 0) {
      M5.Display.fillRect(50, 160, 300, 20, TFT_WHITE);
      M5.Display.setCursor(50, 160);
      M5.Display.printf("Attempt %d/40...", attempts + 1);
      M5.Display.display();
    }
    
    attempts++;
  }
  Serial.println();
  
  // Clear and show result
  M5.Display.fillScreen(TFT_WHITE);
  M5.Display.setTextSize(3);
  displayMessage("Bus Display", 30);
  
  M5.Display.setTextSize(2);
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi Connected!");
    Serial.printf("IP: %s\n", WiFi.localIP().toString().c_str());
    Serial.printf("Signal: %d dBm\n", WiFi.RSSI());
    
    displayMessage("WiFi Connected!", 100);
    
    // Show network info
    M5.Display.setTextSize(1);
    M5.Display.setCursor(50, 150);
    M5.Display.printf("SSID: %s", WIFI_SSID);
    M5.Display.setCursor(50, 170);
    M5.Display.printf("IP: %s", WiFi.localIP().toString().c_str());
    M5.Display.setCursor(50, 190);
    M5.Display.printf("Signal: %d dBm", WiFi.RSSI());
    M5.Display.setCursor(50, 210);
    M5.Display.printf("Channel: %d", WiFi.channel());
    
    M5.Display.display();
  } else {
    Serial.println("WiFi Connection Failed!");
    Serial.printf("Status: %d\n", WiFi.status());
    
    displayMessage("WiFi Failed!", 100);
    M5.Display.setTextSize(1);
    M5.Display.setCursor(50, 150);
    M5.Display.println("Check:");
    M5.Display.setCursor(50, 170);
    M5.Display.println("- Credentials in credentials.h");
    M5.Display.setCursor(50, 190);
    M5.Display.println("- Network is 2.4GHz (not 5GHz)");
    M5.Display.setCursor(50, 210);
    M5.Display.println("- Router is in range");
    M5.Display.setCursor(50, 240);
    M5.Display.printf("WiFi Status: %d", WiFi.status());
    M5.Display.display();
  }
}

void loop() {
  M5.update();
  
  // Check WiFi status every 10 seconds
  static unsigned long lastCheck = 0;
  if (millis() - lastCheck > 10000) {
    lastCheck = millis();
    
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("WiFi disconnected!");
      M5.Display.fillRect(0, 450, 960, 40, TFT_WHITE);
      M5.Display.setTextSize(2);
      M5.Display.setCursor(50, 460);
      M5.Display.print("WiFi disconnected!");
      M5.Display.display();
    } else {
      Serial.printf("WiFi OK - RSSI: %d dBm\n", WiFi.RSSI());
    }
  }
  
  delay(1000);
}
