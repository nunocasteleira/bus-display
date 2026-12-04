#include <M5Unified.h>
#include <WiFi.h>

#include "config.h"
#include "credentials.h"
#include "display_ui.h"
#include "runtime_utils.h"
#include "stcp_client.h"
#include "stop_cache.h"
#include "ui_layout.h"

namespace {

enum class FetchOutcome {
  NotNeeded,
  Updated,
  Failed
};

// Direct GT911 I2C touch poller that avoids M5GFX Touch_GT911::getTouchRaw()'s
// stuck-pressed bug: when an EPD refresh or HTTP fetch takes >128ms and the
// finger lifts during that window, Touch_GT911 clears 0x814E without clearing
// its cached _readdata[0], causing M5.Touch to stay permanently stuck in hold.
class Gt911TouchPoller {
 public:
  void begin() {
    auto* touch = M5.Display.touch();
    if (touch == nullptr) {
      enabled_ = false;
      return;
    }
    auto tcfg = touch->config();
    port_ = tcfg.i2c_port;
    addr_ = tcfg.i2c_addr;
    freq_ = tcfg.freq;
    enabled_ = true;

    // Detach M5.Touch so M5.update() does not race over GT911 register 0x814E.
    M5.Touch.end();
    clearStatus();
  }

  bool isEnabled() const { return enabled_; }

  void drainAfterBusy(uint32_t nowMs) {
    if (!enabled_) {
      return;
    }
    static constexpr uint8_t kStatusReg[2] = {0x81, 0x4E};
    uint8_t status = 0;
    bool readOk =
        lgfx::i2c::transactionWriteRead(port_, addr_, kStatusReg, 2, &status, 1, freq_).has_value();
    clearStatus();

    if (readOk && (status & 0x80) != 0 && (status & 0x0F) == 0) {
      // Release sample was already waiting: clear the latch immediately.
      isPressed_ = false;
    } else if (isPressed_) {
      // Preserve the held-contact latch so keeping a finger down does not
      // repeatedly re-fire actions; if release was lost during blocking work,
      // the 120ms idle timeout in pollPress() clears isPressed_ safely.
      lastContactMs_ = nowMs;
    }
  }

  bool pollPress(int& outX, int& outY, uint32_t nowMs) {
    if (!enabled_) {
      return false;
    }

    static constexpr uint8_t kStatusReg[2] = {0x81, 0x4E};
    uint8_t status = 0;
    if (!lgfx::i2c::transactionWriteRead(port_, addr_, kStatusReg, 2, &status, 1, freq_).has_value()) {
      return false;
    }

    if ((status & 0x80) == 0) {
      // No new sample: auto-release after 120ms idle so touch can never latch.
      if (isPressed_ && isIntervalElapsed(nowMs, lastContactMs_, 120)) {
        isPressed_ = false;
      }
      return false;
    }

    uint8_t points = status & 0x0F;
    bool fired = false;
    if (points > 0) {
      static constexpr uint8_t kPointReg[2] = {0x81, 0x4F};
      uint8_t raw[8] = {};
      bool ok = lgfx::i2c::transactionWriteRead(port_, addr_, kPointReg, 2, raw, sizeof(raw), freq_)
                    .has_value();
      clearStatus();
      if (ok) {
        lastContactMs_ = nowMs;
        if (!isPressed_ && (!hasFired_ || isIntervalElapsed(nowMs, lastFireMs_, 250))) {
          m5gfx::touch_point_t tp = {};
          tp.id = raw[0];
          tp.x = static_cast<int16_t>(raw[1] | (static_cast<uint16_t>(raw[2]) << 8));
          tp.y = static_cast<int16_t>(raw[3] | (static_cast<uint16_t>(raw[4]) << 8));
          tp.size = static_cast<uint16_t>(raw[5] | (static_cast<uint16_t>(raw[6]) << 8));
          M5.Display.convertRawXY(&tp, 1);

          outX = tp.x;
          outY = tp.y;
          isPressed_ = true;
          hasFired_ = true;
          lastFireMs_ = nowMs;
          fired = true;
        }
      }
    } else {
      clearStatus();
      isPressed_ = false;
    }
    return fired;
  }

