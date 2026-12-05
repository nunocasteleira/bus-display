#include <M5Unified.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#if ARDUINO_USB_CDC_ON_BOOT
#include <soc/usb_serial_jtag_struct.h>
#endif
#include <time.h>

#include "config.h"
#include "credentials.h"
#include "display_ui.h"
#include "fetch_coordinator.h"
#include "power_policy.h"
#include "runtime_utils.h"
#include "stcp_client.h"
#include "stop_cache.h"
#include "ui_layout.h"

namespace {

class ScopedMutexLock {
 public:
  explicit ScopedMutexLock(SemaphoreHandle_t mutex) : mutex_(mutex) {
    if (mutex_ != nullptr) {
      xSemaphoreTake(mutex_, portMAX_DELAY);
    }
  }
  ~ScopedMutexLock() {
    if (mutex_ != nullptr) {
      xSemaphoreGive(mutex_);
    }
  }

  ScopedMutexLock(const ScopedMutexLock&) = delete;
  ScopedMutexLock& operator=(const ScopedMutexLock&) = delete;

 private:
  SemaphoreHandle_t mutex_;
};

// Direct GT911 I2C touch poller that avoids M5GFX Touch_GT911::getTouchRaw()'s
// stuck-pressed bug: when an EPD refresh or HTTP fetch takes >128ms and the
// finger lifts during that window, Touch_GT911 clears 0x814E without clearing
// its cached _readdata[0], causing M5.Touch to stay permanently stuck in hold.
class Gt911TouchPoller {
 public:
  void begin() {
    pinMode(TOUCH_INT_PIN, INPUT);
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
  bool isTouchActive() const { return isPressed_; }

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

// Shared state guarded by fetchMutex (held only for microsecond copies/flags).
SemaphoreHandle_t fetchMutex = nullptr;
TaskHandle_t fetchTaskHandle = nullptr;
fetch::FetchCoordinator fetchCoord;
PageData pages[NUM_PAGES] = {};
bool wifiSuspendedForSleep = false;
bool resetClientRequested = false;

// Static BSS scratch buffers to keep ~3 KB PageData/StopSchedule off FreeRTOS task stacks.
PageData renderSnapshot = {};
StopSchedule workerLeftSched = {};
StopSchedule workerRightSched = {};

// Core-1-only UI and power state.
int currentPageIndex = 0;
ui::ViewMode currentViewMode = ui::ViewMode::Grouped;

uint32_t lastUpdateMs = 0;
uint32_t lastCycleMs = 0;
uint32_t lastWifiReconnectMs = 0;
uint32_t lastPowerCheckMs = 0;
uint32_t lastNtpSyncMs = 0;

bool wifiWasConnected = false;
bool lastKnownWifiConnected = false;
int lastKnownWifiRssi = 0;
bool ntpConfigured = false;
bool ntpSyncedOnce = false;

power::PowerSource currentPowerSource = power::PowerSource::Usb;
power::ActivityGraceTimer touchAwakeGrace;
power::ActivityGraceTimer quietWakeGrace;
power::LowBatteryMonitor lowBatteryMonitor;

bool isWifiSuspended() {
  ScopedMutexLock lock(fetchMutex);
  return wifiSuspendedForSleep;
}

void setWifiSuspended(bool suspended) {
  ScopedMutexLock lock(fetchMutex);
  wifiSuspendedForSleep = suspended;
}

bool isFetchBusy() {
  ScopedMutexLock lock(fetchMutex);
  return fetchCoord.isBusy();
}

bool hasFetchWorkOrCompletion() {
  ScopedMutexLock lock(fetchMutex);
  return fetchCoord.hasActivityOrCompletion();
}

bool isFetchInFlight() {
  ScopedMutexLock lock(fetchMutex);
  return fetchCoord.isInFlight();
}

unsigned int getConsecutiveFailures() {
  ScopedMutexLock lock(fetchMutex);
  return fetchCoord.consecutiveFailures();
}

bool pageNeedsFetchLocked(int pageIndex, bool forceFetch, uint32_t nowMs) {
  ScopedMutexLock lock(fetchMutex);
  const PageData& page = pages[pageIndex];
  return forceFetch ||
         isStopStale(page.left, nowMs, UPDATE_INTERVAL_MS) ||
         isStopStale(page.right, nowMs, UPDATE_INTERVAL_MS);
}

void submitFetchJob(const fetch::FetchRequest& req) {
  bool shouldWake = false;
  {
    ScopedMutexLock lock(fetchMutex);
    shouldWake = fetchCoord.submit(req);
  }
  if (shouldWake && fetchTaskHandle != nullptr) {
    xTaskNotifyGive(fetchTaskHandle);
  }
}

void cancelAutoCycleSwitch() {
  ScopedMutexLock lock(fetchMutex);
  fetchCoord.cancelAutoCycleSwitch();
}

// Parks the Core-0 fetch worker so Core 1 can safely tear down sockets/Wi-Fi
// before Light Sleep, overnight standby, or low-battery power-off.
bool parkFetchWorker(uint32_t timeoutMs) {
  {
    ScopedMutexLock lock(fetchMutex);
    fetchCoord.requestPark();
  }
  uint32_t startMs = millis();
  while (isFetchInFlight()) {
    if (isIntervalElapsed(millis(), startMs, timeoutMs)) {
      Serial.println("WARNING: Timed out waiting for Core-0 fetch worker to park");
      return false;
    }
    delay(20);
  }
  return true;
}

void releaseFetchWorkerPark() {
  ScopedMutexLock lock(fetchMutex);
  fetchCoord.releasePark();
}

power::PowerSource readPowerSource(int* outUsbMv = nullptr, bool* outCharging = nullptr) {
  int usbMv = analogReadMilliVolts(USB_DET_PIN);
  bool charging = M5.Power.isCharging();
  if (outUsbMv != nullptr) {
    *outUsbMv = usbMv;
  }
  if (outCharging != nullptr) {
    *outCharging = charging;
  }
  return power::classifyPowerSource(usbMv, charging, USB_DET_THRESHOLD_MV);
}

void configureNtpIfNeeded() {
  if (!ntpConfigured) {
    configTzTime(TIMEZONE_POSIX, NTP_SERVER_1, NTP_SERVER_2);
    ntpConfigured = true;
  }
}

bool syncTimeToRtcIfReady(uint32_t nowMs) {
  if (ntpSyncedOnce && !isIntervalElapsed(nowMs, lastNtpSyncMs, NTP_SYNC_INTERVAL_MS)) {
    return false;
  }
  struct tm localTm = {};
  if (!getLocalTime(&localTm, 0)) {
    return false;
  }
  int year = localTm.tm_year + 1900;
  if (!power::isValidLocalTime(year, localTm.tm_hour, localTm.tm_min)) {
    return false;
  }

  if (M5.Rtc.isEnabled()) {
    M5.Rtc.setDateTime(&localTm);
  }
  ntpSyncedOnce = true;
  lastNtpSyncMs = nowMs;
  Serial.printf("Time synced to RTC: %04d-%02d-%02d %02d:%02d:%02d\n",
                year, localTm.tm_mon + 1, localTm.tm_mday,
                localTm.tm_hour, localTm.tm_min, localTm.tm_sec);
  return true;
}

bool getCurrentLocalTime(int& outHour, int& outMinute) {
  struct tm localTm = {};
  if (getLocalTime(&localTm, 0)) {
    int year = localTm.tm_year + 1900;
    if (power::isValidLocalTime(year, localTm.tm_hour, localTm.tm_min)) {
      outHour = localTm.tm_hour;
      outMinute = localTm.tm_min;
      return true;
    }
  }

  if (M5.Rtc.isEnabled() && !M5.Rtc.getVoltLow()) {
    auto dt = M5.Rtc.getDateTime();
    if (dt.isValid() && power::isValidLocalTime(dt.date.year, dt.time.hours, dt.time.minutes)) {
      outHour = dt.time.hours;
      outMinute = dt.time.minutes;
      return true;
    }
  }
  return false;
}

// Called only when the Core-0 fetch worker is confirmed parked.
bool suspendWifiForSleep() {
  if (isWifiSuspended()) {
    return true;
  }
  stcpClient.resetConnection();
  bool connected = (WiFi.status() == WL_CONNECTED);
  lastKnownWifiConnected = connected;
  if (connected) {
    lastKnownWifiRssi = WiFi.RSSI();
  }
  esp_err_t err = esp_wifi_stop();
  if (err == ESP_OK || err == ESP_ERR_WIFI_NOT_INIT) {
    setWifiSuspended(true);
    return true;
  }
  Serial.printf("WARNING: esp_wifi_stop() failed (%d)\n", static_cast<int>(err));
  return false;
}

// Runs exclusively on the Core-0 fetch worker task so Wi-Fi resume from battery
// Light Sleep (~1.2 s) never stalls Core-1 touch polling.
bool ensureWifiConnectedOnWorker(
    uint32_t timeoutMs,
    bool& outConnected,
    int& outRssi,
    bool& outAbortedForPark) {
  outConnected = false;
  outRssi = 0;
  outAbortedForPark = false;

  bool wasSuspended = isWifiSuspended();
  if (!wasSuspended) {
    if (WiFi.status() == WL_CONNECTED) {
      outConnected = true;
      outRssi = WiFi.RSSI();
    }
    return outConnected;
  }

  uint32_t startMs = millis();
  esp_wifi_start();
  WiFi.setSleep(WIFI_PS_MIN_MODEM);
  esp_wifi_connect();
  setWifiSuspended(false);

  while (WiFi.status() != WL_CONNECTED &&
         !isIntervalElapsed(millis(), startMs, timeoutMs)) {
    {
      ScopedMutexLock lock(fetchMutex);
      if (fetchCoord.isParkRequested()) {
        outAbortedForPark = true;
        return false;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(25));
  }

  if (WiFi.status() == WL_CONNECTED) {
    outConnected = true;
    outRssi = WiFi.RSSI();
    Serial.printf("WiFi resumed on Core %d in %lu ms (rssi=%d)\n",
                  xPortGetCoreID(),
                  static_cast<unsigned long>(millis() - startMs),
                  outRssi);
    return true;
  }

  Serial.printf("WiFi resume on Core %d timed out\n", xPortGetCoreID());
  return false;
}

// Synchronous helper used only once in setup() before the Core-0 worker starts.
bool fetchPageBlockingAtBoot(int pageIndex) {
  PageData& page = pages[pageIndex];
  bool leftOk = stcpClient.fetchStop(STOP_PAIRS[pageIndex].leftStop, page.left.schedule);
  if (leftOk) {
    recordStopSuccess(page.left, millis());
  } else {
    recordStopFailure(page.left);
  }

  bool rightOk = stcpClient.fetchStop(STOP_PAIRS[pageIndex].rightStop, page.right.schedule);
  if (rightOk) {
    recordStopSuccess(page.right, millis());
  } else {
    recordStopFailure(page.right);
  }
  return leftOk || rightOk;
}

void fetchWorkerTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    for (;;) {
      fetch::FetchRequest job{};
      bool needLeft = false;
      bool needRight = false;
      bool doReset = false;
      uint32_t startMs = millis();

      {
        ScopedMutexLock lock(fetchMutex);
        if (!fetchCoord.claimNextJob(job)) {
          break;
        }
        const PageData& page = pages[job.pageIndex];
        needLeft = job.forceFetch || isStopStale(page.left, startMs, UPDATE_INTERVAL_MS);
        needRight = job.forceFetch || isStopStale(page.right, startMs, UPDATE_INTERVAL_MS);
        doReset = resetClientRequested;
        resetClientRequested = false;
      }

      if (doReset) {
        stcpClient.resetConnection();
      }

      if (!needLeft && !needRight) {
        uint32_t doneMs = millis();
        ScopedMutexLock lock(fetchMutex);
        fetchCoord.recordJobFinished(
            fetch::JobOutcome::NotNeeded, false, false, 0, doneMs - startMs, doneMs);
        continue;
      }

      bool parkNow = false;
      {
        ScopedMutexLock lock(fetchMutex);
        parkNow = fetchCoord.isParkRequested();
      }
      if (parkNow) {
        ScopedMutexLock lock(fetchMutex);
        fetchCoord.recordJobFinished(
            fetch::JobOutcome::AbortedForPark, false, false, 0, millis() - startMs, millis());
        break;
      }

      bool wifiConnected = false;
      int wifiRssi = 0;
      bool abortedForPark = false;
      ensureWifiConnectedOnWorker(
          WIFI_WAKE_CONNECT_TIMEOUT_MS, wifiConnected, wifiRssi, abortedForPark);

      if (abortedForPark) {
        ScopedMutexLock lock(fetchMutex);
        fetchCoord.recordJobFinished(
            fetch::JobOutcome::AbortedForPark, false, false, 0, millis() - startMs, millis());
        break;
      }

      if (!wifiConnected) {
        uint32_t doneMs = millis();
        ScopedMutexLock lock(fetchMutex);
        fetchCoord.recordJobFinished(
            fetch::JobOutcome::SkippedOffline, true, false, 0, doneMs - startMs, doneMs);
        continue;
      }

      bool leftOk = false;
      bool rightOk = false;
      if (needLeft) {
        leftOk = stcpClient.fetchStop(STOP_PAIRS[job.pageIndex].leftStop, workerLeftSched);
      }

      {
        ScopedMutexLock lock(fetchMutex);
        parkNow = fetchCoord.isParkRequested();
      }
      if (parkNow) {
        ScopedMutexLock lock(fetchMutex);
        fetchCoord.recordJobFinished(
            fetch::JobOutcome::AbortedForPark, true, true, wifiRssi, millis() - startMs, millis());
        break;
      }

      if (needRight) {
        rightOk = stcpClient.fetchStop(STOP_PAIRS[job.pageIndex].rightStop, workerRightSched);
      }

      uint32_t doneMs = millis();
      fetch::JobOutcome outcome =
          (leftOk || rightOk) ? fetch::JobOutcome::Updated : fetch::JobOutcome::Failed;

      {
        ScopedMutexLock lock(fetchMutex);
        PageData& target = pages[job.pageIndex];
        if (needLeft) {
          if (leftOk) {
            target.left.schedule = workerLeftSched;
            recordStopSuccess(target.left, doneMs);
          } else {
            recordStopFailure(target.left);
          }
        }
        if (needRight) {
          if (rightOk) {
            target.right.schedule = workerRightSched;
            recordStopSuccess(target.right, doneMs);
          } else {
            recordStopFailure(target.right);
          }
        }
        fetchCoord.recordJobFinished(
            outcome, true, true, wifiRssi, doneMs - startMs, doneMs);
      }

      Serial.printf(
          "FetchWorker[Core %d]: page %d/%d %s in %lu ms "
          "(stackHWM=%u B, heap=%lu B, minHeap=%lu B)\n",
          xPortGetCoreID(),
          job.pageIndex + 1,
          NUM_PAGES,
          outcome == fetch::JobOutcome::Updated ? "updated" : "failed",
          static_cast<unsigned long>(doneMs - startMs),
          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)),
          static_cast<unsigned long>(ESP.getFreeHeap()),
          static_cast<unsigned long>(ESP.getMinFreeHeap()));
    }
  }
}

