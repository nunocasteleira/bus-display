#include <M5Unified.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_wifi.h>
#if ARDUINO_USB_CDC_ON_BOOT
#include <soc/usb_serial_jtag_struct.h>
#endif
#include <time.h>

#include "config.h"
#include "credentials.h"
#include "display_ui.h"
#include "power_policy.h"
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

PageData pages[NUM_PAGES] = {};
int currentPageIndex = 0;
ui::ViewMode currentViewMode = ui::ViewMode::Grouped;

uint32_t lastUpdateMs = 0;
uint32_t lastCycleMs = 0;
uint32_t lastWifiReconnectMs = 0;
uint32_t lastPowerCheckMs = 0;
uint32_t lastNtpSyncMs = 0;

unsigned int consecutiveFetchFailures = 0;
bool wifiWasConnected = false;
bool wifiSuspendedForSleep = false;
bool lastKnownWifiConnected = false;
int lastKnownWifiRssi = 0;
bool ntpConfigured = false;
bool ntpSyncedOnce = false;

power::PowerSource currentPowerSource = power::PowerSource::Usb;
power::ActivityGraceTimer touchAwakeGrace;
power::ActivityGraceTimer quietWakeGrace;
power::LowBatteryMonitor lowBatteryMonitor;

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

bool suspendWifiForSleep() {
  if (wifiSuspendedForSleep) {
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
    wifiSuspendedForSleep = true;
    return true;
  }
  Serial.printf("WARNING: esp_wifi_stop() failed (%d)\n", static_cast<int>(err));
  return false;
}

bool ensureWifiConnected(uint32_t timeoutMs) {
  if (!wifiSuspendedForSleep) {
    bool connected = (WiFi.status() == WL_CONNECTED);
    if (connected) {
      wifiWasConnected = true;
      lastKnownWifiConnected = true;
      lastKnownWifiRssi = WiFi.RSSI();
      configureNtpIfNeeded();
      syncTimeToRtcIfReady(millis());
    }
    return connected;
  }

  uint32_t startMs = millis();
  esp_wifi_start();
  WiFi.setSleep(WIFI_PS_MIN_MODEM);
  esp_wifi_connect();
  wifiSuspendedForSleep = false;

  while (WiFi.status() != WL_CONNECTED &&
         !isIntervalElapsed(millis(), startMs, timeoutMs)) {
    delay(25);
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiWasConnected = true;
    lastKnownWifiConnected = true;
    lastKnownWifiRssi = WiFi.RSSI();
    configureNtpIfNeeded();
    syncTimeToRtcIfReady(millis());
    Serial.printf("WiFi resumed in %lu ms (rssi=%d)\n",
                  static_cast<unsigned long>(millis() - startMs), lastKnownWifiRssi);
    return true;
  }

  wifiWasConnected = false;
  lastKnownWifiConnected = false;
  lastWifiReconnectMs = millis();
  Serial.println("WiFi resume timed out");
  return false;
}

void shutdownForLowBattery(int batteryPercent, int batteryMv) {
  Serial.printf("Low battery cutoff triggered (%d mV, %d%%) — powering off\n",
                batteryMv, batteryPercent);
  stcpClient.resetConnection();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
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
  bool wifiConnected = wifiSuspendedForSleep
                           ? lastKnownWifiConnected
                           : (WiFi.status() == WL_CONNECTED);
  int wifiRssi = wifiSuspendedForSleep
                     ? (lastKnownWifiConnected ? lastKnownWifiRssi : 0)
                     : (wifiConnected ? WiFi.RSSI() : 0);
  int batteryPercent = static_cast<int>(M5.Power.getBatteryLevel());
  bool externalPower = (currentPowerSource == power::PowerSource::Usb);

  DisplayRenderState state = {
      currentPageIndex,
      NUM_PAGES,
      currentViewMode,
      &STOP_PAIRS[currentPageIndex],
      &pages[currentPageIndex],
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
  wifiSuspendedForSleep = false;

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
    renderCurrentPage(true);
    quietWakeGrace.restart(millis());
  }
}

