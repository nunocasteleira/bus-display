#ifndef MAINTENANCE_PORTAL_H
#define MAINTENANCE_PORTAL_H

#include <DNSServer.h>
#include <WebServer.h>
#include <cstdint>

#include "runtime_config.h"

struct MaintenanceStatus {
  bool isSoftAp = false;
  char ssid[64] = {};
  char apPassword[16] = {};
  char ip[24] = {};
  char url[64] = {};
  char mdnsUrl[64] = {};
  char qrPayload[128] = {};
  char runningPartition[16] = {};
  char firmwareBuild[32] = {};
};

struct MaintenanceTelemetry {
  int batteryPercent = -1;
  int batteryMilliVolts = 0;
  bool externalPower = false;
};

struct MaintenanceTickResult {
  bool shouldExit = false;
  bool shouldReboot = false;
  bool configUpdated = false;
  bool stopsChanged = false;
  bool wifiChanged = false;
};

using MaintenanceOtaScreenFn = void (*)(const char* title, const char* detail, bool isError);

// On-demand HTTP configuration + OTA firmware update portal.
// Never runs during normal bus-display operation so battery Light Sleep and
// attack surface remain completely unaffected.
class MaintenancePortal {
 public:
  MaintenancePortal();

  // Starts WebServer on port 80. Uses current STA Wi-Fi if connected;
  // otherwise starts SoftAP ("BusDisplay-Setup") with a fresh 8-digit PIN
  // and captive portal DNS redirect.
  bool begin(
      cfg::RuntimeConfig* activeConfig,
      const char* defaultSsid,
      const char* defaultPassword,
      bool forceSoftAp,
      MaintenanceOtaScreenFn otaScreenFn,
      uint32_t nowMs);

  // Processes pending HTTP/DNS traffic and checks inactivity timeout / reboot timer.
  MaintenanceTickResult tick(const MaintenanceTelemetry& telemetry, uint32_t nowMs);

  // Stops WebServer, DNSServer, and mDNS cleanly.
  void end();

  bool isActive() const { return active_; }
  bool isSoftAp() const { return status_.isSoftAp; }
  bool isOtaInProgress() const { return otaActive_; }
  bool isRebootPending() const { return rebootScheduled_; }
  void resetInactivityTimer(uint32_t nowMs) { lastActivityMs_ = nowMs; }
  const MaintenanceStatus& status() const { return status_; }

 private:
  void registerRoutes();
  void handleRoot();
  void handleGetConfig();
  void handlePostConfig();
  void handlePostReset();
  void handlePostExit();
  void handleOtaFinish();
  void handleOtaUpload();
  void handleNotFound();
  void touchActivity();
  void notifyOtaScreen(const char* title, const char* detail, bool isError);

  WebServer server_;
  DNSServer dnsServer_;
  bool active_ = false;
  bool routesRegistered_ = false;
  bool mdnsStarted_ = false;

  cfg::RuntimeConfig* config_ = nullptr;
  const char* defaultSsid_ = "";
  const char* defaultPassword_ = "";
  MaintenanceOtaScreenFn otaScreenFn_ = nullptr;
  MaintenanceStatus status_ = {};
  MaintenanceTelemetry telemetry_ = {};

  uint32_t lastActivityMs_ = 0;
  bool exitRequested_ = false;
  bool rebootScheduled_ = false;
  uint32_t rebootAtMs_ = 0;

  bool pendingConfigChanged_ = false;
  bool pendingStopsChanged_ = false;
  bool pendingWifiChanged_ = false;

  bool otaActive_ = false;
  bool otaHeaderChecked_ = false;
  bool otaBegun_ = false;
  bool otaSucceeded_ = false;
  size_t otaBytesWritten_ = 0;
  char otaError_[96] = {};
};

#endif  // MAINTENANCE_PORTAL_H