void shutdownForLowBattery(int batteryPercent, int batteryMv) {
  Serial.printf("Low battery cutoff triggered (%d mV, %d%%) — powering off\n",
                batteryMv, batteryPercent);
  // Only touch shared stcpClient / Wi-Fi if Core 0 actually parked cleanly;
  // otherwise skip teardown and proceed directly to hardware power-off so we
  // never race against an active socket on a dying battery.
  if (parkFetchWorker(FETCH_WORKER_PARK_TIMEOUT_MS)) {
    stcpClient.resetConnection();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    setWifiSuspended(false);
  }
  if (M5.Rtc.isEnabled()) {
    M5.Rtc.disableIRQ();
    M5.Rtc.clearIRQ();
  }
  displayUI.showLowBatteryScreen(batteryPercent, batteryMv);
  M5.Power.powerOff();
  // Fallback if USB was connected at the last instant and powerOff() could not cut VBUS:
  delay(2000);
  esp_restart();
}

void renderCurrentPage(bool forceFullRefresh) {
  bool suspended = isWifiSuspended();
  bool busy = isFetchBusy();
  bool wifiConnected = (suspended || busy)
                           ? lastKnownWifiConnected
                           : (WiFi.status() == WL_CONNECTED);
  int wifiRssi = (suspended || busy)
                     ? (lastKnownWifiConnected ? lastKnownWifiRssi : 0)
                     : (wifiConnected ? WiFi.RSSI() : 0);
  int batteryPercent = static_cast<int>(M5.Power.getBatteryLevel());
  bool externalPower = (currentPowerSource == power::PowerSource::Usb);

  {
    ScopedMutexLock lock(fetchMutex);
    renderSnapshot = pages[currentPageIndex];
  }

  DisplayRenderState state = {
      currentPageIndex,
      NUM_PAGES,
      currentViewMode,
      &STOP_PAIRS[currentPageIndex],
      &renderSnapshot,
      wifiConnected,
      wifiRssi,
      batteryPercent,
      externalPower};
  displayUI.renderPage(state, forceFullRefresh, millis());
}