bool pageNeedsFetch(int pageIndex, bool forceFetch, uint32_t nowMs) {
  const PageData& page = pages[pageIndex];
  return forceFetch ||
         isStopStale(page.left, nowMs, UPDATE_INTERVAL_MS) ||
         isStopStale(page.right, nowMs, UPDATE_INTERVAL_MS);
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

  // On manual taps, render cached data immediately so navigation feels instant
  // (even while Wi-Fi is suspended in battery Light Sleep mode).
  // On background auto-cycle, fetch first when stale so we only refresh once.
  if (renderCacheFirst && hadCache) {
    renderCurrentPage(false);
  }

  bool updated = false;
  bool wasKnownConnected = lastKnownWifiConnected;
  if (allowFetch && pageNeedsFetch(currentPageIndex, false, millis())) {
    if (ensureWifiConnected(WIFI_WAKE_CONNECT_TIMEOUT_MS)) {
      FetchOutcome outcome = fetchPageIfNeeded(currentPageIndex, false, millis());
      updated = (outcome == FetchOutcome::Updated);
    }
  }
  bool wifiLost = wasKnownConnected && !lastKnownWifiConnected;

  if (!renderCacheFirst || updated || !hadCache || wifiLost) {
    renderCurrentPage(false);
  }

  lastCycleMs = millis();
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
      navigateToPage(target, true, true);
      break;
    }

    case ui::TouchAction::ForceRefresh: {
      Serial.printf("\n--- Touch: Full refresh page %d/%d ---\n", currentPageIndex + 1, NUM_PAGES);
      consecutiveFetchFailures = 0;
      if (ensureWifiConnected(WIFI_WAKE_CONNECT_TIMEOUT_MS)) {
        fetchPageIfNeeded(currentPageIndex, true, millis());
      }
      renderCurrentPage(true);
      lastCycleMs = millis();
      break;
    }

    case ui::TouchAction::NextPage: {
      int target = nextPageIndex(currentPageIndex, NUM_PAGES);
      Serial.printf("\n--- Touch: Next page -> %d/%d ---\n", target + 1, NUM_PAGES);
      navigateToPage(target, true, true);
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
    if (currentPowerSource == power::PowerSource::Usb && wifiSuspendedForSleep) {
      ensureWifiConnected(WIFI_WAKE_CONNECT_TIMEOUT_MS);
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
  // Do not stop Wi-Fi or enter Light Sleep if GT911 INT is already asserted (touch in progress).
  if (touchPoller.isTouchActive() || digitalRead(TOUCH_INT_PIN) == LOW) {
    return;
  }

  // ESP-IDF requires Wi-Fi to be stopped before every manual Light Sleep.
  if (!suspendWifiForSleep()) {
    return;
  }

  if (touchPoller.isTouchActive() || digitalRead(TOUCH_INT_PIN) == LOW) {
    return;
  }

  gpio_wakeup_enable(static_cast<gpio_num_t>(TOUCH_INT_PIN), GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleepMs) * 1000ULL);

  esp_err_t err = esp_light_sleep_start();
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();

  gpio_wakeup_disable(static_cast<gpio_num_t>(TOUCH_INT_PIN));
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);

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
      "battery=%ld%% (%dmV), rtc=%d\n",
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
      M5.Rtc.isEnabled() ? 1 : 0);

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
    fetchPageIfNeeded(currentPageIndex, true, millis());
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

  bool wifiConnected = !wifiSuspendedForSleep && (WiFi.status() == WL_CONNECTED);

  if (!wifiSuspendedForSleep) {
    if (!wifiConnected) {
      if (wifiWasConnected) {
        Serial.println("WiFi disconnected!");
        wifiWasConnected = false;
        lastKnownWifiConnected = false;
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
      lastKnownWifiConnected = true;
      lastKnownWifiRssi = WiFi.RSSI();
      consecutiveFetchFailures = 0;
      configureNtpIfNeeded();
      syncTimeToRtcIfReady(now);
      fetchPageIfNeeded(currentPageIndex, true, now);
      renderCurrentPage(false);
      lastCycleMs = millis();
      delay(LOOP_POLL_DELAY_MS);
      return;
    } else {
      lastKnownWifiConnected = true;
      lastKnownWifiRssi = WiFi.RSSI();
      syncTimeToRtcIfReady(now);
    }
  } else if (!lastKnownWifiConnected &&
             isIntervalElapsed(now, lastWifiReconnectMs, WIFI_RECONNECT_INTERVAL_MS)) {
    Serial.println("Retrying suspended WiFi connection...");
    if (ensureWifiConnected(WIFI_WAKE_CONNECT_TIMEOUT_MS)) {
      consecutiveFetchFailures = 0;
      fetchPageIfNeeded(currentPageIndex, true, millis());
      renderCurrentPage(false);
      lastCycleMs = millis();
      return;
    }
  }

  uint32_t retryInterval = computeRetryIntervalMs(
      UPDATE_INTERVAL_MS, consecutiveFetchFailures, MAX_RETRY_INTERVAL_MS);

  int touchX = 0;
  int touchY = 0;
  if (touchPoller.pollPress(touchX, touchY, now)) {
    handleTouch(touchX, touchY);
    touchPoller.drainAfterBusy(millis());
  } else if (NUM_PAGES > 1 && isIntervalElapsed(now, lastCycleMs, CYCLE_INTERVAL_MS)) {
    int target = nextPageIndex(currentPageIndex, NUM_PAGES);
    Serial.printf("\n--- Auto-cycle to page %d/%d ---\n", target + 1, NUM_PAGES);
    bool allowFetch = (consecutiveFetchFailures == 0 ||
                       isIntervalElapsed(now, lastUpdateMs, retryInterval));
    navigateToPage(target, allowFetch, false);
    touchPoller.drainAfterBusy(millis());
  } else if (isIntervalElapsed(now, lastUpdateMs, retryInterval)) {
    if (pageNeedsFetch(currentPageIndex, false, now)) {
      if (ensureWifiConnected(WIFI_WAKE_CONNECT_TIMEOUT_MS)) {
        Serial.println("\n--- Periodic data refresh ---");
        FetchOutcome outcome = fetchPageIfNeeded(currentPageIndex, false, now);
        if (outcome == FetchOutcome::Updated) {
          renderCurrentPage(false);
        } else if (outcome == FetchOutcome::NotNeeded) {
          lastUpdateMs = now;
        }
        touchPoller.drainAfterBusy(millis());
      } else {
        lastUpdateMs = now;
      }
    } else {
      lastUpdateMs = now;
    }
  }

  // On battery, enter Light Sleep between scheduled events while keeping GPIO48 touch wake armed.
  now = millis();
  if (currentPowerSource == power::PowerSource::Battery) {
    bool touchGrace = touchAwakeGrace.isWithinGrace(now, BATTERY_TOUCH_AWAKE_GRACE_MS);
    bool touchActive = touchPoller.isTouchActive() || (digitalRead(TOUCH_INT_PIN) == LOW);
    bool wifiRetryNeeded = !lastKnownWifiConnected ||
                           (!wifiSuspendedForSleep && (WiFi.status() != WL_CONNECTED));

    power::SleepScheduleInput sched = {
        currentPowerSource,
        touchGrace,
        touchActive,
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
