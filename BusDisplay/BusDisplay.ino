#include <M5Unified.h>
#include <WiFi.h>

#include "config.h"
#include "credentials.h"
#include "display_ui.h"
#include "runtime_utils.h"
#include "stcp_client.h"
#include "stop_cache.h"

namespace {

enum class FetchOutcome {
  NotNeeded,
  Updated,
  Failed
};

StcpClient stcpClient;
DisplayUI displayUI;

PageData pages[NUM_PAGES] = {};
int currentPageIndex = 0;

uint32_t lastUpdateMs = 0;
uint32_t lastCycleMs = 0;
uint32_t lastWifiReconnectMs = 0;
unsigned int consecutiveFetchFailures = 0;
bool wifiWasConnected = false;

void renderCurrentPage(bool forceFullRefresh) {
  bool wifiConnected = (WiFi.status() == WL_CONNECTED);
  DisplayRenderState state = {
    currentPageIndex,
    NUM_PAGES,
    &STOP_PAIRS[currentPageIndex],
    &pages[currentPageIndex],
    wifiConnected,
    wifiConnected ? WiFi.RSSI() : 0
  };
  displayUI.renderPage(state, forceFullRefresh, millis());
}

bool fetchStopSlot(const char* stopCode, StopSlot& slot) {
  if (stcpClient.fetchStop(stopCode, slot.schedule)) {
    recordStopSuccess(slot, millis());
    return true;
  }
  recordStopFailure(slot);
  return false;
}

FetchOutcome fetchPageIfNeeded(int pageIndex, bool forceFetch, uint32_t nowMs) {
  PageData& page = pages[pageIndex];
  bool needLeft = forceFetch || isStopStale(page.left, nowMs, UPDATE_INTERVAL_MS);
  bool needRight = forceFetch || isStopStale(page.right, nowMs, UPDATE_INTERVAL_MS);

  if (!needLeft && !needRight) {
    return FetchOutcome::NotNeeded;
  }

  bool anySuccess = false;
  if (needLeft && fetchStopSlot(STOP_PAIRS[pageIndex].leftStop, page.left)) {
    anySuccess = true;
  }
  if (needRight && fetchStopSlot(STOP_PAIRS[pageIndex].rightStop, page.right)) {
    anySuccess = true;
  }

  lastUpdateMs = millis();

  if (anySuccess) {
    consecutiveFetchFailures = 0;
    return FetchOutcome::Updated;
  }

  consecutiveFetchFailures++;
  uint32_t nextRetry = computeRetryIntervalMs(
    UPDATE_INTERVAL_MS, consecutiveFetchFailures, MAX_RETRY_INTERVAL_MS
  );
  Serial.printf("Update failed (%u consecutive), next retry in %lu s\n",
                consecutiveFetchFailures, static_cast<unsigned long>(nextRetry / 1000));
  return FetchOutcome::Failed;
}

void navigateToPage(int targetPage, bool allowFetch) {
  currentPageIndex = targetPage;
  bool hadCache = pageHasCachedData(pages[currentPageIndex]);

  // Render cached data immediately so page switches feel instant.
  if (hadCache) {
    renderCurrentPage(false);
  }

  bool updated = false;
  if (allowFetch && WiFi.status() == WL_CONNECTED) {
    FetchOutcome outcome = fetchPageIfNeeded(currentPageIndex, false, millis());
    updated = (outcome == FetchOutcome::Updated);
  }

  if (updated || !hadCache) {
    renderCurrentPage(false);
  }

  lastCycleMs = millis();
}

void handleTouch(int touchX, bool wifiConnected) {
  int screenWidth = M5.Display.width();

  if (touchX < screenWidth / 3) {
    int target = prevPageIndex(currentPageIndex, NUM_PAGES);
    Serial.printf("\n--- Touch: Previous page -> %d/%d ---\n", target + 1, NUM_PAGES);
    navigateToPage(target, wifiConnected);
  } else if (touchX < (screenWidth * 2) / 3) {
    Serial.printf("\n--- Touch: Full refresh page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
    consecutiveFetchFailures = 0;
    if (wifiConnected) {
      fetchPageIfNeeded(currentPageIndex, true, millis());
    }
    renderCurrentPage(true);
    lastCycleMs = millis();
  } else {
    int target = nextPageIndex(currentPageIndex, NUM_PAGES);
    Serial.printf("\n--- Touch: Next page -> %d/%d ---\n", target + 1, NUM_PAGES);
    navigateToPage(target, wifiConnected);
  }
}

}  // namespace

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);

  Serial.begin(115200);
  delay(100);

  displayUI.init();
  stcpClient.begin();

  displayUI.showBootScreen();
  displayUI.showBootStatus("Connecting to WiFi...", 150);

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
    displayUI.showBootStatus("WiFi connected!", 200);
    delay(1000);

    displayUI.showBootStatus("Fetching bus data...", 250);
    fetchPageIfNeeded(currentPageIndex, true, millis());
    renderCurrentPage(true);
  } else {
    wifiWasConnected = false;
    Serial.println("WiFi connection failed at startup, will retry in background");
    displayUI.showBootStatus("WiFi offline - retrying...", 200);
    delay(1000);
    renderCurrentPage(true);
  }

  uint32_t now = millis();
  lastUpdateMs = now;
  lastCycleMs = now;
  lastWifiReconnectMs = now;
  displayUI.resetFullRefreshTimer(now);
}