void enterOvernightStandby() {
  int batteryPercent = static_cast<int>(M5.Power.getBatteryLevel());
  Serial.printf("Entering overnight standby until %02d:%02d (battery=%d%%)\n",
                QUIET_HOURS_END_HOUR, QUIET_HOURS_END_MINUTE, batteryPercent);

  if (!parkFetchWorker(FETCH_WORKER_PARK_TIMEOUT_MS)) {
    releaseFetchWorkerPark();
    Serial.println("WARNING: Deferring overnight standby until Core-0 fetch worker stops");
    return;
  }

  // Align BM8563 with local system clock right before arming the alarm.
  struct tm localTm = {};
  if (M5.Rtc.isEnabled() && getLocalTime(&localTm, 0)) {
    int year = localTm.tm_year + 1900;
    if (power::isValidLocalTime(year, localTm.tm_hour, localTm.tm_min)) {
      M5.Rtc.setDateTime(&localTm);
    }
  }

  stcpClient.resetConnection();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  setWifiSuspended(false);

  displayUI.showNightStandbyScreen(
      QUIET_HOURS_END_HOUR, QUIET_HOURS_END_MINUTE, batteryPercent);

  m5::rtc_time_t wakeTime(QUIET_HOURS_END_HOUR, QUIET_HOURS_END_MINUTE, -1);
  if (!M5.Power.timerSleep(wakeTime)) {
    Serial.println("WARNING: M5.Power.timerSleep() failed — resuming normal operation");
    M5.Display.wakeup();
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    releaseFetchWorkerPark();
    renderCurrentPage(true);
    quietWakeGrace.restart(millis());
  }
}

