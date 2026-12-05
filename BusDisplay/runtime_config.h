#ifndef RUNTIME_CONFIG_H
#define RUNTIME_CONFIG_H

#include <cstddef>
#include <cstdint>

#include "config.h"

namespace cfg {

constexpr int MAX_PAGES = 8;
constexpr size_t STOP_CODE_MAX_LEN = 16;      // Up to 15 chars + NUL (e.g. "PPR2", "STLZ1")
constexpr size_t WIFI_SSID_MAX_LEN = 33;      // IEEE 802.11 max SSID (32 bytes) + NUL
constexpr size_t WIFI_PASSWORD_MAX_LEN = 65;  // WPA2 max passphrase (63 bytes) + NUL

constexpr uint32_t MIN_UPDATE_INTERVAL_S = 15;
constexpr uint32_t MAX_UPDATE_INTERVAL_S = 3600;
constexpr uint32_t MIN_CYCLE_INTERVAL_S = 5;
constexpr uint32_t MAX_CYCLE_INTERVAL_S = 3600;

constexpr uint8_t ESP32_FIRMWARE_IMAGE_MAGIC = 0xE9;

struct StopPairConfig {
  char leftStop[STOP_CODE_MAX_LEN];
  char rightStop[STOP_CODE_MAX_LEN];
};

struct RuntimeConfig {
  StopPairConfig stopPairs[MAX_PAGES];
  int numPages;

  uint32_t updateIntervalSec;
  uint32_t cycleIntervalSec;

  int quietHoursStartHour;
  int quietHoursStartMinute;
  int quietHoursEndHour;
  int quietHoursEndMinute;

  char wifiSsid[WIFI_SSID_MAX_LEN];
  char wifiPassword[WIFI_PASSWORD_MAX_LEN];

  uint32_t updateIntervalMs() const { return updateIntervalSec * 1000u; }
  uint32_t cycleIntervalMs() const { return cycleIntervalSec * 1000u; }

  StopPair stopPairView(int pageIndex) const {
    if (pageIndex < 0 || pageIndex >= numPages) {
      return {"", ""};
    }
    return {stopPairs[pageIndex].leftStop, stopPairs[pageIndex].rightStop};
  }
};

struct ConfigApplyResult {
  bool ok = false;
  bool stopsChanged = false;
  bool wifiChanged = false;
  char error[96] = {};
};

// Populates a RuntimeConfig from compile-time defaults (STOP_PAIRS, config.h, credentials.h).
RuntimeConfig makeDefaultConfig(const char* defaultSsid, const char* defaultPassword);

// Trims whitespace, uppercases ASCII letters, and validates STCP stop code characters
// (A-Z, 0-9, '-', '_'). Prevents empty codes or URL path traversal characters.
bool sanitizeStopCode(const char* input, char* out, size_t outSize);

// Parses "HH:MM" (00:00..23:59). Returns false on malformed input or out-of-range values.
bool parseTimeHHMM(const char* text, int& outHour, int& outMinute);

// Formats hour/minute into "HH:MM".
void formatTimeHHMM(int hour, int minute, char* out, size_t outSize);

// Deterministic 64-bit FNV-1a hash used to detect modified SD /config.json files.
uint64_t computeContentHash(const char* data, size_t len);

// Atomically overlays any present JSON fields onto `cfg`.
// Unknown fields are ignored; if any provided field is invalid, `cfg` is left unchanged.
ConfigApplyResult applyConfigJson(RuntimeConfig& cfg, const char* json, size_t len);

// Serializes `cfg` to JSON into `out`.
// When `includeSecrets` is false (e.g. HTTP GET /api/config), `wifi_password` is
// omitted and replaced with boolean `wifi_password_set`.
// Returns bytes written (excluding NUL), or 0 if `out` is too small.
size_t serializeConfigJson(
    const RuntimeConfig& cfg, char* out, size_t outSize, bool includeSecrets);

// Checks that the first byte of an uploaded OTA binary matches ESP32 app image magic (0xE9).
bool isValidEsp32FirmwareHeader(const uint8_t* data, size_t len);

// Formats a standard Wi-Fi QR payload: WIFI:T:WPA;S:<ssid>;P:<pass>;; (escaping special chars).
size_t formatWifiQrPayload(
    const char* ssid, const char* password, char* out, size_t outSize);

}  // namespace cfg

#endif  // RUNTIME_CONFIG_H