void loop() {
  M5.update();

  uint32_t now = millis();
  bool wifiConnected = (WiFi.status() == WL_CONNECTED);

  if (!wifiConnected) {
    if (wifiWasConnected) {
      Serial.println("WiFi disconnected!");
      wifiWasConnected = false;
      stcpClient.resetConnection();
      lastWifiReconnectMs = now;
      renderCurrentPage(false);
    }
    if (isIntervalElapsed(now, lastWifiReconnectMs, WIFI_RECONNECT_INTERVAL_MS)) {
      Serial.println("Retrying WiFi connection...");
      WiFi.reconnect();
      lastWifiReconnectMs = now;
    }
  } else if (!wifiWasConnected) {
    Serial.println("WiFi reconnected!");
    wifiWasConnected = true;
    consecutiveFetchFailures = 0;
    fetchPageIfNeeded(currentPageIndex, true, now);
    renderCurrentPage(false);
    lastCycleMs = millis();
    delay(LOOP_POLL_DELAY_MS);
    return;
  }

  uint32_t retryInterval = computeRetryIntervalMs(
    UPDATE_INTERVAL_MS, consecutiveFetchFailures, MAX_RETRY_INTERVAL_MS
  );

  auto touch = M5.Touch.getDetail();
  if (touch.wasPressed()) {
    handleTouch(touch.x, wifiConnected);
  } else if (NUM_PAGES > 1 && isIntervalElapsed(now, lastCycleMs, CYCLE_INTERVAL_MS)) {
    int target = nextPageIndex(currentPageIndex, NUM_PAGES);
    Serial.printf("\n--- Auto-cycle to page %d/%d ---\n", target + 1, NUM_PAGES);
    bool allowFetch = wifiConnected &&
                      (consecutiveFetchFailures == 0 ||
                       isIntervalElapsed(now, lastUpdateMs, retryInterval));
    navigateToPage(target, allowFetch);
  } else if (wifiConnected && isIntervalElapsed(now, lastUpdateMs, retryInterval)) {
    Serial.println("\n--- Periodic data refresh ---");
    FetchOutcome outcome = fetchPageIfNeeded(currentPageIndex, false, now);
    if (outcome == FetchOutcome::Updated) {
      renderCurrentPage(false);
    } else if (outcome == FetchOutcome::NotNeeded) {
      lastUpdateMs = now;
    }
  }

  delay(LOOP_POLL_DELAY_MS);
}