void processFetchCompletion(uint32_t now) {
  fetch::FetchCompletion done{};
  unsigned int failures = 0;
  {
    ScopedMutexLock lock(fetchMutex);
    if (!fetchCoord.consumeCompletion(done)) {
      return;
    }
    failures = fetchCoord.consecutiveFailures();
  }

  bool wifiLost = false;
  if (done.wifiAttempted) {
    bool wasKnown = lastKnownWifiConnected;
    if (done.wifiConnected) {
      wifiWasConnected = true;
      lastKnownWifiConnected = true;
      lastKnownWifiRssi = done.wifiRssi;
      configureNtpIfNeeded();
      syncTimeToRtcIfReady(now);
    } else {
      wifiWasConnected = false;
      lastKnownWifiConnected = false;
      lastWifiReconnectMs = now;
      wifiLost = wasKnown;
    }
  }

  if (done.anyUpdated || done.anyFailed || (done.wifiAttempted && !done.wifiConnected)) {
    lastUpdateMs = done.lastCompletedMs;
  }

  if (done.anyFailed && !done.anyUpdated) {
    uint32_t nextRetry = computeRetryIntervalMs(
        UPDATE_INTERVAL_MS, failures, MAX_RETRY_INTERVAL_MS);
    Serial.printf("Update failed (%u consecutive), next retry in %lu s\n",
                  failures, static_cast<unsigned long>(nextRetry / 1000));
  }

  bool switchedPage = false;
  if (done.switchPageOnComplete &&
      done.switchTargetPage >= 0 &&
      done.switchTargetPage < NUM_PAGES) {
    currentPageIndex = done.switchTargetPage;
    lastCycleMs = now;
    switchedPage = true;
  }

  uint32_t curBit = fetch::pageBit(currentPageIndex);
  bool currentPageTouched = ((done.completedPageMask & curBit) != 0);

  if (switchedPage || done.forceFullRefresh || currentPageTouched || wifiLost) {
    renderCurrentPage(done.forceFullRefresh);
    touchPoller.drainAfterBusy(millis());
  }
}