 private:
  void clearStatus() {
    static constexpr uint8_t kClearCmd[3] = {0x81, 0x4E, 0x00};
    lgfx::i2c::transactionWrite(port_, addr_, kClearCmd, sizeof(kClearCmd), freq_);
  }

  bool enabled_ = false;
  int port_ = 1;
  int addr_ = 0x14;
  uint32_t freq_ = 400000;
  bool isPressed_ = false;
  bool hasFired_ = false;
  uint32_t lastContactMs_ = 0;
  uint32_t lastFireMs_ = 0;
};

StcpClient stcpClient;
DisplayUI displayUI;
Gt911TouchPoller touchPoller;

PageData pages[NUM_PAGES] = {};
int currentPageIndex = 0;
ui::ViewMode currentViewMode = ui::ViewMode::Grouped;

uint32_t lastUpdateMs = 0;
uint32_t lastCycleMs = 0;
uint32_t lastWifiReconnectMs = 0;
unsigned int consecutiveFetchFailures = 0;
bool wifiWasConnected = false;

void renderCurrentPage(bool forceFullRefresh) {
  bool wifiConnected = (WiFi.status() == WL_CONNECTED);
  int batteryPercent = static_cast<int>(M5.Power.getBatteryLevel());
  bool batteryCharging = M5.Power.isCharging();

  DisplayRenderState state = {
      currentPageIndex,
      NUM_PAGES,
      currentViewMode,
      &STOP_PAIRS[currentPageIndex],
      &pages[currentPageIndex],
      wifiConnected,
      wifiConnected ? WiFi.RSSI() : 0,
      batteryPercent,
      batteryCharging};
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
      UPDATE_INTERVAL_MS, consecutiveFetchFailures, MAX_RETRY_INTERVAL_MS);
  Serial.printf("Update failed (%u consecutive), next retry in %lu s\n",
                consecutiveFetchFailures, static_cast<unsigned long>(nextRetry / 1000));
  return FetchOutcome::Failed;
}

void navigateToPage(int targetPage, bool allowFetch, bool renderCacheFirst) {
  currentPageIndex = targetPage;
  bool hadCache = pageHasCachedData(pages[currentPageIndex]);

  // On manual taps, render cached data immediately so navigation feels instant.
  // On background auto-cycle, fetch first when stale so we only refresh the panel once.
  if (renderCacheFirst && hadCache) {
    renderCurrentPage(false);
  }

  bool updated = false;
  if (allowFetch && WiFi.status() == WL_CONNECTED) {
    FetchOutcome outcome = fetchPageIfNeeded(currentPageIndex, false, millis());
    updated = (outcome == FetchOutcome::Updated);
  }

  if (!renderCacheFirst || updated || !hadCache) {
    renderCurrentPage(false);
  }

  lastCycleMs = millis();
}

