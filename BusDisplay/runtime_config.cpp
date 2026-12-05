#include "runtime_config.h"

#include <ArduinoJson.h>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "text_utils.h"

namespace cfg {

namespace {

void setError(ConfigApplyResult& res, const char* msg) {
  res.ok = false;
  copyUtf8Safe(res.error, sizeof(res.error), msg);
}

bool parseStrictBoundedUint32(JsonVariantConst val, uint32_t minVal, uint32_t maxVal, uint32_t& out) {
  if (val.is<int64_t>()) {
    int64_t v = val.as<int64_t>();
    if (v < static_cast<int64_t>(minVal) || v > static_cast<int64_t>(maxVal)) {
      return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
  }
  if (val.is<uint64_t>()) {
    uint64_t v = val.as<uint64_t>();
    if (v < minVal || v > maxVal) {
      return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
  }
  return false;
}

bool parseStrictBoundedInt(JsonVariantConst val, int minVal, int maxVal, int& out) {
  if (!val.is<int64_t>()) {
    return false;
  }
  int64_t v = val.as<int64_t>();
  if (v < minVal || v > maxVal) {
    return false;
  }
  out = static_cast<int>(v);
  return true;
}

bool stopsEqual(const RuntimeConfig& a, const RuntimeConfig& b) {
  if (a.numPages != b.numPages) {
    return false;
  }
  for (int i = 0; i < a.numPages; ++i) {
    if (std::strcmp(a.stopPairs[i].leftStop, b.stopPairs[i].leftStop) != 0 ||
        std::strcmp(a.stopPairs[i].rightStop, b.stopPairs[i].rightStop) != 0) {
      return false;
    }
  }
  return true;
}

bool appendEscapedQrField(const char* src, char* out, size_t outSize, size_t& pos) {
  if (src == nullptr) {
    return true;
  }
  for (const char* p = src; *p != '\0'; ++p) {
    char c = *p;
    bool needsEscape = (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"');
    size_t needed = needsEscape ? 2 : 1;
    if (pos + needed >= outSize) {
      return false;
    }
    if (needsEscape) {
      out[pos++] = '\\';
    }
    out[pos++] = c;
  }
  return true;
}

bool appendLiteral(const char* lit, char* out, size_t outSize, size_t& pos) {
  size_t len = std::strlen(lit);
  if (pos + len >= outSize) {
    return false;
  }
  std::memcpy(out + pos, lit, len);
  pos += len;
  return true;
}

}  // namespace

RuntimeConfig makeDefaultConfig(const char* defaultSsid, const char* defaultPassword) {
  RuntimeConfig config = {};
  int count = NUM_PAGES;
  if (count > MAX_PAGES) {
    count = MAX_PAGES;
  }
  config.numPages = count;
  for (int i = 0; i < count; ++i) {
    sanitizeStopCode(
        STOP_PAIRS[i].leftStop, config.stopPairs[i].leftStop, sizeof(config.stopPairs[i].leftStop));
    sanitizeStopCode(
        STOP_PAIRS[i].rightStop, config.stopPairs[i].rightStop,
        sizeof(config.stopPairs[i].rightStop));
  }

  config.updateIntervalSec = UPDATE_INTERVAL_MS / 1000u;
  config.cycleIntervalSec = CYCLE_INTERVAL_MS / 1000u;

  config.quietHoursStartHour = QUIET_HOURS_START_HOUR;
  config.quietHoursStartMinute = QUIET_HOURS_START_MINUTE;
  config.quietHoursEndHour = QUIET_HOURS_END_HOUR;
  config.quietHoursEndMinute = QUIET_HOURS_END_MINUTE;

  if (defaultSsid != nullptr) {
    copyUtf8Safe(config.wifiSsid, sizeof(config.wifiSsid), defaultSsid);
  }
  if (defaultPassword != nullptr) {
    copyUtf8Safe(config.wifiPassword, sizeof(config.wifiPassword), defaultPassword);
  }
  return config;
}

bool sanitizeStopCode(const char* input, char* out, size_t outSize) {
  if (input == nullptr || out == nullptr || outSize < 2) {
    return false;
  }

  const char* start = input;
  while (*start != '\0' && std::isspace(static_cast<unsigned char>(*start))) {
    ++start;
  }

  const char* end = start + std::strlen(start);
  while (end > start && std::isspace(static_cast<unsigned char>(*(end - 1)))) {
    --end;
  }

  size_t len = static_cast<size_t>(end - start);
  if (len == 0 || len >= outSize) {
    out[0] = '\0';
    return false;
  }

  for (size_t i = 0; i < len; ++i) {
    unsigned char ch = static_cast<unsigned char>(start[i]);
    if (std::isalnum(ch)) {
      out[i] = static_cast<char>(std::toupper(ch));
    } else if (ch == '-' || ch == '_') {
      out[i] = static_cast<char>(ch);
    } else {
      out[0] = '\0';
      return false;
    }
  }
  out[len] = '\0';
  return true;
}

bool parseTimeHHMM(const char* text, int& outHour, int& outMinute) {
  if (text == nullptr) {
    return false;
  }
  // Accept "H:MM" or "HH:MM" with optional surrounding whitespace.
  while (*text != '\0' && std::isspace(static_cast<unsigned char>(*text))) {
    ++text;
  }
  const char* colon = std::strchr(text, ':');
  if (colon == nullptr) {
    return false;
  }
  size_t hLen = static_cast<size_t>(colon - text);
  if (hLen < 1 || hLen > 2) {
    return false;
  }
  int h = 0;
  for (size_t i = 0; i < hLen; ++i) {
    if (!std::isdigit(static_cast<unsigned char>(text[i]))) {
      return false;
    }
    h = h * 10 + (text[i] - '0');
  }

  const char* mStart = colon + 1;
  if (!std::isdigit(static_cast<unsigned char>(mStart[0])) ||
      !std::isdigit(static_cast<unsigned char>(mStart[1]))) {
    return false;
  }
  int m = (mStart[0] - '0') * 10 + (mStart[1] - '0');

  const char* tail = mStart + 2;
  while (*tail != '\0') {
    if (!std::isspace(static_cast<unsigned char>(*tail))) {
      return false;
    }
    ++tail;
  }

  if (h < 0 || h > 23 || m < 0 || m > 59) {
    return false;
  }
  outHour = h;
  outMinute = m;
  return true;
}

void formatTimeHHMM(int hour, int minute, char* out, size_t outSize) {
  if (out == nullptr || outSize == 0) {
    return;
  }
  int h = (hour >= 0 && hour <= 23) ? hour : 0;
  int m = (minute >= 0 && minute <= 59) ? minute : 0;
  std::snprintf(out, outSize, "%02d:%02d", h, m);
}

uint64_t computeContentHash(const char* data, size_t len) {
  constexpr uint64_t kOffsetBasis = 14695981039346656037ULL;
  constexpr uint64_t kPrime = 1099511628211ULL;
  uint64_t h = kOffsetBasis;
  if (data == nullptr) {
    return h;
  }
  for (size_t i = 0; i < len; ++i) {
    h ^= static_cast<uint8_t>(data[i]);
    h *= kPrime;
  }
  return h;
}

ConfigApplyResult applyConfigJson(RuntimeConfig& cfg, const char* json, size_t len) {
  ConfigApplyResult res = {};
  if (json == nullptr || len == 0) {
    setError(res, "JSON vazio");
    return res;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, json, len);
  if (err) {
    setError(res, "JSON invalido");
    return res;
  }
  if (!doc.is<JsonObjectConst>()) {
    setError(res, "Esperado objeto JSON");
    return res;
  }

  RuntimeConfig next = cfg;
  JsonObjectConst root = doc.as<JsonObjectConst>();

  // 1. Stop pairs
  if (root["stop_pairs"].is<JsonVariantConst>() && !root["stop_pairs"].isNull()) {
    if (!root["stop_pairs"].is<JsonArrayConst>()) {
      setError(res, "stop_pairs deve ser uma lista");
      return res;
    }
    JsonArrayConst pairs = root["stop_pairs"].as<JsonArrayConst>();
    size_t count = pairs.size();
    if (count == 0 || count > static_cast<size_t>(MAX_PAGES)) {
      setError(res, "Numero de paginas deve estar entre 1 e 8");
      return res;
    }

    std::memset(next.stopPairs, 0, sizeof(next.stopPairs));
    int parsedCount = 0;
    for (JsonVariantConst item : pairs) {
      const char* leftRaw = nullptr;
      const char* rightRaw = nullptr;
      if (item.is<JsonArrayConst>()) {
        JsonArrayConst arr = item.as<JsonArrayConst>();
        if (arr.size() != 2 || !arr[0].is<const char*>() || !arr[1].is<const char*>()) {
          setError(res, "Cada par deve ter [esquerda, direita]");
          return res;
        }
        leftRaw = arr[0].as<const char*>();
        rightRaw = arr[1].as<const char*>();
      } else if (item.is<JsonObjectConst>()) {
        JsonObjectConst obj = item.as<JsonObjectConst>();
        leftRaw = obj["left"].as<const char*>();
        rightRaw = obj["right"].as<const char*>();
      } else {
        setError(res, "Formato de par de paragens invalido");
        return res;
      }

      if (!sanitizeStopCode(
              leftRaw, next.stopPairs[parsedCount].leftStop, STOP_CODE_MAX_LEN) ||
          !sanitizeStopCode(
              rightRaw, next.stopPairs[parsedCount].rightStop, STOP_CODE_MAX_LEN)) {
        setError(res, "Codigo de paragem invalido (use A-Z, 0-9, -, _)");
        return res;
      }
      parsedCount++;
    }
    next.numPages = parsedCount;
  }

  // 2. Timing intervals
  if (!root["update_interval_s"].isNull()) {
    uint32_t v = 0;
    if (!parseStrictBoundedUint32(
            root["update_interval_s"], MIN_UPDATE_INTERVAL_S, MAX_UPDATE_INTERVAL_S, v)) {
      setError(res, "update_interval_s deve estar entre 15 e 3600");
      return res;
    }
    next.updateIntervalSec = v;
  }

  if (!root["cycle_interval_s"].isNull()) {
    uint32_t v = 0;
    if (!parseStrictBoundedUint32(
            root["cycle_interval_s"], MIN_CYCLE_INTERVAL_S, MAX_CYCLE_INTERVAL_S, v)) {
      setError(res, "cycle_interval_s deve estar entre 5 e 3600");
      return res;
    }
    next.cycleIntervalSec = v;
  }

  // 3. Quiet hours (supports "HH:MM" strings and optional integer hour/minute fields)
  if (!root["quiet_hours_start"].isNull()) {
    if (!root["quiet_hours_start"].is<const char*>() ||
        !parseTimeHHMM(
            root["quiet_hours_start"].as<const char*>(),
            next.quietHoursStartHour,
            next.quietHoursStartMinute)) {
      setError(res, "quiet_hours_start invalido (use HH:MM)");
      return res;
    }
  }
  if (!root["quiet_hours_end"].isNull()) {
    if (!root["quiet_hours_end"].is<const char*>() ||
        !parseTimeHHMM(
            root["quiet_hours_end"].as<const char*>(),
            next.quietHoursEndHour,
            next.quietHoursEndMinute)) {
      setError(res, "quiet_hours_end invalido (use HH:MM)");
      return res;
    }
  }
  if (!root["quiet_hours_start_hour"].isNull()) {
    if (!parseStrictBoundedInt(root["quiet_hours_start_hour"], 0, 23, next.quietHoursStartHour)) {
      setError(res, "quiet_hours_start_hour invalido (0-23)");
      return res;
    }
  }
  if (!root["quiet_hours_start_minute"].isNull()) {
    if (!parseStrictBoundedInt(
            root["quiet_hours_start_minute"], 0, 59, next.quietHoursStartMinute)) {
      setError(res, "quiet_hours_start_minute invalido (0-59)");
      return res;
    }
  }
  if (!root["quiet_hours_end_hour"].isNull()) {
    if (!parseStrictBoundedInt(root["quiet_hours_end_hour"], 0, 23, next.quietHoursEndHour)) {
      setError(res, "quiet_hours_end_hour invalido (0-23)");
      return res;
    }
  }
  if (!root["quiet_hours_end_minute"].isNull()) {
    if (!parseStrictBoundedInt(root["quiet_hours_end_minute"], 0, 59, next.quietHoursEndMinute)) {
      setError(res, "quiet_hours_end_minute invalido (0-59)");
      return res;
    }
  }

  // 4. Wi-Fi credentials
  bool ssidChanged = false;
  if (!root["wifi_ssid"].isNull()) {
    if (!root["wifi_ssid"].is<const char*>()) {
      setError(res, "wifi_ssid deve ser texto");
      return res;
    }
    const char* ssid = root["wifi_ssid"].as<const char*>();
    size_t ssidLen = std::strlen(ssid);
    if (ssidLen == 0 || ssidLen >= WIFI_SSID_MAX_LEN) {
      setError(res, "wifi_ssid deve ter entre 1 e 32 caracteres");
      return res;
    }
    ssidChanged = (std::strcmp(ssid, next.wifiSsid) != 0);
    std::memcpy(next.wifiSsid, ssid, ssidLen + 1);
  }

  bool clearPassword = root["clear_wifi_password"].is<bool>() &&
                       root["clear_wifi_password"].as<bool>();
  if (clearPassword) {
    next.wifiPassword[0] = '\0';
  } else if (!root["wifi_password"].isNull()) {
    if (!root["wifi_password"].is<const char*>()) {
      setError(res, "wifi_password deve ser texto");
      return res;
    }
    const char* pass = root["wifi_password"].as<const char*>();
    size_t passLen = std::strlen(pass);
    if (passLen >= WIFI_PASSWORD_MAX_LEN) {
      setError(res, "wifi_password excede 64 caracteres");
      return res;
    }
    // Preserve existing password when SSID is unchanged and form submitted an empty field.
    if (passLen > 0 || ssidChanged) {
      std::memcpy(next.wifiPassword, pass, passLen + 1);
    }
  }

  res.stopsChanged = !stopsEqual(cfg, next);
  res.wifiChanged = (std::strcmp(cfg.wifiSsid, next.wifiSsid) != 0) ||
                    (std::strcmp(cfg.wifiPassword, next.wifiPassword) != 0);
  cfg = next;
  res.ok = true;
  res.error[0] = '\0';
  return res;
}

size_t serializeConfigJson(
    const RuntimeConfig& cfg, char* out, size_t outSize, bool includeSecrets) {
  if (out == nullptr || outSize == 0) {
    return 0;
  }

  JsonDocument doc;
  JsonArray pairs = doc["stop_pairs"].to<JsonArray>();
  int count = cfg.numPages;
  if (count < 0) {
    count = 0;
  }
  if (count > MAX_PAGES) {
    count = MAX_PAGES;
  }
  for (int i = 0; i < count; ++i) {
    JsonArray pair = pairs.add<JsonArray>();
    pair.add(cfg.stopPairs[i].leftStop);
    pair.add(cfg.stopPairs[i].rightStop);
  }

  doc["update_interval_s"] = cfg.updateIntervalSec;
  doc["cycle_interval_s"] = cfg.cycleIntervalSec;

  char startBuf[8];
  char endBuf[8];
  formatTimeHHMM(cfg.quietHoursStartHour, cfg.quietHoursStartMinute, startBuf, sizeof(startBuf));
  formatTimeHHMM(cfg.quietHoursEndHour, cfg.quietHoursEndMinute, endBuf, sizeof(endBuf));
  doc["quiet_hours_start"] = startBuf;
  doc["quiet_hours_end"] = endBuf;

  doc["wifi_ssid"] = cfg.wifiSsid;
  if (includeSecrets) {
    doc["wifi_password"] = cfg.wifiPassword;
  } else {
    doc["wifi_password_set"] = (cfg.wifiPassword[0] != '\0');
  }

  size_t needed = measureJson(doc);
  if (needed + 1 > outSize) {
    out[0] = '\0';
    return 0;
  }
  return serializeJson(doc, out, outSize);
}

bool isValidEsp32FirmwareHeader(const uint8_t* data, size_t len) {
  return data != nullptr && len >= 1 && data[0] == ESP32_FIRMWARE_IMAGE_MAGIC;
}

size_t formatWifiQrPayload(
    const char* ssid, const char* password, char* out, size_t outSize) {
  if (out == nullptr || outSize == 0 || ssid == nullptr || ssid[0] == '\0') {
    if (out != nullptr && outSize > 0) {
      out[0] = '\0';
    }
    return 0;
  }

  bool hasPass = (password != nullptr && password[0] != '\0');
  size_t pos = 0;
  if (!appendLiteral(hasPass ? "WIFI:T:WPA;S:" : "WIFI:T:nopass;S:", out, outSize, pos) ||
      !appendEscapedQrField(ssid, out, outSize, pos)) {
    out[0] = '\0';
    return 0;
  }
  if (hasPass) {
    if (!appendLiteral(";P:", out, outSize, pos) ||
        !appendEscapedQrField(password, out, outSize, pos)) {
      out[0] = '\0';
      return 0;
    }
  }
  if (!appendLiteral(";;", out, outSize, pos)) {
    out[0] = '\0';
    return 0;
  }
  out[pos] = '\0';
  return pos;
}

}  // namespace cfg