void navigateManualPage(int targetPage) {
  cancelAutoCycleSwitch();
  currentPageIndex = targetPage;
  lastCycleMs = millis();

  // Render cached data (or placeholder) immediately with 0 ms network wait.
  renderCurrentPage(false);

  if (pageNeedsFetchLocked(currentPageIndex, false, millis())) {
    submitFetchJob({currentPageIndex, false, false, false, fetch::RequestReason::ManualPage});
  }
}

void handleTouch(int touchX, int touchY) {
  uint32_t now = millis();
  touchAwakeGrace.restart(now);
  quietWakeGrace.restart(now);

  ui::TouchAction action = ui::classifyTouchAction(touchX, touchY, M5.Display.width());
  Serial.printf("Touch pressed: x=%d y=%d -> action=%d\n",
                touchX, touchY, static_cast<int>(action));

  switch (action) {
    case ui::TouchAction::ToggleViewMode: {
      cancelAutoCycleSwitch();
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
      navigateManualPage(target);
      break;
    }

    case ui::TouchAction::ForceRefresh: {
      cancelAutoCycleSwitch();
      Serial.printf("\n--- Touch: Full refresh page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      {
        ScopedMutexLock lock(fetchMutex);
        fetchCoord.resetConsecutiveFailures();
      }
      submitFetchJob({currentPageIndex, true, true, false, fetch::RequestReason::ForceRefresh});
      lastCycleMs = millis();
      break;
    }

    case ui::TouchAction::NextPage: {
      int target = nextPageIndex(currentPageIndex, NUM_PAGES);
      Serial.printf("\n--- Touch: Next page -> %d/%d ---\n", target + 1, NUM_PAGES);
      navigateManualPage(target);
      break;
    }

    case ui::TouchAction::None:
      break;
  }
}

void reEnumerateUsbSerialJtag() {
#if ARDUINO_USB_CDC_ON_BOOT
  // If USB-C was plugged in while the ESP32-S3 was in Light Sleep, the host
  // missed the initial handshake. Pulse D+ pull-up off/on to trigger fresh USB
  // enumeration without rebooting.
  USB_SERIAL_JTAG.conf0.usb_pad_enable = 0;
  USB_SERIAL_JTAG.conf0.pad_pull_override = 1;
  USB_SERIAL_JTAG.conf0.dp_pullup = 0;
  USB_SERIAL_JTAG.conf0.dp_pulldown = 1;
  delay(100);
  USB_SERIAL_JTAG.conf0.dp_pulldown = 0;
  USB_SERIAL_JTAG.conf0.pad_pull_override = 0;
  USB_SERIAL_JTAG.conf0.dp_pullup = 1;
  USB_SERIAL_JTAG.conf0.usb_pad_enable = 1;
#endif
}