void handleTouch(int touchX, int touchY, bool wifiConnected) {
  ui::TouchAction action = ui::classifyTouchAction(touchX, touchY, M5.Display.width());
  Serial.printf("Touch pressed: x=%d y=%d -> action=%d\n",
                touchX, touchY, static_cast<int>(action));

  switch (action) {
    case ui::TouchAction::ToggleViewMode: {
      currentViewMode = ui::toggleViewMode(currentViewMode);
      Serial.printf("\n--- Touch: View mode -> %s (x=%d, y=%d) ---\n",
                    currentViewMode == ui::ViewMode::Grouped ? "Por linha" : "Ordem",
                    touchX, touchY);
      renderCurrentPage(false);
      lastCycleMs = millis();
      break;
    }

    case ui::TouchAction::PrevPage: {
      int target = prevPageIndex(currentPageIndex, NUM_PAGES);
      Serial.printf("\n--- Touch: Previous page -> %d/%d ---\n", target + 1, NUM_PAGES);
      navigateToPage(target, wifiConnected, true);
      break;
    }

    case ui::TouchAction::ForceRefresh: {
      Serial.printf("\n--- Touch: Full refresh page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      consecutiveFetchFailures = 0;
      if (wifiConnected) {
        fetchPageIfNeeded(currentPageIndex, true, millis());
      }
      renderCurrentPage(true);
      lastCycleMs = millis();
      break;
    }

    case ui::TouchAction::NextPage: {
      int target = nextPageIndex(currentPageIndex, NUM_PAGES);
      Serial.printf("\n--- Touch: Next page -> %d/%d ---\n", target + 1, NUM_PAGES);
      navigateToPage(target, wifiConnected, true);
      break;
    }

    case ui::TouchAction::None:
      break;
  }
}

}  // namespace

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);

  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  // Never block loop() on USB-CDC backpressure when plugged into a host without a serial monitor.
  Serial.setTxTimeoutMs(0);
#endif
  delay(100);

  displayUI.init();
  touchPoller.begin();
  stcpClient.begin();

  Serial.printf("Init: board=%d, touch=%d, display=%dx%d rot=%d, battery=%ld%% (%dmV) chg=%d\n",
                static_cast<int>(M5.getBoard()),
                touchPoller.isEnabled() ? 1 : 0,
                static_cast<int>(M5.Display.width()),
                static_cast<int>(M5.Display.height()),
                static_cast<int>(M5.Display.getRotation()),
                static_cast<long>(M5.Power.getBatteryLevel()),
                static_cast<int>(M5.Power.getBatteryVoltage()),
                M5.Power.isCharging() ? 1 : 0);

  displayUI.showBootScreen();
  displayUI.showBootStatus("A ligar ao WiFi...", 130);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {
    delay(500);
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiWasConnected = true;
    Serial.println("WiFi connected!");
    displayUI.showBootStatus("WiFi ligado!", 162);
    delay(400);

    displayUI.showBootStatus("A obter horários STCP...", 194);
    fetchPageIfNeeded(currentPageIndex, true, millis());
    renderCurrentPage(true);
  } else {
    wifiWasConnected = false;
    Serial.println("WiFi connection failed at startup, will retry in background");
    displayUI.showBootStatus("Sem WiFi - a tentar novamente...", 162);
    delay(600);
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
      UPDATE_INTERVAL_MS, consecutiveFetchFailures, MAX_RETRY_INTERVAL_MS);

  int touchX = 0;
  int touchY = 0;
  if (touchPoller.pollPress(touchX, touchY, now)) {
    handleTouch(touchX, touchY, wifiConnected);
    touchPoller.drainAfterBusy(millis());
  } else if (NUM_PAGES > 1 && isIntervalElapsed(now, lastCycleMs, CYCLE_INTERVAL_MS)) {
    int target = nextPageIndex(currentPageIndex, NUM_PAGES);
    Serial.printf("\n--- Auto-cycle to page %d/%d ---\n", target + 1, NUM_PAGES);
    bool allowFetch = wifiConnected &&
                      (consecutiveFetchFailures == 0 ||
                       isIntervalElapsed(now, lastUpdateMs, retryInterval));
    navigateToPage(target, allowFetch, false);
    touchPoller.drainAfterBusy(millis());
  } else if (wifiConnected && isIntervalElapsed(now, lastUpdateMs, retryInterval)) {
    Serial.println("\n--- Periodic data refresh ---");
    FetchOutcome outcome = fetchPageIfNeeded(currentPageIndex, false, now);
    if (outcome == FetchOutcome::Updated) {
      renderCurrentPage(false);
    } else if (outcome == FetchOutcome::NotNeeded) {
      lastUpdateMs = now;
    }
    touchPoller.drainAfterBusy(millis());
  }

  delay(LOOP_POLL_DELAY_MS);
}