void checkPowerAndBattery(uint32_t nowMs) {
  int usbMv = 0;
  bool charging = false;
  power::PowerSource nextSource = readPowerSource(&usbMv, &charging);
  if (nextSource != currentPowerSource) {
    currentPowerSource = nextSource;
    if (currentPowerSource == power::PowerSource::Usb) {
      reEnumerateUsbSerialJtag();
    }
    Serial.printf("Power source changed -> %s (GPIO5=%dmV chg=%d)\n",
                  currentPowerSource == power::PowerSource::Usb ? "USB" : "Battery",
                  usbMv, charging ? 1 : 0);
    if (currentPowerSource == power::PowerSource::Usb && isWifiSuspended() && !isFetchBusy()) {
      // Non-blocking Wi-Fi resume; loop()'s reconnect handler picks up association.
      esp_wifi_start();
      WiFi.setSleep(WIFI_PS_MIN_MODEM);
      esp_wifi_connect();
      setWifiSuspended(false);
    }
    renderCurrentPage(false);
  }

  int batteryMv = static_cast<int>(M5.Power.getBatteryVoltage());
  if (lowBatteryMonitor.recordSample(
          currentPowerSource, batteryMv, LOW_BATTERY_CUTOFF_MV, LOW_BATTERY_CONSECUTIVE_SAMPLES)) {
    shutdownForLowBattery(static_cast<int>(M5.Power.getBatteryLevel()), batteryMv);
  }
  lastPowerCheckMs = nowMs;
}

void runBatteryLightSleep(uint32_t sleepMs) {
  // Never enter Light Sleep while a touch, Core-0 fetch, or unconsumed completion awaits UI.
  if (touchPoller.isTouchActive() || digitalRead(TOUCH_INT_PIN) == LOW ||
      hasFetchWorkOrCompletion()) {
    return;
  }

  // Wait for M5GFX's async Core-0 "epd" task to finish scanning the panel and
  // drop the EPD high-voltage rail (bus->powerControl(false)) before sleeping.
  if (M5.Display.displayBusy()) {
    M5.Display.waitDisplay();
  }

  if (touchPoller.isTouchActive() || digitalRead(TOUCH_INT_PIN) == LOW ||
      hasFetchWorkOrCompletion()) {
    return;
  }

  // Atomically verify Core 0 is idle with no unconsumed completion before parking for sleep.
  {
    ScopedMutexLock lock(fetchMutex);
    if (fetchCoord.hasActivityOrCompletion()) {
      return;
    }
    fetchCoord.requestPark();
  }

  // ESP-IDF requires Wi-Fi to be stopped before every manual Light Sleep.
  if (!suspendWifiForSleep()) {
    releaseFetchWorkerPark();
    return;
  }

  if (touchPoller.isTouchActive() || digitalRead(TOUCH_INT_PIN) == LOW) {
    releaseFetchWorkerPark();
    return;
  }

  gpio_wakeup_enable(static_cast<gpio_num_t>(TOUCH_INT_PIN), GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleepMs) * 1000ULL);

  esp_err_t err = esp_light_sleep_start();
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();

  gpio_wakeup_disable(static_cast<gpio_num_t>(TOUCH_INT_PIN));
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);

  // Release park before handleTouch() so waking taps can immediately queue fetches.
  releaseFetchWorkerPark();

  if (err != ESP_OK) {
    return;
  }

  if (cause == ESP_SLEEP_WAKEUP_GPIO) {
    // Capture the waking finger tap immediately while GT911 holds the sample.
    int touchX = 0;
    int touchY = 0;
    bool gotTouch = false;
    for (int attempt = 0; attempt < 8; ++attempt) {
      if (touchPoller.pollPress(touchX, touchY, millis())) {
        gotTouch = true;
        break;
      }
      delay(10);
    }
    if (gotTouch) {
      handleTouch(touchX, touchY);
      touchPoller.drainAfterBusy(millis());
    }
  }
}

}  // namespace

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);

  setCpuFrequencyMhz(CPU_FREQ_MHZ);
  setenv("TZ", TIMEZONE_POSIX, 1);
  tzset();

  if (M5.Rtc.isEnabled()) {
    M5.Rtc.disableIRQ();
    M5.Rtc.clearIRQ();
  }

  pinMode(USB_DET_PIN, INPUT);

  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  // Never block loop() on USB-CDC backpressure when plugged into a host without a serial monitor.
  Serial.setTxTimeoutMs(0);
#endif
  delay(100);

  fetchMutex = xSemaphoreCreateMutex();

  displayUI.init();
  touchPoller.begin();
  stcpClient.begin();

  int usbMv = 0;
  bool charging = false;
  currentPowerSource = readPowerSource(&usbMv, &charging);

  // Guard against booting on a critically depleted battery before Wi-Fi TX bursts.
  if (currentPowerSource == power::PowerSource::Battery) {
    for (int i = 0; i < LOW_BATTERY_CONSECUTIVE_SAMPLES; ++i) {
      int mv = static_cast<int>(M5.Power.getBatteryVoltage());
      if (lowBatteryMonitor.recordSample(
              currentPowerSource, mv, LOW_BATTERY_CUTOFF_MV, LOW_BATTERY_CONSECUTIVE_SAMPLES)) {
        shutdownForLowBattery(static_cast<int>(M5.Power.getBatteryLevel()), mv);
      }
      if (lowBatteryMonitor.consecutiveLowCount() == 0) {
        break;
      }
      delay(50);
    }
  }

  Serial.printf(
      "Init: board=%d, cpu=%luMHz, touch=%d, display=%dx%d rot=%d, power=%s (GPIO5=%dmV chg=%d), "
      "battery=%ld%% (%dmV), rtc=%d, heap=%luB, psram=%luB\n",
      static_cast<int>(M5.getBoard()),
      static_cast<unsigned long>(getCpuFrequencyMhz()),
      touchPoller.isEnabled() ? 1 : 0,
      static_cast<int>(M5.Display.width()),
      static_cast<int>(M5.Display.height()),
      static_cast<int>(M5.Display.getRotation()),
      currentPowerSource == power::PowerSource::Usb ? "USB" : "Battery",
      usbMv,
      charging ? 1 : 0,
      static_cast<long>(M5.Power.getBatteryLevel()),
      static_cast<int>(M5.Power.getBatteryVoltage()),
      M5.Rtc.isEnabled() ? 1 : 0,
      static_cast<unsigned long>(ESP.getFreeHeap()),
      static_cast<unsigned long>(ESP.getFreePsram()));

  displayUI.showBootScreen();
  displayUI.showBootStatus("A ligar ao WiFi...", 130);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(WIFI_PS_MIN_MODEM);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {
    delay(500);
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiWasConnected = true;
    lastKnownWifiConnected = true;
    lastKnownWifiRssi = WiFi.RSSI();
    configureNtpIfNeeded();
    Serial.println("WiFi connected!");
    displayUI.showBootStatus("WiFi ligado!", 162);
    delay(400);

    displayUI.showBootStatus("A obter horários STCP...", 194);
    fetchPageBlockingAtBoot(currentPageIndex);
    renderCurrentPage(true);

    // Give SNTP a short final moment if RTC doesn't already have valid time.
    int h = 0;
    int m = 0;
    if (!syncTimeToRtcIfReady(millis()) && !getCurrentLocalTime(h, m)) {
      uint32_t waitStart = millis();
      while (!syncTimeToRtcIfReady(millis()) && !isIntervalElapsed(millis(), waitStart, 500)) {
        delay(50);
      }
    }
  } else {
    wifiWasConnected = false;
    lastKnownWifiConnected = false;
    Serial.println("WiFi connection failed at startup, will retry in background");
    displayUI.showBootStatus("Sem WiFi - a tentar novamente...", 162);
    delay(600);
    renderCurrentPage(true);
  }

  // Launch background HTTPS/TLS worker pinned to Core 0 (Wi-Fi/LwIP core) so
  // Core 1 stays 100% responsive for GT911 touch polling and e-ink rendering.
  BaseType_t created = xTaskCreatePinnedToCore(
      fetchWorkerTask,
      "stcp_fetch",
      FETCH_WORKER_STACK_BYTES,
      nullptr,
      FETCH_WORKER_PRIORITY,
      &fetchTaskHandle,
      FETCH_WORKER_CORE);
  if (created != pdPASS) {
    Serial.println("ERROR: Failed to create Core-0 fetch worker task!");
  } else {
    Serial.printf("Started stcp_fetch worker on Core %d (%lu B stack)\n",
                  FETCH_WORKER_CORE, static_cast<unsigned long>(FETCH_WORKER_STACK_BYTES));
  }

  uint32_t now = millis();
  lastUpdateMs = now;
  lastCycleMs = now;
  lastWifiReconnectMs = now;
  lastPowerCheckMs = now;
  quietWakeGrace.restart(now);
  displayUI.resetFullRefreshTimer(now);
}

void loop() {
  M5.update();

  uint32_t now = millis();

  // Drain any completed Core-0 fetch job first so the UI reflects fresh data immediately.
  processFetchCompletion(now);

  if (isIntervalElapsed(now, lastPowerCheckMs, BATTERY_CHECK_INTERVAL_MS)) {
    checkPowerAndBattery(now);
  }

  // Handle overnight quiet hours on battery (01:00..06:00 Porto time).
  int localHour = -1;
  int localMinute = -1;
  bool timeValid = getCurrentLocalTime(localHour, localMinute);
  bool quietGraceActive = quietWakeGrace.isWithinGrace(now, QUIET_HOURS_WAKE_GRACE_MS);
  if (power::shouldEnterOvernightSleep(
          currentPowerSource,
          timeValid,
          localHour,
          localMinute,
          quietGraceActive,
          QUIET_HOURS_START_HOUR,
          QUIET_HOURS_START_MINUTE,
          QUIET_HOURS_END_HOUR,
          QUIET_HOURS_END_MINUTE)) {
    enterOvernightStandby();
    return;
  }

  bool suspended = isWifiSuspended();
  bool fetchBusy = isFetchBusy();
  bool wifiConnected = !suspended && (WiFi.status() == WL_CONNECTED);

  // Let Core 0 finish any active Wi-Fi resume/fetch before Core 1 reacts to link state.
  if (!suspended && !fetchBusy) {
    if (!wifiConnected) {
      if (wifiWasConnected) {
        Serial.println("WiFi disconnected!");
        wifiWasConnected = false;
        lastKnownWifiConnected = false;
        {
          ScopedMutexLock lock(fetchMutex);
          resetClientRequested = true;
        }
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
      lastKnownWifiConnected = true;
      lastKnownWifiRssi = WiFi.RSSI();
      {
        ScopedMutexLock lock(fetchMutex);
        fetchCoord.resetConsecutiveFailures();
      }
      configureNtpIfNeeded();
      syncTimeToRtcIfReady(now);
      submitFetchJob({currentPageIndex, true, false, false, fetch::RequestReason::WifiReconnect});
      lastCycleMs = millis();
      delay(LOOP_POLL_DELAY_MS);
      return;
    } else {
      lastKnownWifiConnected = true;
      lastKnownWifiRssi = WiFi.RSSI();
      syncTimeToRtcIfReady(now);
    }
  } else if (suspended && !fetchBusy && !lastKnownWifiConnected &&
             isIntervalElapsed(now, lastWifiReconnectMs, WIFI_RECONNECT_INTERVAL_MS)) {
    Serial.println("Retrying suspended WiFi connection via Core-0 worker...");
    lastWifiReconnectMs = now;
    submitFetchJob({currentPageIndex, true, false, false, fetch::RequestReason::WifiReconnect});
  }

  unsigned int failures = getConsecutiveFailures();
  uint32_t retryInterval = computeRetryIntervalMs(
      UPDATE_INTERVAL_MS, failures, MAX_RETRY_INTERVAL_MS);

  int touchX = 0;
  int touchY = 0;
  if (touchPoller.pollPress(touchX, touchY, now)) {
    handleTouch(touchX, touchY);
    touchPoller.drainAfterBusy(millis());
  } else if (NUM_PAGES > 1 && isIntervalElapsed(now, lastCycleMs, CYCLE_INTERVAL_MS)) {
    int target = nextPageIndex(currentPageIndex, NUM_PAGES);
    Serial.printf("\n--- Auto-cycle to page %d/%d ---\n", target + 1, NUM_PAGES);
    bool allowFetch = (failures == 0 || isIntervalElapsed(now, lastUpdateMs, retryInterval));
    if (allowFetch && pageNeedsFetchLocked(target, false, now)) {
      // Fetch target in background on Core 0 and flip atomically on completion
      // so e-ink only refreshes once and touch stays 100% live during fetch.
      submitFetchJob({target, false, false, true, fetch::RequestReason::AutoCycle});
    } else {
      currentPageIndex = target;
      renderCurrentPage(false);
      touchPoller.drainAfterBusy(millis());
    }
    lastCycleMs = now;
  } else if (!fetchBusy && isIntervalElapsed(now, lastUpdateMs, retryInterval)) {
    if (pageNeedsFetchLocked(currentPageIndex, false, now)) {
      Serial.println("\n--- Periodic data refresh (Core 0) ---");
      submitFetchJob({currentPageIndex, false, false, false, fetch::RequestReason::PeriodicRefresh});
    }
    lastUpdateMs = now;
  }

  // On battery, enter Light Sleep between scheduled events while keeping GPIO48 touch wake armed.
  now = millis();
  if (currentPowerSource == power::PowerSource::Battery) {
    bool touchGrace = touchAwakeGrace.isWithinGrace(now, BATTERY_TOUCH_AWAKE_GRACE_MS);
    bool touchActive = touchPoller.isTouchActive() || (digitalRead(TOUCH_INT_PIN) == LOW);
    bool currentlyBusy = hasFetchWorkOrCompletion();
    bool wifiRetryNeeded = !lastKnownWifiConnected ||
                           (!isWifiSuspended() && !currentlyBusy && (WiFi.status() != WL_CONNECTED));

    power::SleepScheduleInput sched = {
        currentPowerSource,
        touchGrace,
        touchActive,
        currentlyBusy,
        now,
        NUM_PAGES,
        lastCycleMs,
        CYCLE_INTERVAL_MS,
        lastUpdateMs,
        retryInterval,
        wifiRetryNeeded,
        lastWifiReconnectMs,
        WIFI_RECONNECT_INTERVAL_MS,
        MIN_LIGHT_SLEEP_MS,
        MAX_LIGHT_SLEEP_MS};
    uint32_t sleepMs = power::computeNextLightSleepMs(sched);
    if (sleepMs > 0) {
      runBatteryLightSleep(sleepMs);
      // Re-sample power/battery immediately after waking from Light Sleep.
      checkPowerAndBattery(millis());
      return;
    }
  }

  delay(LOOP_POLL_DELAY_MS);
}
